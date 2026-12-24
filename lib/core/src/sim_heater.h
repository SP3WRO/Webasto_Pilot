#pragma once
#include <math.h>
#include <stdlib.h>
#include <vector>
#include "radio_if.h"
#include "heater.h"
// ── Symulator: piec + eter w czasie wirtualnym ──
struct Sim : IRadio {
  uint32_t t = 1000; Proto proto = PROTO_V2;
  uint32_t rx = 433937000, tx = 433937000;
  // piec
  uint32_t addr = 0xCA00445B, hf = 433937000; uint8_t state = 0, err = 0; int volt = 128, sp = 20, pump = 20, pumpStep = 1; bool autoM = false, alive = true, pairing = false;
  int lastSeq = -1; uint32_t stSince = 0; double loss = 0; int L = 23; int powers = 0; bool ignorePower = false; uint32_t lag = 0, lagUntil = 0; uint8_t shown = 0;
  std::vector<std::pair<uint32_t, Frame>> air; uint32_t nextBeacon = 0; int txCount = 0;
  virtual void realDelay(uint32_t) {}
  // starszy sterownik V1 (układ ramek jak w prawdziwym piecu, adres zmyślony)
  bool v1 = false, remote = false; uint32_t nextRemote = 0; int page = 0, level = 3; int v1on = 0;
  void v1Frame(uint8_t cmd, uint8_t sub, uint8_t a, uint8_t b, int rssi) { Frame f; int raw = 8 + 30; if (sub != 0xA0) b |= raw >> 1; v1Build(addr, cmd, sub, a, b, f.d); f.d[9] = (rand() & 15) | (sub != 0xA0 ? (raw & 1) << 7 : 0); f.len = V1_LEN; f.rssi = rssi; if (!drop()) air.push_back({t + 60, f}); }
  void v1Status() {
    if (state == 0) v1Frame(0x31, 0x00, 0x07, 0x00, -42);
    else if (state < 5) v1Frame(0x31, 0x40, 0x07, 0x00, -42);
    else if (state > 5) v1Frame(0x31, 0x60, 0, 0, -42);
    else if (page % 3 == 0) { int x = autoM ? sp + 64 : level; v1Frame(0x31, 0x20, x >> 1, (x & 1) << 7, -42); }
    else if (page % 3 == 1) v1Frame(0x32, 0x20, 6, 0x80, -42);
    else v1Frame(0x31, 0xA0, 70, 0, -42);
  }
  void v1Rx(const uint8_t* f) {
    if (v1Id(f) != addr || f[0] != 0x2B) return;
    if (f[5] == 0x2B) switch (f[6]) {
      case 0xAD: if (state == 0) { state = 1; stSince = t; v1on++; } break;
      case 0xAE: if (state && state < 6) { state = 6; stSince = t; } break;
      case 0xA9: if (state != 5) break; if (autoM) sp += f[7] ? -1 : 1; else level += f[7] ? -1 : 1; break;
      case 0xAA: if (f[7]) page++; else if (state == 5) autoM = !autoM; break;
    }
    v1Status();
  }
  bool drop() { return (rand() / (double)RAND_MAX) < loss; }
  void advance(uint32_t ms) {
    realDelay(ms);
    for (uint32_t i = 0; i < ms; i += 10) {
      t += 10;
      uint32_t d = t - stSince;
      auto go = [&](uint8_t s) { state = s; stSince = t; };
      if (state >= 1 && state <= 4 && d > 20000) go(state + 1);
      else if ((state == 6 || state == 7) && d > 5000) go(state + 1);
      else if (state == 8 && d > 90000) go(0);
      if (lagUntil && t >= lagUntil) { shown = state; lagUntil = 0; }
      if (!lagUntil) shown = state;
      if (v1 && remote && t >= nextRemote) { nextRemote = t + 500; v1Frame(0x29, 0, 0, 0, -52); v1Status(); }
      if (pairing && t >= nextBeacon) { nextBeacon = t + 700; status(0xAA); }
    }
  }
  void status(uint8_t type) {
    Frame f; uint8_t* d = f.d; memset(d, 0, 32); if (type) shown = state;
    d[0] = L; d[1] = type; d[2] = addr >> 24; d[3] = addr >> 16; d[4] = addr >> 8; d[5] = addr;
    d[6] = shown; d[7] = err ? err : (shown ? 1 : 0); d[8] = volt >> 8; d[9] = volt; d[10] = (uint8_t)-5; d[12] = 90; d[13] = sp; d[14] = autoM ? 0x32 : 0xCD; d[15] = pump;
    uint16_t c = crcModbus(d, L - 2); d[L - 2] = c >> 8; d[L - 1] = c; f.len = 26; f.rssi = -70;
    if (!drop()) air.push_back({t + 40, f});
  }
  void setProto(Proto p) override { proto = p; }
  void setFreq(uint32_t r, uint32_t x) override { rx = r; tx = x; }
  void send(const uint8_t* f, size_t n, int rep) override {
    txCount++; advance(rep * 32); V2Info i;
    if (v1) { if (proto == PROTO_V1 && alive && !drop()) v1Rx(f); return; }
    if (proto != PROTO_V2) return;
    if (!alive || abs((int)(tx - hf)) > 20000 || drop()) return;
    if (!v2Check(f, n, i) || i.addr != addr) return;
    if (crcCC1101(f, 10) != ((f[10] << 8) | f[11])) return;
    if (f[6] != lastSeq) {
      lastSeq = f[6];
      switch (f[1]) {
        case CMD_POWER: if (ignorePower) break; powers++; if (lag) lagUntil = t + lag;
          if (state == 0) { state = 1; stSince = t; } else if (state <= 5) { state = 6; stSince = t; } break;
        case CMD_MODE: autoM = !autoM; break;
        case CMD_UP: if (autoM) sp++; else pump += pumpStep; break;
        case CMD_DOWN: if (autoM) sp--; else pump -= pumpStep; break;
      }
    }
    if (!lagUntil) shown = state;
    status(0);
  }
  bool receive(Frame& o, uint32_t to) override {
    for (uint32_t w = 0; w < to; w += 10) {
      advance(10);
      for (size_t k = 0; k < air.size(); k++) if (air[k].first <= t) {
        Frame f = air[k].second; air.erase(air.begin() + k);
        if ((f.len == V1_LEN) == (proto == PROTO_V1) && abs((int)(rx - hf)) <= 9000) { o = f; return true; }
        k--;
      }
    }
    return false;
  }
  uint32_t now() override { return t; }
  void sleep(uint32_t ms) override { advance(ms); }
};
