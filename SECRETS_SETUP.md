## Configuración de Secrets y .env (build local y OTA)

Este proyecto usa un archivo `.env` local (ignorado por git) y GitHub Secrets
para las credenciales. El código no contiene secretos reales.

Hay **dos identidades MQTT distintas** y no se deben mezclar:

| Uso | Usuario | Variables en `.env` | Secrets en GitHub | Permisos ACL |
|---|---|---|---|---|
| Firmware del ESP32 | `sensor_01` | `MQTT_USER`, `MQTT_PASSWORD` | `MQTT_USER`, `MQTT_PASSWORD` | publica en `univ/edificio1/+/+/${username}/out` y se suscribe a `.../in` |
| Avisos OTA | `backend_univ` | `OTA_MQTT_USER`, `OTA_MQTT_PASSWORD` | `OTA_MQTT_USER`, `OTA_MQTT_PASSWORD` | se suscribe a `univ/edificio1/#` y publica en `univ/edificio1/+/+/+/in` |

El firmware **nunca** debe compilarse con `backend_univ`: el tópico del
dispositivo se arma con `MQTT_USER`, y el canal OTA del ESP32 está fijado a
`univ/edificio1/piso1/lab1/sensor_01/in`. Las credenciales de backend son solo
para GitHub Actions y para probar el aviso OTA desde el portátil.

El usuario `admin` del dashboard de EMQX **no** es una credencial de firmware ni
de CI; no debe terminar en `.env` ni en GitHub Secrets.

### Variables soportadas en `.env`

- `COUNTRY`, `STATE`, `CITY`: etiquetas para formar el tópico MQTT.
- `MQTT_SERVER`, `MQTT_PORT`: broker y puerto (8883 para TLS).
- `MQTT_USER`, `MQTT_PASSWORD`: identidad del dispositivo.
- `OTA_MQTT_USER`, `OTA_MQTT_PASSWORD`: identidad del backend que publica OTA.
- `WIFI_SSID`, `WIFI_PASSWORD`: valores iniciales; en producción se usa el
  aprovisionamiento por AP y NVS.
- `ROOT_CA`: certificado raíz PEM en una sola línea con `\n` entre líneas.
  Admite varios certificados concatenados.
- `I2C_SDA`, `I2C_SCL`, `MQ135_PIN`, `LED_PIN`, `OTA_MODEL`: opcionales.

Ejemplo de `.env` para este broker:

```ini
COUNTRY=univ
STATE=edificio1
CITY=piso1

MQTT_SERVER=bananin.ddns.net
MQTT_PORT=8883

# Dispositivo
MQTT_USER=sensor_01
MQTT_PASSWORD=<clave_del_dispositivo>

# Backend de OTA (solo CI / pruebas locales)
OTA_MQTT_USER=backend_univ
OTA_MQTT_PASSWORD=<clave_del_backend>

WIFI_SSID=<ssid>
WIFI_PASSWORD=<clave_wifi>

# Opcional: si falta, se usa el ISRG Root X1 de src/secrets.cpp
ROOT_CA="-----BEGIN CERTIFICATE-----\n...\n-----END CERTIFICATE-----"
```

Notas:

- El `.env` real está en `.gitignore`. No lo commitees.
- `ROOT_CA` debe quedar en una sola línea con `\n` donde corresponda salto de
  línea. Si no se define, se toma el certificado de Let's Encrypt que trae
  `src/secrets.cpp`. Para comprobar cuál quedó dentro, la compilación imprime
  `[add_env_defines] ROOT_CA tomado del entorno` o `ROOT_CA sin definir`.
- `WIFI_SSID`/`WIFI_PASSWORD` son opcionales: el dispositivo guarda credenciales
  en NVS mediante el portal AP.

### Cómo compilar y subir localmente

```bash
python scripts/build_with_env.py          # compilar
python scripts/build_with_env.py upload   # compilar y subir
```

`platformio.ini` ejecuta `scripts/add_env_defines.py` como `extra_scripts`, que
lee `.env` y exporta las claves como macros de compilación.

Para probar el aviso OTA desde el portátil, basta con exportar el `.env`: el
script prefiere `OTA_MQTT_USER`/`OTA_MQTT_PASSWORD` y, si no existen, usa
`MQTT_USER`/`MQTT_PASSWORD`.

```bash
set -a && source .env && set +a
python3 scripts/avisar_ota.py
```

### GitHub Secrets

Ve a GitHub → repo → Settings → Secrets and variables → Actions → New
repository secret. Estos son los nombres exactos que leen los workflows:

#### Job `build-and-publish` (compilación del firmware)

| Secret | Valor para este broker |
|---|---|
| `COUNTRY` | `univ` |
| `STATE` | `edificio1` |
| `CITY` | `piso1` |
| `MQTT_SERVER` | `bananin.ddns.net` |
| `MQTT_PORT` | `8883` |
| `MQTT_USER` | `sensor_01` |
| `MQTT_PASSWORD` | clave del dispositivo |
| `WIFI_SSID`, `WIFI_PASSWORD` | red de producción |
| `ROOT_CA` | opcional; solo si el broker usa otra autoridad |

#### Paso `Publish MQTT OTA message` (y `refrescar-aviso-ota`)

| Secret | Valor para este broker |
|---|---|
| `OTA_MQTT_USER` | `backend_univ` |
| `OTA_MQTT_PASSWORD` | clave del backend |
| `MQTT_SERVER`, `MQTT_PORT` | los mismos del build |

Sin `OTA_MQTT_USER`/`OTA_MQTT_PASSWORD` el script conecta sin credenciales y
EMQX rechaza la conexión con `bad_username_or_password`. El tópico de destino
(no es un secret) está fijado en ambos workflows y debe coincidir con
`OTA_TOPIC` de `src/libota.h`:

```text
univ/edificio1/piso1/lab1/sensor_01/in
```

#### Credenciales AWS (subida y firma del firmware)

| Secret | Uso |
|---|---|
| `AWS_ACCESS_KEY_ID`, `AWS_SECRET_ACCESS_KEY`, `AWS_REGION` | subir a S3 y firmar la URL |
| `S3_BUCKET_NAME` | bucket del firmware; si está vacío, los pasos de publicación se omiten |

#### Configurarlos con `gh`

```bash
# Autenticarse una vez
gh auth login

gh secret set COUNTRY      --body univ
gh secret set STATE        --body edificio1
gh secret set CITY         --body piso1
gh secret set MQTT_SERVER  --body bananin.ddns.net
gh secret set MQTT_PORT    --body 8883
gh secret set MQTT_USER    --body sensor_01
gh secret set OTA_MQTT_USER --body backend_univ

# Sin --body, gh pide el valor por stdin y no queda en el historial
gh secret set MQTT_PASSWORD
gh secret set OTA_MQTT_PASSWORD
gh secret set WIFI_SSID
gh secret set WIFI_PASSWORD

gh secret list   # comprobar que existen todos
```

### ACL del broker

Reglas vigentes en `~/mqtt-project/acl.conf` del servidor:

```erlang
{allow, all, publish,   ["univ/edificio1/+/+/${username}/out"]}.
{allow, all, subscribe, ["univ/edificio1/+/+/${username}/in"]}.
{allow, {username, "backend_univ"}, subscribe, ["univ/edificio1/#"]}.
{allow, {username, "backend_univ"}, publish,   ["univ/edificio1/+/+/+/in"]}.
{deny, all, subscribe, ["$SYS/#", {eq, "#"}]}.
{deny, all}.
```

Consecuencias:

- El `<usuario>` del 5.º nivel del tópico debe coincidir con el usuario MQTT.
  Por eso `MQTT_USER=sensor_01` publica en
  `univ/edificio1/<piso>/<mac>/sensor_01/out`.
- No hay reglas para `colombia/tulua/esp32/#`: un cliente autenticado ahí será
  rechazado por ACL; uno con credenciales malas falla antes, en autenticación.
- `backend_univ` es el único que puede escribir en `univ/edificio1/+/+/+/in`,
  que es justo donde escucha el ESP32.

### Diagnóstico rápido de fallos

| Síntoma en el log de EMQX | Significado | Qué revisar |
|---|---|---|
| `bad_username_or_password`, `authentication_failure` | Falló la autenticación | usuario/clave mal, secret ausente, host/puerto incorrecto |
| `not_authorized`, `authorization_permission_denied` | Autenticó, pero el topic no está permitido | reglas ACL y que el usuario del tópico coincida |
| Conexión TLS rechazada | Certificado o puerto incorrecto | usar 8883 con TLS y el CA correcto |

El aviso del 2026-12-03 (`clientid: flujo-de-trabajo-ota`,
`reason: bad_username_or_password`) corresponde al paso de OTA de GitHub
Actions: el broker rechazó las credenciales **antes** de evaluar ACL. La causa
más probable es que `OTA_MQTT_USER`/`OTA_MQTT_PASSWORD` no existan o no
coincidan con `backend_univ`. Se corrige en GitHub Secrets y se vuelve a
ejecutar el workflow.

### Buenas prácticas de seguridad

- No commitees `.env` (ya está en `.gitignore`).
- Mantén separadas las identidades de dispositivo y de backend.
- No uses la cuenta `admin` del dashboard en firmware ni en CI.
- Rota las claves que se hayan compartido por chat, logs o capturas; un
  `bad_username_or_password` en logs ajenos ya confirma que el usuario existe.
- Usa credenciales por entorno (dev/stg/prod) con repos, ramas o GitHub
  Environments separados.
- Habilita Flash Encryption y Secure Boot en producción.

### Referencias

- `src/secrets.cpp`: valores por defecto; los reales vienen de `.env` o de provisioning.
- `scripts/add_env_defines.py`: inyecta `CPPDEFINES` desde `.env`/entorno.
- `scripts/avisar_ota.py`: publica el aviso OTA con `MQTT_USER`/`MQTT_PASSWORD`
  (en CI se alimentan desde `OTA_MQTT_USER`/`OTA_MQTT_PASSWORD`).
- `.github/workflows/ci.yml` y `.github/workflows/refrescar-aviso-ota.yml`.
