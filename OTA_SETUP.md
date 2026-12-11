## Cómo disparar una actualización OTA desde GitHub

Estas instrucciones envían una OTA al dispositivo suscrito a su canal `in` real
(`MQTT_TOPIC_SUB`, con forma `univ/<edificio>/<piso>/<MAC>/<usuario>/in`) cuando
publicas un tag de versión. En `src/libota.h` `OTA_TOPIC` apunta a
`MQTT_TOPIC_SUB`; el `DEVICE_TOPIC` de los workflows debe coincidir con ese
tópico (para esta placa: `univ/edificio1/piso1/ESP32-14C19F3A5994/sensor_01/in`).

### Requisitos previos

- Secrets configurados en el repositorio (Settings → Secrets and variables →
  Actions):
  - `AWS_ACCESS_KEY_ID`, `AWS_SECRET_ACCESS_KEY`, `AWS_REGION`, `S3_BUCKET_NAME`
  - `MQTT_SERVER`, `MQTT_PORT`: broker y puerto (8883 = TLS).
  - `MQTT_USER`, `MQTT_PASSWORD`: identidad del **dispositivo** (el firmware se
    compila con ella).
  - `OTA_MQTT_USER`, `OTA_MQTT_PASSWORD`: identidad del **backend** que publica
    el aviso (`backend_univ`). El dispositivo no puede publicar en su propio
    canal `in`; por eso se usa otra cuenta.
- Los dispositivos ya conectados a Wi‑Fi/MQTT y suscritos a su canal `in`.

### Qué dispara la OTA

- El trabajo `build-and-publish` de `.github/workflows/ci.yml` se ejecuta cuando:
  - Haces push a `main`: compila y sube una compilación de paso con nombre
    `firmware_dev-2026-04-16_10-30.bin`.
  - Publicas un tag con formato `vX.Y.Z`: compila, sube `firmware_vX.Y.Z.bin` y
    envía el mensaje OTA por MQTT.
- El flujo `refrescar-aviso-ota.yml` vuelve a firmar la URL cada cinco días y
  republica el mismo aviso, porque la URL firmada caduca a los siete.

### Pasos cuando tengas código nuevo

1) Asegúrate de haber hecho commit y push de tus cambios a `main`:

```bash
git add .
git commit -m "feat: cambio en sensor X"
git push origin main
```

2) Crea un tag de versión (formato `vX.Y.Z`, por ejemplo `v1.2.0`):

```bash
git tag v1.2.0
git push origin v1.2.0
```

### ¿Qué ocurre en GitHub Actions?

- Compila el firmware con PlatformIO usando `MQTT_USER`/`MQTT_PASSWORD`.
- Sube el binario a S3 con nombre `firmware_v1.2.0.bin`.
- Firma una URL de descarga válida siete días.
- Publica un mensaje MQTT **retenido** en `univ/edificio1/piso1/lab1/sensor_01/in`
  con las credenciales de `OTA_MQTT_USER`/`OTA_MQTT_PASSWORD` y el payload:

```json
{"version":"v1.2.0","url":"https://<bucket>.s3.<region>.amazonaws.com/firmware_v1.2.0.bin"}
```

- Los dispositivos reciben el mensaje y se actualizan.

### Verificar que todo salió bien

- En GitHub → Actions → “IoT Firmware CI + OTA”: revisa el job del tag.
- El paso `Publish MQTT OTA message` debe imprimir
  `Aviso publicado en ...`.
- En el dispositivo: verás logs de descarga y reinicio; la nueva versión se
  muestra en el serial/pantalla si está implementado.

### Consejos y diagnóstico

- Usa una nueva versión cada vez (`v1.2.1`, `v1.2.2`, …). No reutilices tags.
- Si falla, revisa:
  - `bad_username_or_password`: `OTA_MQTT_USER`/`OTA_MQTT_PASSWORD` ausentes o
    incorrectos. El cliente del aviso se identifica como
    `flujo-de-trabajo-ota`.
  - `not_authorized`: autenticó pero el topic no está permitido por ACL.
  - `MQTT_SERVER`/`MQTT_PORT` accesibles desde GitHub Actions y TLS en 8883.
  - El dispositivo conectado al broker y suscrito a su canal `in` real
    (`univ/<edificio>/<piso>/<MAC>/<usuario>/in`).
  - Que el binario sea accesible en S3 (bucket/region correctos).
  - Que `DEVICE_TOPIC` en los workflows coincida con `OTA_TOPIC` (`MQTT_TOPIC_SUB`) de `src/libota.h`.
