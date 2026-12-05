/*
 * Storage utilities for persisting credentials in NVS
 */

#ifndef LIBSTORAGE_H
#define LIBSTORAGE_H

#include <Arduino.h>

// Wi‑Fi credentials
bool saveWiFiCredentials(const String &ssid, const String &password);
bool loadWiFiCredentials(String &outSsid, String &outPassword);
bool clearWiFiCredentials();
bool hasWiFiCredentials();

// Fuerza el portal de aprovisionamiento en el proximo arranque. Se usa tras un
// factory reset para que el equipo no vuelva a conectarse con las credenciales
// compiladas de secrets.cpp cuando el usuario quiere cambiar de red.
bool requestProvisioning();
bool provisioningRequested();

// Firmware version
bool saveFirmwareVersion(const String &version);
bool loadFirmwareVersion(String &outVersion);
String getFirmwareVersion(); // Retorna la versión guardada o la constante por defecto

#endif /* LIBSTORAGE_H */
