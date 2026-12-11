#include <Arduino.h>
#include <Preferences.h>
#include <libstorage.h>
#include "firmware_version.h"

static const char* kNamespace = "cred";
static const char* kWiFiSsidKey = "wifi_ssid";
static const char* kWiFiPwdKey  = "wifi_pwd";
static const char* kForceApKey  = "force_ap";

bool saveWiFiCredentials(const String &ssid, const String &password) {
  if (ssid.length() == 0) return false;
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  bool ok = prefs.putString(kWiFiSsidKey, ssid) > 0;
  ok = ok && (prefs.putString(kWiFiPwdKey, password) >= 0);
  if (ok) {
    // Si veniamos de un factory reset, guardar credenciales nuevas cancela la
    // orden de abrir el portal en el proximo arranque.
    prefs.remove(kForceApKey);
  }
  prefs.end();
  return ok;
}

bool requestProvisioning() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  bool ok = prefs.putBool(kForceApKey, true);
  prefs.end();
  return ok;
}

bool provisioningRequested() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return false;
  bool force = prefs.isKey(kForceApKey) && prefs.getBool(kForceApKey, false);
  prefs.end();
  return force;
}

bool loadWiFiCredentials(String &outSsid, String &outPassword) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return false;
  // Consultar isKey antes de getString evita el log de error de NVS
  // ("wifi_ssid NOT_FOUND") en el primer arranque, cuando aun no hay nada.
  if (!prefs.isKey(kWiFiSsidKey)) {
    prefs.end();
    return false;
  }
  String s = prefs.getString(kWiFiSsidKey, "");
  String p = prefs.getString(kWiFiPwdKey,  "");
  prefs.end();
  if (s.length() == 0) return false;
  outSsid = s;
  outPassword = p;
  return true;
}

bool clearWiFiCredentials() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  bool ok = prefs.remove(kWiFiSsidKey);
  ok = prefs.remove(kWiFiPwdKey) || ok;
  prefs.end();
  return ok;
}

bool hasWiFiCredentials() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return false;
  if (!prefs.isKey(kWiFiSsidKey)) {
    prefs.end();
    return false;
  }
  String s = prefs.getString(kWiFiSsidKey, "");
  prefs.end();
  return s.length() > 0;
}

// Funciones para guardar/cargar la versi?n del firmware
static const char* kFirmwareVersionKey = "fw_version";

bool saveFirmwareVersion(const String &version) {
  if (version.length() == 0) return false;
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  bool ok = prefs.putString(kFirmwareVersionKey, version) > 0;
  prefs.end();
  return ok;
}

bool loadFirmwareVersion(String &outVersion) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return false;
  if (!prefs.isKey(kFirmwareVersionKey)) {
    prefs.end();
    return false;
  }
  String v = prefs.getString(kFirmwareVersionKey, "");
  prefs.end();
  if (v.length() == 0) return false;
  outVersion = v;
  return true;
}

String getFirmwareVersion() {
  // La version que de verdad esta corriendo es la que se compilo en ESTE
  // binario. La copia en NVS solo se actualizaba al terminar una OTA, asi que
  // al grabar por USB se quedaba con la version vieja y la placa anunciaba una
  // version que no era la suya (por ejemplo v1.4.1 con un binario v1.4.5). Eso
  // ademas rompia la comparacion de OTA, que usa este valor.
  //
  // Se devuelve siempre la constante compilada y se sincroniza la NVS por si
  // algun lector antiguo todavia la consulta.
  const String compilada = String(FIRMWARE_VERSION);
  String guardada;
  if (!loadFirmwareVersion(guardada) || guardada != compilada) {
    saveFirmwareVersion(compilada);
  }
  return compilada;
}
