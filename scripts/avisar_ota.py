#!/usr/bin/env python3
"""Publica en el canal de la flota el aviso de que hay firmware nuevo.

Lo usan dos flujos: el que publica una version recien compilada y el que
vuelve a firmar la direccion antes de que caduque. Los dos mandan el mismo
mensaje, de modo que la logica vive en un solo sitio.

El mensaje va retenido. Sin eso solo se entera la placa que este encendida y
conectada en ese instante; con eso, el broker se lo entrega tambien a la que
encienda despues.

Va con QoS 1 y con un tope de espera, y la diferencia importa. Con QoS 0 el
cliente da por enviado lo que suelta por el socket: si el broker rechaza la
publicacion porque la lista de accesos no permite ese tema, el flujo de
trabajo termina en verde y la flota nunca se entera. Con QoS 1 se espera la
confirmacion del broker, y sin confirmacion esto falla y lo dice.

Variables que espera:
  FIRMWARE_VERSION  la version que se anuncia, por ejemplo v1.2.0
  FIRMWARE_URL      la direccion firmada desde la que se descarga
  DEVICE_TOPIC      el canal "in" del dispositivo, por ejemplo
                    univ/edificio1/piso1/lab1/sensor_01/in
  MQTT_SERVER       nombre del broker
  MQTT_PORT         8883 para TLS
  OTA_MQTT_USER     usuario del backend que publica el aviso (recomendado)
  OTA_MQTT_PASSWORD clave de ese usuario
  MQTT_USER         alternativa si OTA_MQTT_USER no está definido
  MQTT_PASSWORD     alternativa si OTA_MQTT_PASSWORD no está definido
"""
import json
import os
import sys

import paho.mqtt.client as mqtt

# El firmware reserva 1024 bytes para el paquete MQTT entrante
# (client.setBufferSize(1024) en libiot.cpp). PubSubClient no avisa cuando un
# paquete no cabe: lo descarta en silencio y la actualizacion no llega nunca.
# Este tope deja margen para el tema y la cabecera.
LIMITE_DE_LA_CARGA = 900

SEGUNDOS_DE_ESPERA = 20


def cliente_mqtt(identificador):
    """Crea el cliente con la version 2 de la API si la biblioteca la trae."""
    try:
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,
                           client_id=identificador)
    except AttributeError:
        # paho-mqtt 1.x no conoce CallbackAPIVersion.
        return mqtt.Client(client_id=identificador)


def principal() -> int:
    try:
        version = os.environ["FIRMWARE_VERSION"]
        url = os.environ["FIRMWARE_URL"]
        tema = os.environ["DEVICE_TOPIC"]
        servidor = os.environ["MQTT_SERVER"]
    except KeyError as falta:
        print(f"Falta la variable {falta}", file=sys.stderr)
        return 1

    puerto = int(os.environ.get("MQTT_PORT", "1883"))
    # El aviso lo publica el backend, no el dispositivo. Se prefieren las
    # credenciales OTA_* del .env; los workflows también las pasan con ese
    # nombre. MQTT_USER/MQTT_PASSWORD quedan como respaldo para ejecuciones
    # antiguas o manuales.
    usuario = os.environ.get("OTA_MQTT_USER") or os.environ.get("MQTT_USER") or None
    clave = (os.environ.get("OTA_MQTT_PASSWORD")
             or os.environ.get("MQTT_PASSWORD") or "")

    carga = json.dumps({"version": version, "url": url})
    if len(carga) > LIMITE_DE_LA_CARGA:
        print(f"El aviso mide {len(carga)} bytes y el tope son "
              f"{LIMITE_DE_LA_CARGA}: la placa lo descartaria sin avisar.",
              file=sys.stderr)
        return 1

    cliente = cliente_mqtt("flujo-de-trabajo-ota")
    if usuario:
        cliente.username_pw_set(usuario, clave)
    if puerto == 8883:
        # El cifrado se deduce del puerto. No hay un secret que lo decida,
        # porque un secret que nadie documenta acaba valiendo lo que no es.
        cliente.tls_set()

    try:
        cliente.connect(servidor, puerto, keepalive=30)
    except Exception as error:
        print(f"No se pudo conectar a {servidor}:{puerto}: {error}",
              file=sys.stderr)
        return 1

    cliente.loop_start()
    try:
        envio = cliente.publish(tema, carga, qos=1, retain=True)
        envio.wait_for_publish(timeout=SEGUNDOS_DE_ESPERA)
        confirmado = envio.is_published()
    except (ValueError, RuntimeError) as error:
        print(f"El broker cortó durante la publicación: {error}",
              file=sys.stderr)
        confirmado = False
    finally:
        cliente.loop_stop()
        cliente.disconnect()

    if not confirmado:
        print(f"El broker no confirmó la publicación en {tema} en "
              f"{SEGUNDOS_DE_ESPERA} s.\n"
              f"La causa habitual es que la lista de accesos del broker no "
              f"permite a este usuario publicar en ese tema; EMQX cierra la "
              f"conexión en lugar de contestar.", file=sys.stderr)
        return 1

    print(f"Aviso publicado en {tema}: {version} ({len(carga)} bytes, retenido)")
    return 0


if __name__ == "__main__":
    sys.exit(principal())
