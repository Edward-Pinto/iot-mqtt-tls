#include <WiFiClient.h>
#include <WiFi.h>
#include <libwifi.h>
#include <liblog.h>
#include <libdisplay.h>
#include <libstorage.h>
#include <Arduino.h>


/**
 * Verifica si el dispositivo está conectado al WiFi.
 * Si no está conectado intenta reconectar a la red.
 * Si está conectado, intenta conectarse a MQTT si aún 
 * no se tiene conexión.
 */
void checkWiFi() {
  if (WiFi.status() != WL_CONNECTED) {
    Log.println("WiFi connection lost. Reconnecting...");
    WiFi.reconnect();
    
    // Wait for reconnection
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
      delay(500);
      Log.print(".");
      attempts++;
    }
    
    if (WiFi.status() == WL_CONNECTED) {
      Log.println("\nWiFi reconnected");
    } else {
      Log.println("\nWiFi reconnection failed");
    }
  }
}

/**
 * Imprime en consola la cantidad de redes WiFi disponibles y
 * sus nombres.
 */
void listWiFiNetworks() {
  Log.println("Scanning for WiFi networks...");
  int n = WiFi.scanNetworks();
  
  if (n == 0) {
    Log.println("No networks found");
  } else {
    Log.print(n);
    Log.println(" networks found");
    
    for (int i = 0; i < n; ++i) {
      // Print SSID and RSSI for each network found
      Log.print(i + 1);
      Log.print(": ");
      Log.print(WiFi.SSID(i));
      Log.print(" (");
      Log.print(WiFi.RSSI(i));
      Log.println("dBm)");
    }
  }
  
  // Delete the scan result to free memory
  WiFi.scanDelete();
}

/**
 * Adquiere la dirección MAC del dispositivo y la retorna en formato de cadena.
 */
String getHostname() {
  uint8_t mac[6];
  char macStr[18];
  WiFi.macAddress(mac);
  snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X", 
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(macStr);
}

/**
 * Inicia el servicio de WiFi e intenta conectarse a la red WiFi específicada en las constantes.
 */
/**
 * Espera a que la conexion se establezca. Devuelve si lo consiguio.
 */
static bool esperarConexion() {
  int intentos = 0;
  while (WiFi.status() != WL_CONNECTED && intentos < 20) {
    delay(500);
    Log.print(".");
    intentos++;
  }
  if (WiFi.status() == WL_CONNECTED) {
    Log.println("\nWiFi connected");
    Log.print("IP address: ");
    Log.println(WiFi.localIP());
    return true;
  }
  Log.println("\nWiFi connection failed");
  return false;
}

bool startWiFi(const char* hostname) {
  if (hostname && strlen(hostname) > 0) {
    WiFi.setHostname(hostname);
  }

  String s, p;
  bool teniaGuardadas = loadWiFiCredentials(s, p);
  if (teniaGuardadas) {
    Log.println("Using stored WiFi credentials from NVS");
    WiFi.begin(s.c_str(), p.c_str());
    if (esperarConexion()) return true;
    // Las credenciales guardadas pueden haber envejecido: la red cambio de
    // nombre o de clave. Sin esta reserva el dispositivo se queda sin red y
    // la unica salida es el boton de reinicio de fabrica.
    Log.println("Las credenciales guardadas no conectaron; se prueban las del firmware");
    WiFi.disconnect();
    delay(100);
  } else {
    Log.println("Using built-in WiFi credentials (secrets.cpp)");
  }

  WiFi.begin(ssid, password);
  if (!esperarConexion()) return false;

  // Las del firmware funcionaron. Guardarlas deja la clave disponible en NVS:
  // en el primer arranque no habia ninguna, y en los siguientes se evita
  // repetir la espera de unas credenciales guardadas que ya no sirven.
  if (!teniaGuardadas || s != String(ssid) || p != String(password)) {
    Log.println("Se guardan las credenciales del firmware para el proximo arranque");
    saveWiFiCredentials(String(ssid), String(password));
  }
  return true;
}

bool hasStoredWiFi() {
  return hasWiFiCredentials();
}

bool saveWiFi(const String &s, const String &pwd) {
  return saveWiFiCredentials(s, pwd);
}

bool clearStoredWiFi() {
  return clearWiFiCredentials();
}

void factoryReset() {
  Log.println("Factory reset: clearing WiFi credentials and restarting...");
  clearWiFiCredentials();
  // Sin esta marca el equipo volveria a conectar con las credenciales del
  // firmware y el portal de configuracion no apareceria tras el reinicio.
  requestProvisioning();
  WiFi.disconnect(true, true);
  delay(500);
  ESP.restart();
}
