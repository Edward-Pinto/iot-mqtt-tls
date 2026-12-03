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

#include <libiot.h>
#include <Adafruit_TCS34725.h>
#include <Preferences.h>
#include <libota.h>
#include <libstorage.h>

// Versión del firmware (debe coincidir con main.cpp)
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "v1.1.1"
#endif

//#define PRINT
#ifdef PRINT
#define PRINTD(x, y) Serial.println(x, y)
#define PRINTLN(x) Serial.println(x)
#define PRINT(x) Serial.print(x)
#else
#define PRINTD(x, y)
#define PRINTLN(x)
#define PRINT(x)
#endif

String alert = ""; //Mensaje de alerta
extern const char * client_id;  //ID del cliente MQTT

// ═══════════════════════════════════════════════════════════════════════
// SENSORES: TCS34725 (color) + MQ-135 (gas)
// Lógica portada de Banano-iot, incluida su calibración en NVS.
// ═══════════════════════════════════════════════════════════════════════

// Muestras que se promedian y umbrales de validez de la lectura de color.
static const int TCS_SAMPLES = 5;
static const int MQ_SAMPLES = 20;
static const float C_MAX = 60000.0f;   // por encima: sensor saturado
static const float V_MIN = 0.10f;      // por debajo: HSV ruidoso

// MQ-135 alimentado a 3.3 V, sin divisor de tensión.
static const float VCC_SENSOR = 3.3f;
static const float RL_KOHM = 10.0f;
static const float DIV_FACTOR = 1.0f;

// El MQ-135 necesita calentar antes de dar una medida confiable.
static const unsigned long MQ_WARMUP_MS = 15UL * 60UL * 1000UL;

struct CalColor {
  float blanco[3];
  float oscuro[3];
  bool okBlanco;
  bool okOscuro;
};

// Respaldo con los valores ya calibrados en Banano-iot. Se usa cuando la NVS
// no tiene una calibración propia.
static const CalColor CAL_DEFAULT = {{6910, 6839, 5158}, {23, 11, 12}, true, true};
static const float R0_DEFAULT = 20.75f;

static CalColor cal = {{1, 1, 1}, {0, 0, 0}, false, false};
static float r0 = R0_DEFAULT;
static bool tcsOk = false;

static Adafruit_TCS34725 tcs(TCS34725_INTEGRATIONTIME_154MS, TCS34725_GAIN_4X);

/**
 * Carga desde NVS la calibración de color y el R0 del MQ-135.
 * Si no hay datos válidos, quedan los valores por defecto de Banano-iot.
 */
static void loadCalibration() {
  cal = CAL_DEFAULT;
  r0 = R0_DEFAULT;

  Preferences prefs;
  if (!prefs.begin("cal", true)) return;
  if (prefs.getBytesLength("tcs") == sizeof(cal)) {
    prefs.getBytes("tcs", &cal, sizeof(cal));
  }
  r0 = prefs.getFloat("r0", R0_DEFAULT);
  prefs.end();

  // Si la NVS trae una calibración incompleta, se prefiere la de respaldo.
  if (!cal.okBlanco || !cal.okOscuro) cal = CAL_DEFAULT;
  if (r0 <= 0) r0 = R0_DEFAULT;
}

/**
 * Promedia n lecturas crudas del TCS34725 (R, G, B y clear).
 */
static void readTcsAverage(int n, float out[3], float &cOut) {
  float sr = 0, sg = 0, sb = 0, sc = 0;
  for (int i = 0; i < n; i++) {
    uint16_t r, g, b, c;
    tcs.getRawData(&r, &g, &b, &c);
    sr += r;
    sg += g;
    sb += b;
    sc += c;
  }
  out[0] = sr / n;
  out[1] = sg / n;
  out[2] = sb / n;
  cOut = sc / n;
}

/**
 * Convierte RGB crudo a reflectancia 0..1 usando las referencias de oscuro y
 * blanco de la calibración.
 */
static void calibrateRgb(float r, float g, float b, float &rc, float &gc, float &bc) {
  float raw[3] = {r, g, b};
  float res[3];
  for (int i = 0; i < 3; i++) {
    float rango = cal.blanco[i] - cal.oscuro[i];
    res[i] = (rango > 1) ? (raw[i] - cal.oscuro[i]) / rango : 0;
    res[i] = constrain(res[i], 0.0f, 1.0f);
  }
  rc = res[0];
  gc = res[1];
  bc = res[2];
}

/**
 * Convierte RGB a HSV: H en grados (0..360), S y V entre 0 y 1.
 */
static void rgbToHsv(float r, float g, float b, float &h, float &s, float &v) {
  float mx = max(r, max(g, b));
  float mn = min(r, min(g, b));
  float d = mx - mn;
  v = mx;
  s = (mx > 0) ? d / mx : 0;
  if (d < 1e-6f)    h = 0;
  else if (mx == r) h = 60.0f * fmodf((g - b) / d, 6.0f);
  else if (mx == g) h = 60.0f * ((b - r) / d + 2.0f);
  else              h = 60.0f * ((r - g) / d + 4.0f);
  if (h < 0) h += 360.0f;
}

/**
 * Promedia MQ_SAMPLES lecturas del MQ-135 y las devuelve en milivoltios.
 */
static float readMq135Mv() {
  long suma = 0;
  for (int i = 0; i < MQ_SAMPLES; i++) {
    suma += analogReadMilliVolts(MQ135_PIN);
    delay(5);
  }
  return suma / (float)MQ_SAMPLES;
}

/**
 * Resistencia del MQ-135 en kOhm a partir de su voltaje de salida.
 */
static float calculateRs(float mv) {
  float vout = (mv / 1000.0f) * DIV_FACTOR;
  if (vout < 0.01f) return -1;
  return RL_KOHM * (VCC_SENSOR - vout) / vout;
}


/**
 * Consulta y guarda el tiempo actual con servidores SNTP.
 */
time_t setTime() {
  //Sincroniza la hora del dispositivo con el servidor SNTP (Simple Network Time Protocol)
  Serial.print("Ajustando el tiempo usando SNTP");
  configTime(-5 * 3600, 0, "pool.ntp.org", "time.nist.gov"); //Configura la zona horaria y los servidores SNTP
  now = time(nullptr);              //Obtiene la hora actual
  while (now < 1700000000) {        //Espera a que el tiempo sea mayor a 1700000000 (1 de enero de 2024)
    delay(500);                     //Espera 500ms antes de volver a intentar obtener la hora
    Serial.print(".");
    now = time(nullptr);            //Obtiene la hora actual
  }
  Serial.println(" hecho!");
  struct tm timeinfo;               //Estructura que almacena la información de la hora
  gmtime_r(&now, &timeinfo);        //Obtiene la hora actual
  Serial.print("Tiempo actual: ");  //Una vez obtiene la hora, imprime en el monitor el tiempo actual
  Serial.print(asctime(&timeinfo));
  return now;
}

// Variable para debugging periódico
static unsigned long lastMQTTDebug = 0;
static const unsigned long MQTT_DEBUG_INTERVAL = 30000; // 30 segundos

/**
 * Conecta el dispositivo con el bróker MQTT usando
 * las credenciales establecidas.
 * Si ocurre un error lo imprime en la consola.
 */
void checkMQTT() {
  if (!client.connected()) {
    reconnect();
  }
  // Procesa mensajes MQTT entrantes (esto es crítico para recibir mensajes)
  // IMPORTANTE: client.loop() debe llamarse frecuentemente para recibir mensajes
  bool loopResult = client.loop();
  if (!loopResult && client.connected()) {
    // Si loop() retorna false pero estamos conectados, podría haber un problema
    Serial.println("⚠ client.loop() retornó false (podría indicar problema de conexión)");
  }
  
  // Debug periódico cada 30 segundos
  unsigned long now = millis();
  if (now - lastMQTTDebug > MQTT_DEBUG_INTERVAL) {
    lastMQTTDebug = now;
    Serial.println("=== Healthcheck MQTT (cada 30s) ===");
    Serial.print("Conectado: ");
    Serial.println(client.connected() ? "✅UP" : "❌DOWN");
  }
}

/**
 * Adquiere la dirección MAC del dispositivo y la retorna en formato de cadena.
 */
String getMacAddress() {
  uint8_t mac[6];
  // "ESP32-" son 6 caracteres, la MAC en hexadecimal son 12 y falta el
  // terminador nulo: 19 bytes. Con 18 snprintf truncaba el ultimo digito.
  char macStr[19];
  WiFi.macAddress(mac);
  snprintf(macStr, sizeof(macStr), "ESP32-%02X%02X%02X%02X%02X%02X", 
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(macStr);
}


/**
 * Función que se ejecuta cuando se establece conexión con el servidor MQTT
 */
void reconnect() {
  while (!client.connected()) { //Mientras no esté conectado al servidor MQTT
    Serial.println("=== Intentando conectar a MQTT ===");
    Serial.print("Servidor: ");
    Serial.println(mqtt_server);
    Serial.print("Puerto: ");
    Serial.println(mqtt_port);
    Serial.print("Usuario: ");
    Serial.println(mqtt_user);
    Serial.print("Client ID: ");
    Serial.println(client_id);
    Serial.print("Conectando...");
    if (client.connect(client_id, mqtt_user, mqtt_password)) { //Intenta conectarse al servidor MQTT
      Serial.println(" ✓ CONECTADO");
      
      // CRÍTICO: Reconfigurar el callback después de reconectar
      client.setCallback(receivedCallback);
      Serial.println("✓ Callback reconfigurado después de reconexión");
      
      // Imprimir versión del firmware al conectar (usar versión guardada)
      String firmwareVersion = getFirmwareVersion();
      Serial.print("Firmware: ");
      Serial.println(firmwareVersion);
      
      Serial.println("=== Suscripciones MQTT ===");
      // Se suscribe al tópico de suscripción con QoS 1
      bool subResult = client.subscribe(MQTT_TOPIC_SUB, 1);
      if (subResult) {
        Serial.println("✓ Suscrito exitosamente a " + String(MQTT_TOPIC_SUB));
      } else {
        Serial.println("✗ Error al suscribirse a " + String(MQTT_TOPIC_SUB));
      }
      
      // Procesar mensajes para confirmar suscripciones
      client.loop();
      delay(100); // Dar tiempo para procesar
      
      setupOTA(client); //Configura la funcionalidad OTA
      
      // Procesar mensajes nuevamente después de suscribirse a OTA
      client.loop();
      delay(100);
      
      Serial.println("==========================");
      Serial.println("Listo para recibir mensajes MQTT");
    } else {
      Serial.println(" ✗ FALLÓ");
      Serial.println("Problema con la conexión, revise los valores de las constantes MQTT");
      int state = client.state();
      Serial.print("Código de error = ");
      alert = "MQTT error: " + String(state);
      Serial.println(state);
      if ( client.state() == MQTT_CONNECT_UNAUTHORIZED ) ESP.deepSleep(0);
      delay(5000); // Espera 5 segundos antes de volver a intentar
    }
  }
}


/**
 * Función setupIoT que configura el certificado raíz, el servidor MQTT y el puerto
 */
/**
 * Abre el bus I2C en los pines configurados.
 *
 * Tiene que ejecutarse ANTES de startDisplay(): la biblioteca de la pantalla
 * abre el bus por su cuenta en los pines de fabrica si lo encuentra cerrado, y
 * entonces el sensor queda en unos pines y el bus en otros.
 */
void startI2C() {
  Wire.begin(I2C_SDA, I2C_SCL);
  Serial.printf("Bus I2C en SDA=%d, SCL=%d\n", I2C_SDA, I2C_SCL);
}

void setupIoT() {
  espClient.setCACert(root_ca); //Configura el certificado raíz de la autoridad de certificación
  client.setServer(mqtt_server, mqtt_port);   //Configura el servidor MQTT y el puerto seguro
  
  // Configurar buffer más grande para mensajes grandes (por defecto es 256 bytes)
  client.setBufferSize(1024);
  
  client.setCallback(receivedCallback);       //Configura la función que se ejecutará cuando lleguen mensajes a la suscripción
  Serial.println("=== Configuración MQTT ===");
  Serial.print("Servidor MQTT: ");
  Serial.println(mqtt_server);
  Serial.print("Puerto MQTT: ");
  Serial.println(mqtt_port);
  Serial.print("Usuario MQTT: ");
  Serial.println(mqtt_user);
  Serial.print("Client ID: ");
  Serial.println(client_id);
  Serial.print("Buffer size: ");
  Serial.println(client.getBufferSize());
  Serial.println("Callback MQTT configurado: receivedCallback");
  Serial.println("==========================");
  setTime();                    //Ajusta el tiempo del dispositivo con servidores SNTP
  setupSensors();               //Configura el TCS34725 y el MQ-135
}


/**
 * Configura el TCS34725 y el MQ-135 con sus pines y su calibración.
 *
 * El bus I2C ya viene abierto por startI2C(), de modo que el TCS34725 comparte
 * bus con la pantalla sin reabrirlo en otros pines.
 */
void setupSensors() {
  analogReadResolution(12);
  analogSetPinAttenuation(MQ135_PIN, ADC_11db);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  loadCalibration();
  tcsOk = tcs.begin(TCS34725_ADDRESS, &Wire);

  Serial.println("=== Configuración de sensores ===");
  Serial.printf("TCS34725: %s (SDA=%d, SCL=%d)\n",
                tcsOk ? "OK" : "NO detectado", I2C_SDA, I2C_SCL);
  Serial.printf("Calibración color: blanco=%s oscuro=%s\n",
                cal.okBlanco ? "OK" : "NO", cal.okOscuro ? "OK" : "NO");
  Serial.printf("MQ-135: GPIO%d | R0=%.2f kOhm\n", MQ135_PIN, r0);
  Serial.println("=================================");
}


/**
 * Verifica si ya es momento de hacer las mediciones de los sensores.
 * Si ya es tiempo, mide color y gas, y deja el resultado en data.
 */
bool measure(SensorData * data) {
  if ((millis() - measureTime) < MEASURE_INTERVAL * 1000) return false;

  PRINTLN("\nMidiendo variables...");
  measureTime = millis();
  if (data == nullptr) return false;

  float raw[3], clearAvg;
  readTcsAverage(TCS_SAMPLES, raw, clearAvg);
  calibrateRgb(raw[0], raw[1], raw[2], data->r, data->g, data->b);
  rgbToHsv(data->r, data->g, data->b, data->h, data->s, data->v);
  data->c = (uint16_t)clearAvg;

  data->mqMv = readMq135Mv();
  data->mqRs = calculateRs(data->mqMv);
  data->mqRatio = (r0 > 0 && data->mqRs > 0) ? data->mqRs / r0 : 0;

  data->tcsOk = tcsOk;
  data->mqReady = millis() >= MQ_WARMUP_MS;

  bool colorOk = tcsOk && (clearAvg < C_MAX) && (data->v >= V_MIN);
  data->valid = colorOk && data->mqReady && (data->mqRatio > 0);

  Serial.printf("TCS34725: R=%.3f G=%.3f B=%.3f H=%.1f S=%.3f V=%.3f C=%u%s\n",
                data->r, data->g, data->b, data->h, data->s, data->v,
                (unsigned)data->c, colorOk ? "" : " (no válido)");
  Serial.printf("MQ-135: %.0f mV | Rs=%.2f kOhm | ratio=%.3f%s\n",
                data->mqMv, data->mqRs, data->mqRatio,
                data->mqReady ? "" : " (precalentando)");
  return true;
}

/**
 * Verifica si ha llegdo alguna alerta al dispositivo.
 * Si no ha llegado devuelve OK, de lo contrario retorna la alerta.
 * También asigna el tiempo en el que se dispara la alerta.
 */
String checkAlert() {
  if (alert.length() != 0) {
    if ((millis() - alertTime) >= ALERT_DURATION * 1000 ) {
      alert = "";
      alertTime = millis();
    }
    return alert;
  } else return "OK";
}

/**
 * Publica la medición del TCS34725 y del MQ-135 al tópico configurado.
 *
 * El JSON va anidado por sensor para que el backend distinga de dónde viene
 * cada campo:
 *   {"tcs":{"r":..,"g":..,"b":..,"h":..,"s":..,"v":..,"c":..,"ok":..},
 *    "mq135":{"mv":..,"rs":..,"ratio":..,"ok":..},"valido":..}
 */
void sendSensorData(const SensorData & data) {
  String payload = "{";
  payload += "\"tcs\":{";
  payload += "\"r\":" + String(data.r, 4) + ",";
  payload += "\"g\":" + String(data.g, 4) + ",";
  payload += "\"b\":" + String(data.b, 4) + ",";
  payload += "\"h\":" + String(data.h, 1) + ",";
  payload += "\"s\":" + String(data.s, 3) + ",";
  payload += "\"v\":" + String(data.v, 3) + ",";
  payload += "\"c\":" + String((unsigned)data.c) + ",";
  payload += "\"ok\":" + String(data.tcsOk ? "true" : "false");
  payload += "},";
  payload += "\"mq135\":{";
  payload += "\"mv\":" + String(data.mqMv, 0) + ",";
  payload += "\"rs\":" + String(data.mqRs, 2) + ",";
  payload += "\"ratio\":" + String(data.mqRatio, 3) + ",";
  payload += "\"ok\":" + String(data.mqReady ? "true" : "false");
  payload += "},";
  payload += "\"valido\":" + String(data.valid ? "true" : "false");
  payload += "}";

  // Una linea por publicacion, siempre visible: sin ella no hay forma de saber
  // desde el monitor si el dato salio. El valor de retorno importa, porque
  // publish() devuelve false en silencio si el mensaje no cabe en el buffer.
  bool enviado = client.publish(MQTT_TOPIC_PUB, payload.c_str());
  Serial.printf("%s %s %s\n", enviado ? "->" : "x ", MQTT_TOPIC_PUB, payload.c_str());
  if (!enviado) {
    Serial.printf("   no se pudo publicar; buffer de %u bytes para %u\n",
                  client.getBufferSize(), (unsigned)payload.length() + 2 + strlen(MQTT_TOPIC_PUB));
  }
}


/**
 * Función que se ejecuta cuando llega un mensaje a la suscripción MQTT.
 * Construye el mensaje que llegó y si contiene ALERT lo asgina a la variable 
 * alert que es la que se lee para mostrar los mensajes.
 * También verifica si el mensaje es para actualización OTA.
 */
void receivedCallback(char* topic, byte* payload, unsigned int length) {
  Serial.println("\n*** CALLBACK MQTT DISPARADO ***");
  Serial.print("Topic recibido: [");
  Serial.print(topic);
  Serial.print("] (longitud payload: ");
  Serial.print(length);
  Serial.println(")");
  
  // Crear buffer para el payload (agregar null terminator)
  // Usar String para evitar problemas con VLA
  String data = "";
  for (unsigned int i = 0; i < length; i++) {
    data += (char)payload[i];
  }
  
  Serial.print("Payload: ");
  Serial.println(data);
  
  // Compara el topic recibido con el topic OTA
  String topicStr = String(topic);
  String otaTopicStr = String(OTA_TOPIC);
  
  Serial.println("--- Comparación de topics ---");
  Serial.print("Topic recibido: '");
  Serial.print(topicStr);
  Serial.print("' (longitud: ");
  Serial.print(topicStr.length());
  Serial.println(")");
  Serial.print("OTA_TOPIC esperado: '");
  Serial.print(otaTopicStr);
  Serial.print("' (longitud: ");
  Serial.print(otaTopicStr.length());
  Serial.println(")");
  Serial.print("¿Coinciden? ");
  Serial.println(topicStr == otaTopicStr ? "SÍ" : "NO");
  
  // Verifica si el mensaje es para actualización OTA
  if (topicStr == otaTopicStr) {
    Serial.println("✓✓✓ Mensaje OTA detectado, procesando...");
    checkOTAUpdate(data.c_str());
    return;
  }
  
  // Verifica si el mensaje contiene una alerta
  if (data.indexOf("ALERT") >= 0) {
    Serial.println("✓ Mensaje ALERT detectado");
    alert = data; // Si el mensaje contiene la palabra ALERT, se asigna a la variable alert
  } else {
    Serial.println("⚠ Mensaje recibido pero no es OTA ni ALERT");
  }
  Serial.println("*** FIN CALLBACK ***\n");
}

/**
 * Función de prueba: Publica un mensaje de prueba y verifica recepción
 * Útil para diagnosticar problemas de MQTT
 */
void testMQTTCallback() {
  if (!client.connected()) {
    Serial.println("⚠ No se puede probar: cliente MQTT no conectado");
    return;
  }
  
  Serial.println("=== TEST MQTT CALLBACK ===");
  Serial.println("Este test verifica que el callback funciona correctamente");
  Serial.println("Publicando mensaje de prueba...");
  
  // Publicar un mensaje de prueba al topic de entrada (para que el dispositivo lo reciba)
  String testTopic = String(MQTT_TOPIC_SUB);
  String testMessage = "TEST_MESSAGE_FROM_SELF";
  
  bool pubResult = client.publish(testTopic.c_str(), testMessage.c_str());
  if (pubResult) {
    Serial.println("✓ Mensaje de prueba publicado");
    Serial.println("Esperando recibirlo en el callback...");
    Serial.println("(Si el callback funciona, deberías ver '*** CALLBACK MQTT DISPARADO ***' arriba)");
  } else {
    Serial.println("✗ Error al publicar mensaje de prueba");
  }
  
  // Procesar mensajes varias veces para asegurar recepción
  for (int i = 0; i < 10; i++) {
    client.loop();
    delay(100);
  }
  
  Serial.println("=== FIN TEST ===");
}