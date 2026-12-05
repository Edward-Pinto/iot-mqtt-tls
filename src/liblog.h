#ifndef LIBLOG_H
#define LIBLOG_H

#include <Arduino.h>

/**
 * Salida de logs que escribe a la vez en los dos puertos de la placa:
 * el USB-Serial/JTAG nativo (Serial) y el UART0 (Serial0), que es el que
 * llega al puente USB-UART.
 *
 * La ESP32-S3 tiene dos conectores USB y el monitor puede quedar en
 * cualquiera de los dos. Escribiendo en ambos, los println se ven sin
 * importar en cuál este conectado el cable.
 */
class DualSerial : public Print {
 public:
  void begin(unsigned long baud) {
    Serial.begin(baud);
    Serial0.begin(baud);
  }

  size_t write(uint8_t c) override {
    Serial.write(c);
    Serial0.write(c);
    return 1;
  }

  size_t write(const uint8_t* buffer, size_t size) override {
    Serial.write(buffer, size);
    Serial0.write(buffer, size);
    return size;
  }

  using Print::write;
};

extern DualSerial Log;

#endif
