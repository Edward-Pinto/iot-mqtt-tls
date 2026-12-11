# Carga el .env y define las variables del firmware en tiempo de compilacion.
#
# Antes las obligatorias se leian con ${sysenv.VARIABLE} desde platformio.ini.
# Eso solo funcionaba si quien compilaba habia hecho "source .env": el boton
# de PlatformIO en VS Code no lo hace, de modo que el firmware se compilaba en
# silencio con los valores por defecto de secrets.cpp. Aqui se leen el .env y
# el entorno del proceso en un solo lugar, sin depender de como se invoque pio.
#
# Precedencia: variable de entorno no vacia > .env > valor por defecto de
# secrets.cpp. Asi GitHub Actions puede seguir inyectando sus secrets, y en
# local basta con tener el .env.
import os
from pathlib import Path

Import("env")

PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))
ENV_FILE = PROJECT_DIR / ".env"

OBLIGATORIAS = (
    "COUNTRY",
    "STATE",
    "CITY",
    "MQTT_SERVER",
    "MQTT_PORT",
    "MQTT_USER",
    "MQTT_PASSWORD",
    "WIFI_SSID",
    "WIFI_PASSWORD",
)

OPCIONALES = {
    "I2C_SDA": "numero",    # pin SDA del bus I2C
    "I2C_SCL": "numero",    # pin SCL del bus I2C
    "MQ135_PIN": "numero",  # salida analogica del MQ-135
    "LED_PIN": "numero",    # LED de iluminacion del TCS34725
    "OTA_MODEL": "texto",   # modelo de placa en el canal flota/<modelo>/ota
    "FIRMWARE_VERSION": "texto",  # version inyectada por CI (tag vX.Y.Z / dev-*)
}


def cargar_dotenv(ruta):
    """Vuelca el .env en os.environ sin pisar lo que ya venga definido."""
    if not ruta.is_file():
        return False
    for linea in ruta.read_text(encoding="utf-8").splitlines():
        linea = linea.strip()
        if not linea or linea.startswith("#"):
            continue
        if linea.startswith("export "):
            linea = linea[len("export "):].lstrip()
        if "=" not in linea:
            continue
        clave, valor = linea.split("=", 1)
        clave = clave.strip()
        valor = valor.strip()
        # Las comillas son del .env, no parte del valor.
        if len(valor) >= 2 and valor[0] == valor[-1] and valor[0] in "\"'":
            valor = valor[1:-1]
        # Una variable real no vacia manda sobre el archivo (CI, overrides).
        if not os.environ.get(clave, "").strip():
            os.environ[clave] = valor
    return True


if cargar_dotenv(ENV_FILE):
    print(f"[add_env_defines] .env cargado desde {ENV_FILE}")
else:
    print("[add_env_defines] sin .env; se usa el entorno del proceso")

faltan = []
for nombre in OBLIGATORIAS:
    valor = os.environ.get(nombre, "").strip()
    if not valor:
        faltan.append(nombre)
        continue
    if nombre == "MQTT_PORT":
        try:
            int(valor)
        except ValueError:
            print(f"[add_env_defines] MQTT_PORT='{valor}' no es un numero; se ignora")
            faltan.append(nombre)
            continue
        env.Append(CPPDEFINES=[(nombre, valor)])
    else:
        env.Append(CPPDEFINES=[(nombre, env.StringifyMacro(valor))])
    print(f"[add_env_defines] {nombre} definido")

if faltan:
    print(
        "[add_env_defines] faltan variables: "
        + ", ".join(faltan)
        + "; secrets.cpp usara sus valores por defecto"
    )

for nombre, tipo in OPCIONALES.items():
    valor = os.environ.get(nombre, "").strip()
    if not valor:
        continue
    if tipo == "numero":
        try:
            int(valor)
        except ValueError:
            print(f"[add_env_defines] {nombre}='{valor}' no es un numero; se ignora")
            continue
        env.Append(CPPDEFINES=[(nombre, valor)])
    else:
        env.Append(CPPDEFINES=[(nombre, env.StringifyMacro(valor))])
    print(f"[add_env_defines] {nombre}={valor}")

# ROOT_CA no puede viajar como "-D": un certificado tiene saltos de linea y el
# escapado de los defines no los soporta. Antes se descartaba, y ese descarte
# era silencioso: quien configuraba el secret veia la compilacion en verde y se
# quedaba con el certificado de Let's Encrypt que trae secrets.cpp. Si su broker
# usaba otra autoridad, el fallo aparecia mucho despues, en la placa, como un
# error de TLS sin relacion aparente.
#
# Ahora se escribe en una cabecera generada, como literal de cadena en crudo,
# que es la forma de meter saltos de linea en C++ sin escaparlos. Tiene que ser
# una variable y no otro "#define": el preprocesador termina cada directiva en
# el primer salto de linea, de modo que un literal en crudo dentro de un
# "#define" queda sin cerrar. La marca ROOT_CA_DESDE_ENTORNO le dice a
# secrets.cpp que incluya la cabecera.
ca = os.environ.get("ROOT_CA", "").strip().strip('"')
if not ca:
    print("[add_env_defines] ROOT_CA sin definir; se usa el de secrets.cpp")
elif "BEGIN CERTIFICATE" not in ca:
    print("[add_env_defines] ROOT_CA no parece un certificado PEM; se ignora")
else:
    # El .env y los secrets guardan el PEM en una sola linea con "\n" literales.
    # Un PEM con saltos de verdad tambien vale: esto no lo estropea.
    pem = ca.replace("\\n", "\n").strip()
    destino = os.path.join(env.subst("$PROJECT_INCLUDE_DIR"), "root_ca_env.h")
    with open(destino, "w", encoding="utf-8") as f:
        f.write("// Generado por scripts/add_env_defines.py en cada compilacion.\n")
        f.write("// No editarlo y no versionarlo.\n")
        f.write("#pragma once\n")
        f.write('static const char ROOT_CA_ENV[] = R"PEM(' + pem + '\n)PEM";\n')
    env.Append(CPPDEFINES=["ROOT_CA_DESDE_ENTORNO"])
    certificados = pem.count("BEGIN CERTIFICATE")
    print(f"[add_env_defines] ROOT_CA tomado del entorno "
          f"({certificados} certificado{'s' if certificados != 1 else ''})")
