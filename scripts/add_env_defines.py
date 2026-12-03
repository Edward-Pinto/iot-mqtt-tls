# Define en tiempo de compilacion las variables opcionales del .env.
#
# Las obligatorias (COUNTRY, MQTT_SERVER, ...) las lee platformio.ini con
# ${sysenv.VARIABLE}. Las opcionales no pueden ir ahi: si la variable falta,
# ${sysenv.VARIABLE} se expande a vacio y "-D I2C_SDA=" no compila. Aqui se
# definen solo si existen, y si no, valen los #ifndef de las cabeceras.
import os

Import("env")

OPCIONALES = {
    "I2C_SDA": "numero",    # pin SDA del bus I2C
    "I2C_SCL": "numero",    # pin SCL del bus I2C
    "MQ135_PIN": "numero",  # salida analogica del MQ-135
    "LED_PIN": "numero",    # LED de iluminacion del TCS34725
    "OTA_MODEL": "texto",   # modelo de placa en el canal flota/<modelo>/ota
}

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
