#include "radio.h"
#include <Arduino.h>
#include <SPI.h>
#include <esp_task_wdt.h>

// LilyGO T3 V1.6 / V1.6.1
static constexpr int P_SCK = 5, P_MISO = 19, P_MOSI = 27, P_CS = 18, P_RST = 23, P_DIO0 = 26, P_DIO1 = 33;
static constexpr uint8_t REG_RSSI = 0x11, REG_IRQ1 = 0x3E, REG_IRQ2 = 0x3F;

RadioSX1278::RadioSX1278() : _m(new Module(P_CS, P_DIO0, P_RST, P_DIO1, SPI)), _r(_m) {}

bool RadioSX1278::begin(int8_t dbm) {
  SPI.begin(P_SCK, P_MISO, P_MOSI, P_CS);
  int st = _r.beginFSK(_rx / 1e6f, 9.9926f, 11.1f, 31.3f, dbm, 64, false);
  stats.code = st;
  stats.ok = st == RADIOLIB_ERR_NONE;
  if (stats.ok) setProto(_p);
  return stats.ok;
}

void RadioSX1278::setPower(int8_t dbm) {
  if (!stats.ok) return;
  _r.standby(); _r.setOutputPower(dbm); _listening = false;
}

void RadioSX1278::setProto(Proto p) {
  _p = p;
  if (!stats.ok) return;
  _r.standby();
  int st = 0;
  if (p == PROTO_V2) {
    // CC1101: 9,99 kb/s, dewiacja 11,1 kHz, filtr 58 kHz (tu podawany jednostronnie)
    st |= _r.setBitRate(9.9926f);
    st |= _r.setFrequencyDeviation(11.1f);
    st |= _r.setRxBandwidth(31.3f);
    uint8_t sync[] = {0x7E, 0x3C, 0x7E, 0x3C};
    st |= _r.setSyncWord(sync, 4);
  } else {
    // CC1101: 2,4 kb/s, dewiacja 25,4 kHz, filtr 203 kHz
    st |= _r.setBitRate(2.399f);
    st |= _r.setFrequencyDeviation(25.4f);
    st |= _r.setRxBandwidth(50.0f);
    uint8_t sync[] = {0x09, 0x1A};
    st |= _r.setSyncWord(sync, 2);
  }
  st |= _r.setPreambleLength(64);
  st |= _r.invertPreamble(true);   // RadioLib domyślnie nadaje 0x55, a CC1101 używa 0xAA
  st |= _r.setDataShaping(RADIOLIB_SHAPING_0_5);
  st |= _r.setEncoding(RADIOLIB_ENCODING_NRZ);
  st |= _r.setCRC(false);
  // wzmocnienie dobieramy na preambule, a nie na szumie, żeby bliski piec nie przesterował odbiornika
  st |= _r.setAFCAGCTrigger(RADIOLIB_SX127X_RX_TRIGGER_PREAMBLE_DETECT);
  st |= _r.fixedPacketLengthMode(rxLen());
  st |= _r.setFrequency(_rx / 1e6f);
  stats.code = st;
  stats.ok = st == 0;
  stats.freq = _rx;
  _listening = false;
}

void RadioSX1278::setFreq(uint32_t rx, uint32_t tx) {
  if (rx == _rx && tx == _tx) return;
  _rx = rx; _tx = tx; stats.freq = rx;
  if (!stats.ok) return;
  _r.standby(); _r.setFrequency(_rx / 1e6f);
  _listening = false;
}

void RadioSX1278::listen() {
  _r.startReceive();
  _listening = true; _rxSince = millis(); _syncAt = 0;
}

void RadioSX1278::send(const uint8_t* f, size_t n, int repeats) {
  esp_task_wdt_reset();
  if (!stats.ok) { sleep(50); return; }
  _r.standby();
  if (_tx != _rx) _r.setFrequency(_tx / 1e6f);
  _r.fixedPacketLengthMode(n);
  for (int i = 0; i < repeats; i++) {
    if (i) sleep(14);  // taki sam odstęp jak w oryginalnym pilocie
    int st = _r.transmit(const_cast<uint8_t*>(f), n);
    if (st != RADIOLIB_ERR_NONE) { stats.code = st; break; }
  }
  stats.tx++;
  _r.fixedPacketLengthMode(rxLen());
  if (_tx != _rx) _r.setFrequency(_rx / 1e6f);
  listen();
}

bool RadioSX1278::receive(Frame& out, uint32_t timeoutMs) {
  esp_task_wdt_reset();
  if (!stats.ok) { sleep(timeoutMs); return false; }
  uint32_t t0 = millis();
  if (!_listening) listen();
  do {
    uint8_t f1 = _m->SPIreadRegister(REG_IRQ1), f2 = _m->SPIreadRegister(REG_IRQ2);
    if (f2 & 0x04) {  // PayloadReady
      if (!_syncAt) _rssi = -(_m->SPIreadRegister(REG_RSSI) / 2);
      out = Frame();
      out.len = rxLen();
      _r.readData(out.d, out.len);
      out.rssi = _rssi; out.freq = _rx;
      V2Info i;
      bool ok = _p == PROTO_V2 ? v2Check(out.d, out.len, i) : v1Known(out.d);
      stats.sync++;
      if (ok) stats.good++; else stats.bad++;
      if (onRaw) onRaw(out, ok);
      listen();
      if (ok) return true;
      continue;
    }
    if ((f1 & 0x01) && !_syncAt) {  // słowo synchronizacji: RSSI mierzymy w trakcie ramki
      _syncAt = millis();
      _rssi = -(_m->SPIreadRegister(REG_RSSI) / 2);
    }
    uint32_t n = millis();
    if (_syncAt ? n - _syncAt > 120 : n - _rxSince > 2000) listen();  // odświeżenie odbiornika
    sleep(2);
  } while (millis() - t0 < timeoutMs || (_syncAt && millis() - _syncAt < 120));
  return false;
}
