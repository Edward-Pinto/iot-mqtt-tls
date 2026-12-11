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

#ifndef LIBOTA_H
#define LIBOTA_H

#include <Arduino.h>
// Por WiFiClient, que se usa al leer el flujo de la descarga. Antes llegaba de
// rebote con HTTPClient.h; en los nucleos nuevos hay que pedirlo.
#include <WiFi.h>
#include <HTTPClient.h>
#include <Update.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <libiot.h>

// Constantes para OTA
// El aviso de OTA viaja por el canal "in" real del dispositivo
// (MQTT_TOPIC_SUB = COUNTRY/STATE/CITY/<MAC>/<MQTT_USER>/in), que es el único
// donde la ACL del broker deja suscribirse al usuario del ESP32.
#define OTA_TOPIC MQTT_TOPIC_SUB
#define OTA_BUFFER_SIZE 4096                 // Tamaño del buffer para descargar firmware

// Stack de la tarea OTA. No bajar de 8 KB: ahi corren el handshake TLS con S3 y
// HTTPClient, ademas de la copia del bloque de firmware.
#define OTA_TASK_STACK 8192

// Heap recomendado antes de abrir la segunda sesion TLS (la del broker ya esta
// abierta). Por debajo de este valor el handshake con S3 puede fallar en la N8,
// que no tiene PSRAM.
#define OTA_HEAP_MINIMO 80000UL

// Tiempo maximo sin recibir un solo byte antes de dar la descarga por perdida.
// Sin un tope, un enlace que se corta a media descarga deja la tarea girando
// para siempre con la particion a medio escribir.
#define OTA_ESPERA_MAXIMA_MS 15000UL

// Estructura para pasar datos a la tarea OTA
struct OTAData {
    char* url;
    char* version;
};

// Funciones para OTA
void setupOTA();                            // Configura el manejador de progreso; la suscripción la hace reconnect()
void checkOTAUpdate(const char* payload);   // Valida el aviso y deja la OTA en cola
void processPendingOTA();                   // Arranca la OTA encolada (se llama desde loop())
void performOTAUpdateTask(void* parameter); // Función que ejecuta la OTA (en otro hilo)
bool startOTATask(const char* url, const char* version); // Lanza la tarea OTA en otro núcleo
#endif /* LIBOTA_H */
