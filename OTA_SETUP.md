## Cómo disparar una actualización OTA desde GitHub

Estas instrucciones envían una OTA a los dispositivos suscritos al tópico `flota/esp32-s3/ota` cuando publicas un tag de versión.

### Requisitos previos
- Secrets configurados en el repositorio (en Settings → Secrets and variables → Actions):
  - `AWS_ACCESS_KEY_ID`, `AWS_SECRET_ACCESS_KEY`, `AWS_REGION`, `S3_BUCKET_NAME`
  - `MQTT_SERVER`, `MQTT_PORT`, `MQTT_USER` (opcional), `MQTT_PASSWORD` (opcional). Con `MQTT_PORT` igual a `8883` el aviso se publica sobre TLS
- Los dispositivos ya conectados a Wi‑Fi/MQTT y escuchando `flota/esp32-s3/ota`.

### Qué dispara la OTA
- El trabajo `build-and-publish` de `.github/workflows/ci.yml` se ejecuta cuando:
  - Haces push a `main`: compila y sube una compilación de paso con nombre `firmware_dev-2026-04-16_10-30.bin`.
  - Publicas un tag con formato `vX.Y.Z`: compila, sube `firmware_vX.Y.Z.bin` y envía el mensaje OTA por MQTT.

### Pasos cuando tengas código nuevo
1) Asegúrate de haber hecho commit y push de tus cambios a `main`:
```bash
git add .
git commit -m "feat: cambio en sensor X"
git push origin main
```
2) Crea un tag de versión (sigue el formato `vX.Y.Z`, por ejemplo `v1.2.0`):
```bash
git tag v1.2.0
git push origin v1.2.0
```

### ¿Qué ocurre en GitHub Actions?
- Compila el firmware con PlatformIO.
- Sube el binario a S3 con nombre `firmware_v1.2.0.bin`.
- Publica un mensaje MQTT al tópico `flota/esp32-s3/ota` con el payload:
```json
{"version":"v1.2.0","url":"https://<bucket>.s3.<region>.amazonaws.com/firmware_v1.2.0.bin"}
```
- Los dispositivos reciben el mensaje y se actualizan.

### Verificar que todo salió bien
- En GitHub → Actions → “OTA Update to ESP32 via MQTT TLS”: revisa el job del tag.
- Debe mostrar “✅ Mensaje OTA enviado”.
- En el dispositivo: verás logs de descarga y reinicio; la nueva versión se muestra en el serial/pantalla si está implementado.

### Consejos
- Usa una nueva versión cada vez (`v1.2.1`, `v1.2.2`, …). No reutilices tags.
- Si falla, revisa:
  - Secrets ausentes o incorrectos.
  - `MQTT_SERVER/MQTT_PORT` accesibles desde GitHub Actions.
  - El dispositivo conectado al broker y suscrito a `flota/esp32-s3/ota`.
  - Que el binario sea accesible en S3 (bucket/region correctos).
