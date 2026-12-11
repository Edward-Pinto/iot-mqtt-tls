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
#include <esp_ota_ops.h>
#include "firmware_version.h"

// Version que se esta instalando y ultimo porcentaje que se pinto en la
// pantalla. Viven aqui porque el aviso de progreso de la biblioteca Update
// espera un puntero a funcion, y una funcion que captura variables no lo es.
static String versionEnCurso = "";
static int ultimoPorcentajePintado = -1;

// Una sola OTA a la vez. El callback solo deja la orden; el bucle principal la
// arranca. Sin este guard, un aviso retenido repetido (o un duplicado de QoS 1)
// lanzaba dos tareas que compartian la instancia global de Update y corrompian
// la imagen a medio escribir.
static bool otaPendiente = false;
static volatile bool otaEnCurso = false;
static String otaUrlPendiente = "";
static String otaVersionPendiente = "";

// Version que ya fallo en este arranque. El aviso va retenido, de modo que el
// broker lo reentrega en cada reconexion; sin esta marca, una URL caducada
// (403) o un fallo de red se reintentarian en bucle hasta que la placa se
// quedara sin intentos. Vive solo en RAM: al reiniciar se olvida y se puede
// volver a intentar. Se protege porque la escribe la tarea OTA y la lee el
// callback del bucle principal.
static char versionFallida[40] = "";
static portMUX_TYPE muxVersionFallida = portMUX_INITIALIZER_UNLOCKED;

static void marcarVersionFallida(const char* version) {
    if (version == nullptr || version[0] == '\0') return;

    portENTER_CRITICAL(&muxVersionFallida);
    strncpy(versionFallida, version, sizeof(versionFallida) - 1);
    versionFallida[sizeof(versionFallida) - 1] = '\0';
    portEXIT_CRITICAL(&muxVersionFallida);

    Log.println("Versión marcada como fallida hasta el próximo reinicio: " +
                String(version));
}

static bool esVersionFallida(const char* version) {
    if (version == nullptr || version[0] == '\0') return false;

    char copia[sizeof(versionFallida)];
    portENTER_CRITICAL(&muxVersionFallida);
    strncpy(copia, versionFallida, sizeof(copia) - 1);
    copia[sizeof(copia) - 1] = '\0';
    portEXIT_CRITICAL(&muxVersionFallida);

    return strcmp(copia, version) == 0;
}


/**
 * Configuración inicial de OTA
 */
void setupOTA() {
    // reconnect() llama aquí en cada reconexión; el manejador de progreso se
    // registra una sola vez y no se toca si ya hay una OTA en marcha.
    static bool configurado = false;
    if (configurado) return;
    configurado = true;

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
    
    // No se vuelve a suscribir aqui: reconnect() ya se suscribio a
    // MQTT_TOPIC_SUB (que es OTA_TOPIC). Suscribirse dos veces al mismo topico
    // hacia que un aviso retenido se entregara duplicado.
    
    Log.println("--- OTA configurado ---");
}

/**
 * Verifica si hay actualizaciones disponibles y deja la orden en cola.
 *
 * Se llama desde el callback MQTT, que corre en el bucle principal. Aquí solo
 * se valida y se guarda la orden: la descarga la arranca processPendingOTA()
 * desde loop(), de modo que el callback no se queda trabajando y dos avisos no
 * pueden solaparse.
 */
void checkOTAUpdate(const char* payload) {
    if (payload == nullptr || payload[0] == '\0') {
        Log.println("Aviso OTA vacío (mensaje retenido borrado); se ignora");
        return;
    }

    // No se imprime el payload completo: la URL prefirmada lleva la firma de
    // AWS y el identificador de la clave. Con el tamaño basta para depurar.
    Log.println("Mensaje OTA recibido (" + String(strlen(payload)) + " bytes)");

    // Si ya hay una orden en cola o una descarga en marcha, este aviso es un
    // duplicado (retenido reenviado o QoS 1 repetido): no se encola otra vez.
    if (otaPendiente || otaEnCurso) {
        Log.println("Ya hay una OTA pendiente o en curso; se ignora el duplicado");
        return;
    }

    String currentVersion = getFirmwareVersion();
    Log.print("Versión actual del firmware: ");
    Log.println(currentVersion);
    
    // Parsea el JSON. El aviso ronda los 392 bytes (la URL de S3 es larga),
    // así que 512 quedaba justo y cualquier campo extra lo truncaba.
    StaticJsonDocument<1024> doc;
    DeserializationError error = deserializeJson(doc, payload);
    
    if (error) {
        Log.print("Error al parsear JSON: ");
        Log.println(error.c_str());
        return;
    }
    
    if (!doc.containsKey("url")) {
        Log.println("Mensaje OTA inválido: No contiene URL");
        return;
    }

    const char* url = doc["url"];
    const char* version = doc["version"] | "desconocida";
    Log.println("Versión anunciada: " + String(version));

    // El aviso se publica retenido, de modo que el broker lo entrega otra
    // vez en cada reconexión. Sin esta comparación el dispositivo volvería
    // a descargar e instalar el mismo binario en cada arranque, en bucle.
    if (strcmp(version, "desconocida") != 0 && currentVersion == String(version)) {
        Log.println("Ya está instalada: no se hace nada");
        return;
    }

    // Si esa misma versión ya falló en este arranque (URL caducada, corte de
    // red, imagen inválida...), no se reintenta en cada reconexión. Un reinicio
    // limpia la marca y permite volver a probar.
    if (esVersionFallida(version)) {
        Log.println("Esa versión ya falló en este arranque; no se reintenta "
                    "hasta reiniciar");
        return;
    }

    // Tampoco se imprime la URL completa por el mismo motivo: la firma caduca,
    // pero mientras vive sirve para descargar el firmware sin credenciales.
    Log.println("URL de actualización recibida (" + String(strlen(url)) +
                " caracteres)");

    otaUrlPendiente = String(url);
    otaVersionPendiente = String(version);
    otaPendiente = true;
    Log.println("OTA en cola; se ejecutará desde el bucle principal");
}

/**
 * Arranca la OTA que el callback dejó pendiente.
 *
 * Se llama desde loop(), no desde el callback. La descarga sigue corriendo en
 * su propia tarea para que el cliente MQTT siga atendiendo al broker, pero el
 * guard de arriba impide que haya más de una a la vez.
 */
void processPendingOTA() {
    if (!otaPendiente || otaEnCurso) return;

    otaPendiente = false;
    otaEnCurso = true;

    Log.println("Ejecutando OTA pendiente: versión " + otaVersionPendiente);
    if (!startOTATask(otaUrlPendiente.c_str(), otaVersionPendiente.c_str())) {
        // Sin tarea no hay descarga. Se marca igual para que el retenido no
        // vuelva a encolar el mismo intento en la próxima reconexión.
        marcarVersionFallida(otaVersionPendiente.c_str());
        otaEnCurso = false;
        Log.println("No se pudo lanzar la tarea OTA");
    }
}


/**
 * Lanza la tarea OTA en otro núcleo.
 *
 * La tarea no toca el cliente MQTT: PubSubClient no es seguro entre tareas y
 * compartirlo con loop() corrompe la conexión. El progreso sale por el puerto
 * serie y por la pantalla; loop() sigue siendo el único que habla con el broker.
 *
 * Devuelve true si la tarea quedó creada.
 */
bool startOTATask(const char* url, const char* version) {
    // Crear estructura con datos para la tarea
    OTAData* otaData = (OTAData*)malloc(sizeof(OTAData));
    if (otaData == NULL) {
        Log.println("Error: No se pudo asignar memoria para OTA");
        return false;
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
        return false;
    }
    
    strcpy(otaData->url, url);
    strcpy(otaData->version, version);

    BaseType_t creada = xTaskCreatePinnedToCore(
        performOTAUpdateTask, // función
        "OTA_Task",           // nombre de la tarea
        OTA_TASK_STACK,       // stack: mínimo 8 KB para TLS + HTTPClient
        otaData,              // parámetro (puntero a estructura OTAData)
        1,                    // prioridad
        NULL,                 // handle
        1                     // núcleo (Core 1)
    );

    if (creada != pdPASS) {
        Log.println("Error: no se pudo crear la tarea OTA");
        free(otaData->url);
        free(otaData->version);
        free(otaData);
        return false;
    }

    return true;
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
 * Cierra una tarea OTA que no llegó a completarse: libera los datos, permite
 * un intento nuevo y elimina la tarea actual.
 *
 * No se llama a Update.abort() ni a Update.end() aquí: cada salida decide si
 * había una actualización iniciada que abortar. Tras un begin() fallido no hay
 * nada que finalizar.
 */
static void terminarTareaOTA(OTAData* datos) {
    liberarDatosOTA(datos);
    otaEnCurso = false;
    vTaskDelete(NULL);
}

/**
 * Descarga el firmware nuevo y lo graba en la particion de reserva.
 *
 * Corre en su propia tarea porque la descarga tarda, y el bucle principal
 * tiene que seguir atendiendo al broker mientras tanto. Esta tarea no toca
 * PubSubClient: solo escribe en el puerto serie y en la pantalla. El cliente
 * MQTT lo usa exclusivamente loop().
 */
void performOTAUpdateTask(void* parameter) {
    OTAData* otaData = (OTAData*)parameter;
    const char* url = otaData->url;
    const char* version = otaData->version;

    Log.println("Iniciando actualización OTA de la versión " + String(version));

    // Se exige HTTPS. Una actualizacion por HTTP la puede cambiar cualquiera
    // que este en el camino, y lo que se graba aqui es el programa entero: no
    // hay nada mas grave que el dispositivo pueda aceptar de un desconocido.
    if (strncmp(url, "https://", 8) != 0) {
        Log.println("La dirección del firmware no es HTTPS; se descarta");
        marcarVersionFallida(version);
        terminarTareaOTA(otaData);
        return;
    }

    // Cliente TLS propio para S3. No se reutiliza espClient (el del broker):
    // PubSubClient no es seguro entre tareas y, ademas, cada servicio tiene su
    // propia autoridad de confianza. La raíz de Amazon Trust Services es la que
    // firma el almacén en S3; no sirve la del broker.
    WiFiClientSecure clienteS3;
    clienteS3.setCACert(s3_root_ca);

    HTTPClient http;
    if (!http.begin(clienteS3, url)) {
        Log.println("No se pudo abrir la conexión con el almacenamiento");
        marcarVersionFallida(version);
        terminarTareaOTA(otaData);
        return;
    }
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

    // Con la sesión TLS del broker ya abierta, el handshake con S3 añade otra.
    // En la N8 no hay PSRAM: por debajo de unos 80 KB libres el handshake puede
    // fallar y el fallo aparece como un -1 sin explicación.
    uint32_t heapAntes = ESP.getFreeHeap();
    Log.printf("Heap libre antes de la descarga OTA: %u bytes\n",
               (unsigned)heapAntes);
    if (heapAntes < OTA_HEAP_MINIMO) {
        Log.println("Aviso: heap bajo; el handshake TLS con S3 puede fallar");
    }

    int httpCode = http.GET();
    if (httpCode == HTTP_CODE_FORBIDDEN || httpCode == HTTP_CODE_BAD_REQUEST) {
        // La URL prefirmada de S3 caduca. Un 403 (o un 400) aquí no es un fallo
        // de red: reintentarlo con el mismo enlace retenido no va a funcionar.
        Log.printf("La URL del firmware caducó o fue rechazada (HTTP %d)\n",
                   httpCode);
        marcarVersionFallida(version);
        http.end();
        terminarTareaOTA(otaData);
        return;
    }
    if (httpCode != HTTP_CODE_OK) {
        // Cualquier otro fallo se marca igual: el aviso está retenido y el
        // broker lo reentrega en cada reconexión.
        Log.printf("Error HTTP: %d\n", httpCode);
        marcarVersionFallida(version);
        http.end();
        terminarTareaOTA(otaData);
        return;
    }

    Log.printf("Heap libre con la sesión S3 abierta: %u bytes\n",
               (unsigned)ESP.getFreeHeap());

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

    // Diagnóstico de la ranura que se va a usar. Si no hay ninguna, el
    // problema está en la tabla de particiones que tiene grabada la placa,
    // no en el certificado ni en la descarga.
    const esp_partition_t* particionOTA = esp_ota_get_next_update_partition(NULL);
    if (particionOTA == NULL) {
        Log.println("No hay partición OTA: la tabla grabada no tiene ota_0/ota_1");
    } else {
        Log.printf("Partición OTA: %s (%u bytes)\n", particionOTA->label,
                   (unsigned)particionOTA->size);
        if (tamanoConocido && (size_t)contentLength > particionOTA->size) {
            Log.printf("El firmware (%d bytes) no cabe en la partición (%u bytes)\n",
                       contentLength, (unsigned)particionOTA->size);
        }
    }

    if (!Update.begin(tamanoConocido ? (size_t)contentLength : UPDATE_SIZE_UNKNOWN)) {
        // El mensaje genérico de antes ("sin espacio") escondía la causa real:
        // puede ser que no haya ranura OTA o que el binario sea mayor que la
        // ranura. Se imprime lo que dice Update y se sale sin llamar a end():
        // no hay ninguna imagen iniciada que finalizar.
        Log.print("Update.begin falló: ");
        Log.println(Update.errorString());
        Log.print("Tamaño solicitado: ");
        if (tamanoConocido) {
            Log.printf("%d bytes\n", contentLength);
        } else {
            Log.println("desconocido (se usa el tamaño de la partición)");
        }
        marcarVersionFallida(version);
        http.end();
        terminarTareaOTA(otaData);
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
                Log.print("Error al escribir en la memoria flash: ");
                Log.println(Update.errorString());
                marcarVersionFallida(version);
                Update.abort();
                http.end();
                terminarTareaOTA(otaData);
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
            marcarVersionFallida(version);
            Update.abort();
            http.end();
            terminarTareaOTA(otaData);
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
        marcarVersionFallida(version);
        http.end();
        terminarTareaOTA(otaData);
    }
}
