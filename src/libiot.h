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

#ifndef LIBIOT_H
#define LIBIOT_H

#include <Arduino.h>
// WiFi.h va declarado aqui aunque parezca que sobra. Hasta el nucleo 2.x
// llegaba de rebote a traves de WiFiClientSecure.h; del 3.x en adelante ya no,
// y la compilacion falla con "'WiFi' was not declared in this scope".
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <time.h>

// Pines del bus I2C. Los de fabrica de la ESP32-S3 son el 8 y el 9, que es como
// quedaron cableados los sensores en el proyecto Banano-iot. En las placas con
// camara esos pines ya estan ocupados por el modulo. Se fijan desde el .env con
// I2C_SDA e I2C_SCL cuando la placa lo necesite.
#ifndef I2C_SDA
#define I2C_SDA 8                   ///< SDA del bus I2C (TCS34725 y pantalla)
#endif
#ifndef I2C_SCL
#define I2C_SCL 9                   ///< SCL del bus I2C (TCS34725 y pantalla)
#endif

// Pines de los sensores, tomados del proyecto Banano-iot. Se pueden sobrescribir
// desde el .env con MQ135_PIN y LED_PIN.
#ifndef MQ135_PIN
#define MQ135_PIN 4                 ///< Salida analogica del MQ-135
#endif
#ifndef LED_PIN
#define LED_PIN 5                   ///< LED de iluminacion del TCS34725
#endif

#define MEASURE_INTERVAL 10         ///< Intervalo en segundos de las mediciones
#define ALERT_DURATION 60           ///< Duración aproximada en la pantalla de las alertas que se reciban

extern const char* MQTT_TOPIC_PUB; ///< Tópico donde el dispositivo publica: <país>/<estado>/<ciudad>/<id-dispositivo>/<usuario>/out
extern const char* MQTT_TOPIC_SUB; ///< Tópico al que el dispositivo se suscribe: <país>/<estado>/<ciudad>/<id-dispositivo>/<usuario>/in
extern const char* mqtt_server;     ///< Cambia por la dirección de tu servidor MQTT
extern const int mqtt_port;         ///< Puerto seguro (TLS)
extern const char* mqtt_user;       ///< Cambia por tu usuario MQTT
extern const char* mqtt_password;   ///< Cambia por tu contraseña MQTT
extern const char* root_ca;         ///< Certificado raíz de la autoridad de certificación en formato PEM
extern const char* s3_root_ca;      ///< Certificado raíz de Amazon (S3) para la descarga OTA
extern WiFiClientSecure espClient;  ///< Conexión TLS/SSL
extern PubSubClient client;         ///< Cliente MQTT

extern time_t now;                  ///< Timestamp de la fecha actual.
extern long long int measureTime;   ///< Tiempo de la última medición
extern long long int alertTime;     ///< Tiempo en que inició la última alerta
extern String alert;                ///< Mensaje para mostrar en la pantalla

/**
 * Medición de color del TCS34725 y de gas del MQ-135.
 *
 * r, g y b son reflectancias calibradas entre 0 y 1 (usando las referencias de
 * oscuro y blanco guardadas en NVS, con los valores de Banano-iot por defecto).
 * h, s y v son su equivalente HSV. c es el canal clear crudo.
 */
typedef struct {
  float r;
  float g;
  float b;
  float h;
  float s;
  float v;
  uint16_t c;
  float mqMv;       ///< Voltaje del MQ-135 en milivoltios
  float mqRs;       ///< Resistencia del sensor en kOhm
  float mqRatio;    ///< Rs / R0 (menor = más gas)
  bool tcsOk;       ///< El TCS34725 respondió al inicializar
  bool mqReady;     ///< El MQ-135 ya cumplió el precalentamiento
  bool valid;       ///< La lectura de color y el MQ-135 son utilizables
} SensorData;

void startI2C();                    ///< Abre el bus I2C en los pines configurados. Va antes que la pantalla
time_t setTime();                   ///< Función setTime que ajusta el tiempo del dispositivo con servidores SNTP
bool measure(SensorData * data);    ///< Función measure que verifica si ya es momento de hacer las mediciones de las variables
void reconnect();                   ///< Función que se ejecuta cuando se establece conexión con el servidor MQTT
void setupIoT();                    ///< Función setupIoT que configura el certificado raíz, el servidor MQTT y el puerto
void setupSensors();                ///< Función setupSensors que configura el TCS34725 y el MQ-135
void checkMQTT();                   ///< Función checkMQTT que verifica si el dispositivo está conectado al broker MQTT y si no lo está, intenta reconectar
String checkAlert();                ///< Función checkAlert que verifica si ha llegado alguna alerta al dispositivo
void receivedCallback(char* topic, byte* payload, unsigned int length); ///< Función receivedCallback que se ejecuta cuando llega un mensaje a la suscripción MQTT
void sendSensorData(const SensorData & data); ///< Función sendSensorData que publica la medición de los sensores al tópico configurado usando el cliente MQTT
String getMacAddress();             ///< Función getMacAddress que adquiere la dirección MAC del dispositivo y la retorna en formato de cadena  

#endif /* LIBIOT_H */
