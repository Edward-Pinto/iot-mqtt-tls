# Inicio Rápido - Compilar y Subir Firmware

## Configuración Inicial

1. Crea un archivo `.env` en la raíz del proyecto con tus variables:
```env
COUNTRY=univ
STATE=edificio1
CITY=piso1
MQTT_SERVER=bananin.ddns.net
MQTT_PORT=8883

# Dispositivo (se compila en el firmware)
MQTT_USER=sensor_01
MQTT_PASSWORD=tu_contraseña

# Backend que publica los avisos OTA (solo CI)
OTA_MQTT_USER=backend_univ
OTA_MQTT_PASSWORD=tu_contraseña_backend

WIFI_SSID=tu_red
WIFI_PASSWORD=tu_password
```

El usuario del dispositivo debe coincidir con el 5.º nivel del tópico
`univ/edificio1/<piso>/<mac>/<usuario>/out`. No uses la cuenta del backend en
`MQTT_USER`: son identidades distintas.

## Compilar y Subir

```bash
pio run -t upload
```

También funciona el botón Upload de VS Code: `scripts/add_env_defines.py` lee el
`.env` automáticamente durante la compilación. No hace falta `source .env`.

## Solo Compilar (sin subir)

```bash
pio run
```

## Notas

- El `.env` se carga solo; una variable exportada en el entorno tiene prioridad
  sobre el archivo (así funcionan los secrets de GitHub Actions).
- En el primer arranque se usan `WIFI_SSID`/`WIFI_PASSWORD` del `.env` y, si
  conectan, quedan guardadas en NVS. El AP `ESP32-Setup-XXXXXX` aparece solo si
  no hay credenciales o no conectan.
- `ROOT_CA` es opcional: sin él se compila con el certificado de Let's Encrypt que trae `secrets.cpp`. Si se define, `scripts/add_env_defines.py` lo escribe en `include/root_ca_env.h` y el firmware usa ese. Admite varios certificados concatenados en un solo valor.
- Las variables se pasan como defines de compilación, no quedan en el código fuente
