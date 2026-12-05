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

#include <libota.h>
#include <liblog.h>
#include <libiot.h>
#include <libstorage.h>
#include <libdisplay.h>
#include <cstring>
#include <cstdlib>

// Versión del firmware (debe coincidir con main.cpp)
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "v1.1.1"
#endif

// Version que se esta instalando y ultimo porcentaje que se pinto en la
// pantalla. Viven aqui porque el aviso de progreso de la biblioteca Update
// espera un puntero a funcion, y una funcion que captura variables no lo es.
static String versionEnCurso = "";
static int ultimoPorcentajePintado = -1;


/**
 * Configuración inicial de OTA
 */
void setupOTA(PubSubClient& client) {
    Log.println("--- Configurando OTA ---");
    Log.print("OTA_TOPIC definido: ");
    Log.println(OTA_TOPIC);
    
    // Inicializa la biblioteca Update
    Update.onProgress([](unsigned int progress, unsigned int total) {
        unsigned int porcentaje = total ? (progress * 100) / total : 0;
        Log.printf("Progreso: %u%%\r", porcentaje);

        // La pantalla se repinta cada 5 %, no en cada trozo descargado: el bus
        // I2C es lento y dibujar cerca de mil veces alarga la descarga sin que
        // nadie note la diferencia.
        if ((int)porcentaje >= ultimoPorcentajePintado + 5 || porcentaje == 100) {
            ultimoPorcentajePintado = (int)porcentaje;
            displayOTA(versionEnCurso, (int)porcentaje);
        }
    });
    
    // Suscribe al tópico de OTA
    subscribeToOTATopic(client);
    
    Log.println("--- OTA configurado ---");
}

/**
 * Suscribe al tópico de OTA
 */
void subscribeToOTATopic(PubSubClient & client) {
    // Verifica si el cliente MQTT está conectado
    if (!client.connected()) {
        Log.println("Cliente MQTT no conectado. No se puede suscribir al tópico OTA.");
        return;
    }
    
    Log.print("Intentando suscribirse a: '");
    Log.print(OTA_TOPIC);
    Log.println("'");
    
    // Suscribe con QoS 1 para asegurar la entrega
    bool result = client.subscribe(OTA_TOPIC, 1);
    if (result) {
        Log.println("✓ Suscrito exitosamente al tópico OTA: " + String(OTA_TOPIC));
        // Procesar mensajes inmediatamente para confirmar suscripción
        client.loop();
        delay(50);
        Log.println("✓ Procesamiento de mensajes después de suscripción OTA completado");
    } else {
        Log.println("✗ Error al suscribirse al tópico OTA: " + String(OTA_TOPIC));
        Log.print("Estado del cliente: ");
        Log.println(client.state());
    }
}

/**
 * Verifica si hay actualizaciones disponibles
 * Procesa el mensaje JSON recibido en el tópico OTA
 */
void checkOTAUpdate(const char* payload) {
    Log.println("Mensaje OTA recibido: " + String(payload));
    String currentVersion = getFirmwareVersion();
    Log.print("Versión actual del firmware: ");
    Log.println(currentVersion);
    
    // Parsea el JSON
    StaticJsonDocument<512> doc;
    DeserializationError error = deserializeJson(doc, payload);
    
    if (error) {
        Log.print("Error al parsear JSON: ");
        Log.println(error.c_str());
        return;
    }
    
    // Verifica si el JSON contiene la URL
    if (doc.containsKey("url")) {
        const char* url = doc["url"];
        const char* version = doc["version"] | "desconocida";
        
        String currentVersion = getFirmwareVersion();
        Log.print("Versión actual: ");
        Log.println(currentVersion);
        Log.println("Versión anunciada: " + String(version));

        // El aviso se publica retenido, de modo que el broker lo entrega otra
        // vez en cada reconexión. Sin esta comparación el dispositivo volvería
        // a descargar e instalar el mismo binario en cada arranque, en bucle.
        if (strcmp(version, "desconocida") != 0 && currentVersion == String(version)) {
            Log.println("Ya está instalada: no se hace nada");
            return;
        }

        Log.println("URL de actualización: " + String(url));

        // Lanza tarea OTA con URL y versión
        startOTATask(url, version);
    } else {
        Log.println("Mensaje OTA inválido: No contiene URL");
    }
}


/**
 * Lanza la tarea OTA en otro núcleo
 */
void startOTATask(const char* url, const char* version) {
    // Crear estructura con datos para la tarea
    OTAData* otaData = (OTAData*)malloc(sizeof(OTAData));
    if (otaData == NULL) {
        Log.println("Error: No se pudo asignar memoria para OTA");
        return;
    }
    
    // Hacer copias en heap para que sobrevivan en la tarea
    // Usar malloc + strcpy en lugar de strdup para mayor compatibilidad
    size_t urlLen = strlen(url) + 1;
    size_t versionLen = strlen(version) + 1;
    
    otaData->url = (char*)malloc(urlLen);
    otaData->version = (char*)malloc(versionLen);
    
    if (otaData->url == NULL || otaData->version == NULL) {
        Log.println("Error: No se pudo asignar memoria para strings OTA");
        free(otaData->url);
        free(otaData->version);
        free(otaData);
        return;
    }
    
    strcpy(otaData->url, url);
    strcpy(otaData->version, version);

    xTaskCreatePinnedToCore(
        performOTAUpdateTask, // función
        "OTA_Task",           // nombre de la tarea
        8192,                 // tamaño del stack
        otaData,              // parámetro (puntero a estructura OTAData)
        1,                    // prioridad
        NULL,                 // handle
        1                     // núcleo (Core 1)
    );
}


/**
 * Suelta la memoria que startOTATask reservo para la tarea.
 *
 * Estaba repetida en los cinco caminos de salida de la funcion de abajo, que
 * es la forma mas comoda de olvidarse de uno.
 */
static void liberarDatosOTA(OTAData* datos) {
    // Por aqui salen los seis caminos de la tarea, el bueno y los cinco malos,
    // asi que es el sitio donde la pantalla vuelve al bucle principal.
    displayOTAFinalizada();

    if (datos == NULL) return;
    free(datos->url);
    free(datos->version);
    free(datos);
}

/**
 * Descarga el firmware nuevo y lo graba en la particion de reserva.
 *
 * Corre en su propia tarea porque la descarga tarda, y el bucle principal
 * tiene que seguir atendiendo al broker mientras tanto.
 */
void performOTAUpdateTask(void* parameter) {
    OTAData* otaData = (OTAData*)parameter;
    const char* url = otaData->url;
    const char* version = otaData->version;

    Log.println("Iniciando actualización OTA desde: " + String(url));
    Log.println("Nueva versión: " + String(version));

    // Se exige HTTPS. Una actualizacion por HTTP la puede cambiar cualquiera
    // que este en el camino, y lo que se graba aqui es el programa entero: no
    // hay nada mas grave que el dispositivo pueda aceptar de un desconocido.
    if (strncmp(url, "https://", 8) != 0) {
        Log.println("La dirección del firmware no es HTTPS; se descarta");
        liberarDatosOTA(otaData);
        vTaskDelete(NULL);
        return;
    }

    // El mismo certificado raíz con el que se habla al broker. Sin esta línea
    // la biblioteca acepta cualquier certificado, y entonces el HTTPS solo
    // cifra: no dice nada de con quién se está hablando.
    WiFiClientSecure cliente;
    cliente.setCACert(root_ca);

    HTTPClient http;
    if (!http.begin(cliente, url)) {
        Log.println("No se pudo abrir la conexión con el almacenamiento");
        liberarDatosOTA(otaData);
        vTaskDelete(NULL);
        return;
    }
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

    int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        // Un 403 aquí suele significar que el objeto no es legible; un -1, que
        // la comprobación del certificado falló.
        Log.printf("Error HTTP: %d\n", httpCode);
        http.end();
        liberarDatosOTA(otaData);
        vTaskDelete(NULL);
        return;
    }

    // getSize devuelve -1 cuando la respuesta viene troceada y el servidor no
    // anuncia el tamaño. Antes ese -1 se usaba como tope de un bucle con
    // contador sin signo, de modo que el tope se convertia en un numero
    // enorme y la descarga no terminaba nunca.
    int contentLength = http.getSize();
    bool tamanoConocido = contentLength > 0;
    if (tamanoConocido) {
        Log.printf("Tamaño del firmware: %d bytes\n", contentLength);
    } else {
        Log.println("El servidor no anuncia el tamaño; se descarga hasta que cierre");
    }

    if (!Update.begin(tamanoConocido ? (size_t)contentLength : UPDATE_SIZE_UNKNOWN)) {
        Log.println("No hay espacio suficiente para la actualización");
        http.end();
        liberarDatosOTA(otaData);
        vTaskDelete(NULL);
        return;
    }

    // La pantalla pasa a mostrar el avance. Se pinta el 0 % antes de leer el
    // primer trozo para que quien mire la placa vea que algo empezo.
    versionEnCurso = String(version);
    ultimoPorcentajePintado = -1;
    displayOTA(versionEnCurso, 0);

    uint8_t buff[OTA_BUFFER_SIZE] = { 0 };
    WiFiClient* stream = http.getStreamPtr();

    size_t written = 0;
    unsigned long ultimoByte = millis();

    while (http.connected() && (!tamanoConocido || written < (size_t)contentLength)) {
        size_t disponible = stream->available();
        if (disponible) {
            size_t aLeer = disponible < sizeof(buff) ? disponible : sizeof(buff);
            size_t leidos = stream->readBytes(buff, aLeer);

            if (Update.write(buff, leidos) != leidos) {
                Log.println("Error al escribir en la memoria flash");
                Update.abort();
                http.end();
                liberarDatosOTA(otaData);
                vTaskDelete(NULL);
                return;
            }
            written += leidos;
            ultimoByte = millis();
        } else if (millis() - ultimoByte > OTA_ESPERA_MAXIMA_MS) {
            // Sin este tope, un enlace que se corta a media descarga dejaba la
            // tarea dando vueltas para siempre, con la particion a medio
            // escribir y sin que nadie se enterara.
            Log.printf("La descarga se quedó sin datos tras %lu s; se aborta\n",
                          OTA_ESPERA_MAXIMA_MS / 1000);
            Update.abort();
            http.end();
            liberarDatosOTA(otaData);
            vTaskDelete(NULL);
            return;
        }
        delay(1);  // respirito para el watchdog
    }

    // Con el tamaño conocido se exige que no falte nada; sin él, se da por
    // terminada la descarga cuando el servidor cierra.
    if (Update.end(!tamanoConocido)) {
        Log.printf("Actualización completada correctamente (%u bytes)\n",
                      (unsigned)written);

        // Guardar la nueva versión en memoria no volátil antes de reiniciar
        Log.print("Guardando nueva versión en memoria no volátil: ");
        Log.println(version);
        if (saveFirmwareVersion(String(version))) {
            Log.println("Versión guardada correctamente");
        } else {
            Log.println("Error al guardar la versión (continuando igualmente)");
        }

        http.end();
        liberarDatosOTA(otaData);
        delay(1000);
        ESP.restart();
    } else {
        Log.println("Error al finalizar la actualización: " + String(Update.errorString()));
        http.end();
        liberarDatosOTA(otaData);
        vTaskDelete(NULL);
    }
}
