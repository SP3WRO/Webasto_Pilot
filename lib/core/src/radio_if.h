#pragma once
#include "protocol.h"
// Interfejs radia: na płytce SX1278, w testach symulator pieca.
struct IRadio {
  virtual ~IRadio() {}
  virtual void setProto(Proto p) = 0;
  virtual void setFreq(uint32_t rxHz, uint32_t txHz) = 0;
  virtual void send(const uint8_t* f, size_t n, int repeats) = 0;  // blokuje na czas nadawania
  virtual bool receive(Frame& out, uint32_t timeoutMs) = 0;
  virtual uint32_t now() = 0;
  virtual void sleep(uint32_t ms) = 0;
};
