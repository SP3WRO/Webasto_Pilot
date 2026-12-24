#pragma once
#include <RadioLib.h>
#include "radio_if.h"

struct RadioStats { bool ok = false; int code = 0; uint32_t tx = 0, sync = 0, good = 0, bad = 0, freq = 0; };

// SX1278 udaje CC1101: te same parametry GFSK, a CRC liczymy programowo.
class RadioSX1278 : public IRadio {
 public:
  RadioSX1278();
  bool begin(int8_t dbm);
  void setPower(int8_t dbm);
  void setProto(Proto p) override;
  void setFreq(uint32_t rx, uint32_t tx) override;
  void send(const uint8_t* f, size_t n, int repeats) override;
  bool receive(Frame& out, uint32_t timeoutMs) override;
  uint32_t now() override { return millis(); }
  void sleep(uint32_t ms) override { vTaskDelay(pdMS_TO_TICKS(ms)); }
  RadioStats stats;
  void (*onRaw)(const Frame&, bool ok) = nullptr;
 private:
  Module* _m;
  SX1278 _r;
  Proto _p = PROTO_V2;
  uint32_t _rx = 433937000, _tx = 433937000;
  uint32_t _rxSince = 0, _syncAt = 0;
  int16_t _rssi = 0;
  bool _listening = false;
  size_t rxLen() const { return _p == PROTO_V2 ? V2_RX_LEN : V1_LEN; }
  void listen();
};
