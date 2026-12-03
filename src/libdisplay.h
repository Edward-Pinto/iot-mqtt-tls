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

#ifndef LIBDISPLAY_H
#define LIBDISPLAY_H

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include <time.h>

#define SCREEN_WIDTH 128    ///< Ancho de la pantalla (en pixeles)
#define SCREEN_HEIGHT 64    ///< Alto de la pantalla (en pixeles)

extern Adafruit_SSD1306 display; ///< Pantalla OLED vinculada al dispositivo

bool startDisplay();                    ///< Vincula la pantalla al dispositivo y asigna el color de texto blanco como predeterminado. 
void displayNoSignal();                 ///< Imprime en la pantalla un mensaje de "No hay señal".
void displayHeader(time_t now);         ///< Agrega a la pantalla el header con mensaje "IOT Sensors" y en seguida la hora actual
void displayMeasures(float r, float g, float b, float mqRatio);  ///< Agrega el color calibrado y el ratio del MQ-135 a la pantalla
void displayMessage(String message);    ///< Agrega el mensaje indicado a la pantalla. Si el mensaje es OK, se busca mostrarlo centrado.
void displayConnecting(String ssid);    ///< Muestra en la pantalla el mensaje de "Connecting to:" y luego el nombre de la red a la que se conecta.
void displayLoop(String message, time_t now, float r, float g, float b, float mqRatio); ///< Muestra en la pantalla el mensaje y las medidas de los sensores.
void displayOTA(const String& version, int porcentaje); ///< Muestra el avance de una actualizacion remota: version que se instala, porcentaje y barra.
void displayOTAFinalizada();            ///< Devuelve la pantalla al bucle principal cuando la actualizacion termina, se instale o falle.

#endif /* LIBDISPLAY_H */