/*
 * The MIT License
 *
 * Copyright 2024 Alvaro Salazar <alvaro@denkitronik.com>.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include <WiFi.h>
#include <libiot.h>
#include <liblog.h>
#include <libwifi.h>
#include <libdisplay.h>
#include <libota.h>
#include <libstorage.h>
#include <libprovision.h>
#include "firmware_version.h"

SensorData data;  // Estructura para la medición del TCS34725 y del MQ-135
time_t hora;      // Timestamp de la hora actual

/**
 * Configura el dispositivo para conectarse a la red WiFi y ajusta parametros IoT
 */
void setup() {
  Log.begin(115200);     // Paso 1. Inicializa el puerto serie
  delay(1000);              // Espera a que el puerto serie se estabilice
  
  // Imprimir informaci?n del firmware al inicio
  // Usar la versi?n guardada en memoria no vol?til (si existe) o la constante por defecto
  String firmwareVersion = getFirmwareVersion();
  Log.println("\n");
  Log.println("========================================");
  Log.println("  IoT MQTT TLS Device");
  Log.print("  Firmware Version: ");
  Log.println(firmwareVersion);
  Log.println("========================================");
  Log.println();
  
  // Factory reset si el botón BOOT (GPIO0) está presionado al arrancar
  pinMode(0, INPUT_PULLUP);
  if (digitalRead(0) == LOW) {
    unsigned long t0 = millis();
    while (digitalRead(0) == LOW && (millis() - t0) < 3000) {
      delay(10);
    }
    if ((millis() - t0) >= 3000) {
      factoryReset();
    }
  }
  listWiFiNetworks();       // Paso 2. Lista las redes WiFi disponibles
  delay(1000);              // -- Espera 1 segundo para ver las redes disponibles
  startI2C();               // Paso 3. Abre el bus I2C; antes que la pantalla
  startDisplay();           // Paso 4. Inicializa la pantalla OLED, si la hay
  // Un factory reset pide explicitamente el portal, aunque secrets.cpp tenga
  // credenciales compiladas: es la unica forma de cambiar de red.
  if (provisioningRequested()) {
    displayConnecting("Modo Configuracion AP");
    startProvisioningAP();
    return; // el loop manejará el portal
  }
  // Mostrar SSID que se intentará usar
  String showSsid;
  String tmpPwd;
  if (loadWiFiCredentials(showSsid, tmpPwd)) {
    displayConnecting(showSsid.c_str());
  } else {
    displayConnecting(ssid);
  }
  // Paso 5. Inicializa el servicio de WiFi. Si no hay forma de conectar, se
  // levanta el portal: seguir sin red dejaria el dispositivo mudo y sin salida.
  if (!startWiFi("")) {
    displayConnecting("Modo Configuracion AP");
    startProvisioningAP();
    return;
  }
  setupIoT();               // Paso 6. Inicializa el servicio de IoT
  hora = time(nullptr);     // Paso 7. La hora de referencia; setupIoT ya la sincronizo
  
  // Mostrar version al finalizar inicializacion (reutilizar variable ya declarada arriba)
  Log.println();
  Log.println("========================================");
  Log.print("Sistema inicializado - Firmware>> ");
  Log.println(firmwareVersion);
  Log.println("========================================");
  Log.println();
}

// Función loop
void loop() {
  if (isProvisioning()) {   // Si estamos en modo configuración, atender portal
    provisioningLoop();
    return;
  }
  checkWiFi();                                                   // Paso 1. Verifica la conexión a la red WiFi y si no está conectado, intenta reconectar
  checkMQTT();                                                   // Paso 2. Verifica la conexión al servidor MQTT y si no está conectado, intenta reconectar
  processPendingOTA();                                           // Paso 2b. Si el callback dejó una OTA en cola, la arranca aquí
  String message = checkAlert();                                 // Paso 3. Verifica si hay alertas y las retorna en caso de haberlas
  if(measure(&data)){                                            // Paso 4. Realiza una medición de color y gas
    displayLoop(message, hora, data.r, data.g, data.b, data.mqRatio); // Paso 5. Muestra en la pantalla el mensaje y las medidas
    sendSensorData(data);                                        // Paso 6. Envía el JSON con los datos de los sensores al servidor MQTT
  }   
}
