// Parowanie: szuka pieca także po częstotliwości, bo moduły różnią się o dziesiątki kHz.
#pragma once
#include <functional>
#include <vector>
#include "radio_if.h"

struct Candidate { Proto proto = PROTO_V2; uint32_t addr = 0; uint32_t freq = 0; int rssi = 0; uint8_t kind = 0; int count = 0; };  // kind: 0 piec, 1 pilot, 2 piec w trybie parowania

struct PairResult { Proto proto = PROTO_V2; bool ok = false; uint32_t addr = 0; uint32_t freq = 0; bool verified = false; int replies = 0; };

class Pairing {
 public:
  explicit Pairing(IRadio& r) : _r(r) {}
  std::function<bool()> cancelled = [] { return false; };
  std::function<uint32_t()> picked = [] { return 0u; };           // adres wskazany ręcznie na liście
  std::function<void(const std::vector<Candidate>&)> onCandidates;
  std::function<void(int percent, int stage)> onProgress;          // 1 szukanie, 2 strojenie

  // Kolejność: częstotliwości znane z DieselPilot, DieselHeaterRF i V1, potem luki co ~10 kHz.
  static const std::vector<uint32_t>& scanList() {
    static const std::vector<uint32_t> f = {433937000, 434000000, 433920000, 433947000, 433990000, 433928000, 433957000,
                                            434010000, 433910000, 433967000, 433979000, 433900000, 434020000};
    return f;
  }

  // Słucha na zmianę obu protokołów. Dla V1 wystarczy, że odezwie się oryginalny pilot:
  // przejmujemy jego adres i dla pieca jesteśmy tym samym pilotem.
  PairResult runAuto(uint32_t timeoutMs) {
    PairResult res;
    std::vector<Candidate> c;
    uint32_t t0 = _r.now();
    size_t k = 0;
    std::vector<Candidate> seen;   // V1 nie ma sumy kontrolnej, więc pokazujemy dopiero adres słyszany 3 razy
    while (_r.now() - t0 < timeoutMs && !cancelled()) {
      _r.setProto(PROTO_V1); _r.setFreq(V1_FREQ, V1_FREQ);
      uint32_t s1 = _r.now(), hold = 1500;
      while (_r.now() - s1 < hold && !cancelled()) {
        if (onProgress) onProgress((uint64_t)(_r.now() - t0) * 100 / timeoutMs, 1);
        Frame fr;
        if (_r.receive(fr, 100) && fr.len == V1_LEN && v1Known(fr.d) && v1Id(fr.d)) {
          uint32_t id = v1Id(fr.d);
          Candidate* p = nullptr;
          for (auto& x : seen) if (x.addr == id) p = &x;
          if (!p) { if (seen.size() >= 12) seen.erase(seen.begin()); seen.push_back(Candidate()); p = &seen.back(); p->addr = id; p->proto = PROTO_V1; p->freq = V1_FREQ; p->rssi = -200; p->kind = 1; }
          p->count++;
          if (fr.rssi > p->rssi) p->rssi = fr.rssi;
          if (v1FromHeater(fr.d)) p->kind = 0;
          if (p->count >= 3) {
            bool known = false;
            for (auto& x : c) if (x.addr == id && x.proto == PROTO_V1) { x = *p; known = true; }
            if (!known && c.size() < 6) c.push_back(*p);
            if (onCandidates) onCandidates(c);
          }
          if (hold < 6000) hold = 6000;   // coś tu słychać, zostajemy dłużej
        }
        if (const Candidate* x = chosen(c)) return take(*x);
      }
      _r.setProto(PROTO_V2);
      uint32_t f = scanList()[k++ % scanList().size()];
      // popularne częstotliwości dostają więcej czasu
      uint32_t dwell = (k - 1) % scanList().size() < 3 ? 1300 : 800;
      _r.setFreq(f, f);
      uint32_t s = _r.now();
      while (_r.now() - s < dwell && !cancelled()) {
        Frame fr;
        if (onProgress) onProgress((uint64_t)(_r.now() - t0) * 100 / timeoutMs, 1);
        if (_r.receive(fr, 100)) {
          V2Info i;
          if (!v2Check(fr.d, fr.len, i)) continue;
          Candidate* p = nullptr;
          for (auto& x : c) if (x.addr == i.addr && x.proto == PROTO_V2) p = &x;
          if (!p) { if (c.size() >= 6) continue; c.push_back(Candidate()); p = &c.back(); p->addr = i.addr; p->freq = f; p->rssi = -200; }
          p->count++;
          if (fr.rssi > p->rssi) { p->rssi = fr.rssi; p->freq = f; }
          p->kind = !i.isStatus ? (p->count > 1 ? p->kind : 1) : i.type == 0xAA ? 2 : (p->kind == 2 ? 2 : 0);
          if (onCandidates) onCandidates(c);
          if (p->kind == 2) return take(*p);
        }
        if (const Candidate* x = chosen(c)) return take(*x);
      }
    }
    return res;
  }

  // Strojenie: pytamy piec o status i sprawdzamy, przy jakim odchyleniu odbiornik go słyszy.
  // Środek okna, w którym odpowiada, to właściwa częstotliwość.
  PairResult tuneV2(uint32_t addr, uint32_t f0) {
    PairResult res; res.addr = addr; res.freq = f0; res.ok = true;
    const int N = 11, TRY = 2;
    int score[N] = {0};
    uint8_t seq = 0x80;
    for (int i = 0; i < N && !cancelled(); i++) {
      int32_t off = (i - N / 2) * 5000;
      _r.setFreq(f0 + off, f0);
      for (int t = 0; t < TRY; t++) {
        if (onProgress) onProgress((i * TRY + t) * 100 / (N * TRY), 2);
        uint8_t f[V2_TX_LEN];
        v2Build(CMD_WAKEUP, addr, seq++, f);
        _r.send(f, sizeof f, 10);
        uint32_t s = _r.now();
        while (_r.now() - s < 1200) {
          Frame fr; V2Info inf;
          if (_r.receive(fr, 100) && v2Check(fr.d, fr.len, inf) && inf.isStatus && inf.addr == addr) { score[i]++; break; }
        }
      }
      res.replies += score[i];
    }
    if (res.replies) {
      float sum = 0; for (int i = 0; i < N; i++) sum += score[i] * (i - N / 2) * 5000.0f;
      res.freq = f0 + (int32_t)(sum / res.replies);
      res.verified = true;
    }
    _r.setFreq(res.freq, res.freq);
    return res;
  }

  // V1: to my nadajemy swój identyfikator, a sterownik w trybie parowania go zapamiętuje.
  PairResult runV1(uint32_t id, uint32_t freq) {
    PairResult res; res.proto = PROTO_V1; res.addr = id; res.freq = freq;
    _r.setProto(PROTO_V1); _r.setFreq(freq, freq);
    for (int i = 0; i < 60 && !cancelled(); i++) {
      if (onProgress) onProgress(i * 80 / 60, 1);
      uint8_t f[V1_LEN]; v1Build(id, 0x21, 0, 0, 0, f);
      _r.send(f, sizeof f, 1); _r.sleep(80);
    }
    return verifyV1(id, freq);
  }

  PairResult verifyV1(uint32_t id, uint32_t freq) {
    PairResult res; res.proto = PROTO_V1; res.addr = id; res.freq = freq;
    _r.setProto(PROTO_V1); _r.setFreq(freq, freq);
    uint32_t t0 = _r.now(), lastTx = 0;
    while (_r.now() - t0 < 15000 && !cancelled()) {
      if (onProgress) onProgress(80 + (_r.now() - t0) * 20 / 15000, 2);
      if (!lastTx || _r.now() - lastTx > 700) {
        uint8_t f[V1_LEN]; v1Build(id, 0x29, 0, 0, 0, f); _r.send(f, sizeof f, 1); lastTx = _r.now();
      }
      Frame fr;
      if (_r.receive(fr, 100) && fr.len >= V1_LEN && v1Id(fr.d) == id && v1FromHeater(fr.d)) { res.verified = true; res.replies = 1; break; }
    }
    res.ok = !cancelled();
    return res;
  }

 private:
  static constexpr uint32_t V1_FREQ = 433920000;
  IRadio& _r;
  const Candidate* chosen(const std::vector<Candidate>& c) {
    uint32_t a = picked();
    for (auto& x : c) if (a && x.addr == a) return &x;
    return nullptr;
  }
  PairResult take(const Candidate& x) {
    if (x.proto == PROTO_V1) return verifyV1(x.addr, x.freq);
    _r.setProto(PROTO_V2);
    PairResult r; r.ok = true; r.addr = x.addr; r.freq = x.freq;
    return finish(r);
  }
  PairResult finish(PairResult r) {
    _r.sleep(1500);  // piec kończy nadawanie w trybie parowania
    PairResult t = tuneV2(r.addr, r.freq);
    return t;
  }
};
