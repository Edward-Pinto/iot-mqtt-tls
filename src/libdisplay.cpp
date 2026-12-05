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

#include <libdisplay.h>
#include <liblog.h>

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1); // Pantalla OLED vinculada al dispositivo

// Queda en falso mientras no se haya reservado el buffer de la pantalla.
// Sin esta bandera, dibujar sin pantalla escribe en un puntero nulo: la placa
// entra en panico (StoreProhibited) y reinicia en bucle, sin forma de
// recuperarla por aire porque se cae antes de conectarse.
static bool pantallaLista = false;

// Cierto mientras una actualizacion remota esta descargando. Durante ese rato
// la pantalla deja de pertenecer al bucle principal: las dos tareas comparten
// el mismo bus I2C y el mismo buffer, y dibujando a la vez el resultado es una
// pantalla a medias. Ver displayOTA().
static bool otaEnCurso = false;

/**
 * Vincula la pantalla al dispositivo y asigna el color de texto blanco como predeterminado.
 * Si no es exitosa la vinculación, se muestra un mensaje en consola.
 */
bool startDisplay() {
  // Sondeo previo: begin() solo devuelve false si falla la reserva de memoria,
  // de modo que "tiene exito" aunque no haya ninguna pantalla conectada. Quien
  // si contesta la verdad es el propio bus.
  Wire.beginTransmission(0x3C);
  if (Wire.endTransmission() != 0) {
    Log.println(F("No hay pantalla en 0x3C; se sigue sin ella"));
    pantallaLista = false;
    return false;
  }

  // Los dos false finales: sin reinicio por pin y, sobre todo, sin reabrir el
  // bus I2C, que ya quedo abierto en los pines correctos por startI2C().
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C, false, false)) {
    Log.println(F("SSD1306: no se pudo reservar el buffer"));
    pantallaLista = false;
    return false;
  }
  display.setTextColor(SSD1306_WHITE);
  pantallaLista = true;
  return true;
}

/**
 * Imprime en la pantalla un mensaje de "No hay señal".
 */
void displayNoSignal() {
  if (!pantallaLista) return;   // sin pantalla no se dibuja

  display.clearDisplay(); // Limpia la pantalla
  display.setTextSize(2); // Tamaño de texto 2
  display.setCursor(10, 10); // Posición del cursor
  display.println("No hay señal"); 
  display.display();
}

/**
 * Agrega a la pantalla el header con mensaje "IOT Sensors" y en seguida la hora actual
 */
void displayHeader(time_t now) {
  if (!pantallaLista) return;   // sin pantalla no se dibuja
  // Se recibe el tiempo actual como parámetro
  display.setTextSize(1);         // Tamaño de texto 1
  // El tipo tiene que ser time_t y no long: en los nucleos nuevos time_t es de
  // 64 bits, y localtime() espera un puntero a ese tipo. Con long la compilacion
  // falla con "cannot convert 'long int*' to 'const time_t*'".
  //
  // La suma no es un error: 'now' es la hora que se leyo una sola vez al
  // arrancar, y millis()/1000 son los segundos encendidos desde entonces.
  time_t milli = now + millis() / 1000;
  struct tm* tinfo;               // Estructura para almacenar la información de la hora
  tinfo = localtime(&milli);      // Se obtiene la hora actual
  String hour = String(asctime(tinfo)).substring(11, 19); // Se obtiene la hora en formato hh:mm:ss
  String title = "IOT Sensors  " + hour;  // Se crea el título con la hora
  display.println(title);         // Se imprime el título en la pantalla
}

/**
 * Agrega el color calibrado del TCS34725 y el ratio del MQ-135 a la pantalla.
 */
void displayMeasures(float r, float g, float b, float mqRatio) {
  if (!pantallaLista) return;   // sin pantalla no se dibuja

  display.println("");
  display.print("R:");
  display.print(r, 2);
  display.print(" G:");
  display.print(g, 2);
  display.println("");
  display.print("B:");
  display.print(b, 2);
  display.print(" MQ:");
  display.print(mqRatio, 2);
  display.println("");
}

/**
 * Agrega el mensaje indicado a la pantalla.
 * Si el mensaje es OK, se busca mostrarlo centrado.
 */
void displayMessage(String message) {
  if (!pantallaLista) return;   // sin pantalla no se dibuja

  display.setTextSize(1);     // Tamaño de texto 1
  display.println("\nMsg:");  // Se imprime el mensaje
  display.setTextSize(2);     // Tamaño de texto 2
  if (message.equals("OK")) { // Si el mensaje es OK
    display.println("    " + message);  // Se imprime centrado
  } else {
    display.println("");      // Se imprime un salto de línea
    display.setTextSize(1);   // Tamaño de texto 1
    display.println(message); // Se imprime el mensaje en la pantalla
  }
}

/**
 * Muestra en la pantalla el mensaje de "Connecting to:" 
 * y luego el nombre de la red a la que se conecta.
 */
void displayConnecting(String ssid) {
  if (!pantallaLista) return;   // sin pantalla no se dibuja

  display.clearDisplay();      // Limpia la pantalla
  display.setTextSize(1);      // Tamaño de texto 1
  display.println("Conectando a:\n"); 
  display.println(ssid);      // Se imprime el nombre de la red
  display.display();          // Se muestra el contenido en la pantalla
}

/**
 * Muestra en la pantalla el mensaje recibido y las medidas de los sensores.
 */
void displayLoop(String message, time_t now, float r, float g, float b, float mqRatio) {
  if (!pantallaLista) return;   // sin pantalla no se dibuja
  if (otaEnCurso) return;       // mientras se instala, la pantalla es de la actualizacion

  display.clearDisplay();
  display.setCursor(0,0); 
  displayHeader(now);
  displayMeasures(r, g, b, mqRatio);
  displayMessage(message);
  display.display();
}
/**
 * Muestra el avance de una actualizacion remota: la version que se esta
 * instalando, el porcentaje descargado y una barra.
 *
 * La primera llamada le quita la pantalla al bucle principal y no la devuelve
 * hasta displayOTAFinalizada(). Sin ese turno exclusivo las medidas y el avance
 * se pisarian, porque los dibuja una tarea distinta cada uno.
 */
void displayOTA(const String& version, int porcentaje) {
  if (!pantallaLista) return;   // sin pantalla no se dibuja

  otaEnCurso = true;

  if (porcentaje < 0) porcentaje = 0;
  if (porcentaje > 100) porcentaje = 100;

  display.clearDisplay();
  display.setCursor(0, 0);
  display.setTextSize(1);
  display.println(F("Actualizando a"));
  display.println(version);
  display.setTextSize(2);
  display.print(porcentaje);
  display.println(F("%"));

  // La barra: el marco completo y el relleno proporcional a lo descargado.
  const int16_t y = SCREEN_HEIGHT - 12;
  display.drawRect(0, y, SCREEN_WIDTH, 12, SSD1306_WHITE);
  display.fillRect(2, y + 2, (int16_t)((SCREEN_WIDTH - 4) * porcentaje / 100), 8,
                   SSD1306_WHITE);

  display.display();
}

/**
 * Devuelve la pantalla al bucle principal cuando la actualizacion termina, sea
 * porque se instalo o porque fallo.
 */
void displayOTAFinalizada() {
  otaEnCurso = false;
}
