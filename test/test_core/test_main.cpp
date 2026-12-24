#include <unity.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "heater.h"
#include "pairing.h"
#include "timers.h"
#include "sim_heater.h"

struct Rig { Sim s; Heater h{s}; std::vector<std::string> log;
  Rig() { h.onEvent = [&](const std::string& e) { log.push_back(e); }; HeaterCfg c; c.addr = s.addr; h.configure(c); }
  void run(uint32_t ms) { uint32_t e = s.t + ms; while ((int32_t)(s.t - e) < 0) { Frame f; if (s.receive(f, 50)) h.onFrame(f); h.tick(); } }
  void cfg(std::function<void(HeaterCfg&)> f) { HeaterCfg c; c.addr = s.addr; f(c); h.configure(c); } };

void setUp() { srand(7); } void tearDown() {}

void realFrame() {  // prawdziwa ramka z wiki DieselPilot
  uint8_t d[] = {0x17,0,0xca,0,0x44,0x5b,5,1,0,0x83,0x0a,0,0x98,0x1e,0xcd,0x1a,0,0,0xe2,0x9c,0x44,0x3e,0xae,0,0xed,0x3f};
  V2Info i; TEST_ASSERT_TRUE(v2Check(d, 26, i)); TEST_ASSERT_EQUAL_HEX32(0xCA00445B, i.addr); TEST_ASSERT_TRUE(i.isStatus);
  TEST_ASSERT_EQUAL_HEX8(0xED, crcCC1101(d, 24) >> 8);
  Rig r; Frame f; memcpy(f.d, d, 26); f.len = 26; r.h.onFrame(f); auto& s = r.h.status();
  TEST_ASSERT_EQUAL(ST_RUNNING, s.state); TEST_ASSERT_FLOAT_WITHIN(.01, 13.1, s.volt); TEST_ASSERT_EQUAL(152, s.caseT); TEST_ASSERT_EQUAL(30, s.setpoint); TEST_ASSERT_FLOAT_WITHIN(.01, 2.6, s.pump); TEST_ASSERT_FALSE(s.autoMode);
  d[7] ^= 1; TEST_ASSERT_FALSE(v2Check(d, 26, i));
}
void shortFrame() { Rig r; r.s.L = 21; r.run(5000); TEST_ASSERT_TRUE(r.h.status().valid); TEST_ASSERT_EQUAL(-5, r.h.status().ambient); }
void v24() { Rig r; r.s.volt = 281; r.run(5000); TEST_ASSERT_FLOAT_WITHIN(.01, 28.1, r.h.status().volt); }
void onOff() { Rig r; r.run(3000); r.h.requestOn(0, false); r.run(20000); TEST_ASSERT_TRUE(Heater::isOn(r.s.state)); TEST_ASSERT_EQUAL(1, r.s.powers); TEST_ASSERT_FALSE(r.h.busy());
  r.h.requestOn(0, false); r.run(20000); TEST_ASSERT_EQUAL(1, r.s.powers);  // drugie WŁ nie może zgasić
  r.h.requestOff(); r.run(20000); TEST_ASSERT_EQUAL(2, r.s.powers); r.h.requestOff(); r.run(200000); TEST_ASSERT_EQUAL(0, r.s.state); TEST_ASSERT_EQUAL(2, r.s.powers); }
void offWhenOffNeverStarts() { Rig r; r.h.requestOff(); r.run(60000); TEST_ASSERT_EQUAL(0, r.s.powers); TEST_ASSERT_EQUAL(0, r.s.state); }
void lossy() {  // 50% utraconych serii w obie strony, 1000 cykli wł/wył
  int silent = 0, reported = 0, offBad = 0;
  for (int k = 0; k < 1000; k++) { srand(k + 1); Rig r; r.s.loss = 0.5; r.h.requestOn(0, false); r.run(150000);
    if (!Heater::isOn(r.s.state)) (r.h.lastError().size() ? reported : silent)++;
    r.h.requestOff(); r.run(240000); if (Heater::isOn(r.s.state)) offBad++; }
  printf("straty 50%%: start nieudany i zgloszony %d/1000, po cichu %d, niewylaczony %d\n", reported, silent, offBad);
  TEST_ASSERT_EQUAL(0, silent); TEST_ASSERT_EQUAL(0, offBad); TEST_ASSERT_TRUE(reported < 60); }
void lossyOffNeverStarts() { for (int k = 0; k < 500; k++) { srand(k); Rig r; r.s.loss = .6; r.h.requestOff(); r.run(120000); TEST_ASSERT_EQUAL(0, r.s.powers); } }
void slowState() { Rig r; r.s.lag = 5000; r.h.requestOn(0, false); r.run(40000); TEST_ASSERT_EQUAL(1, r.s.powers); TEST_ASSERT_TRUE(Heater::isOn(r.s.state)); }
void dead() { Rig r; r.s.alive = false; r.h.requestOn(60, false); r.run(60000); TEST_ASSERT_FALSE(r.h.busy()); TEST_ASSERT_TRUE(r.h.lastError().size() > 0);
  r.s.alive = true; r.run(120000); TEST_ASSERT_EQUAL(0, r.s.powers); }  // stare żądanie nie odpala po powrocie łączności
void refuses() { Rig r; r.s.ignorePower = true; r.h.requestOn(0, false); r.run(90000); TEST_ASSERT_FALSE(r.h.busy()); TEST_ASSERT_TRUE(r.h.lastError().size() > 0); }
void cooldown() { Rig r; r.s.state = 8; r.s.stSince = r.s.t; r.h.requestOn(0, false); r.run(30000); TEST_ASSERT_TRUE(r.h.waitingCooldown()); TEST_ASSERT_EQUAL(0, r.s.powers); r.run(100000); TEST_ASSERT_EQUAL(1, r.s.powers); TEST_ASSERT_TRUE(Heater::isOn(r.s.state)); }
void timerOff() { Rig r; r.h.requestOn(10, false); r.run(5 * 60000); TEST_ASSERT_TRUE(Heater::isOn(r.s.state)); TEST_ASSERT_TRUE(r.h.remainingMs() > 0); r.run(6 * 60000); TEST_ASSERT_FALSE(Heater::isOn(r.s.state)); TEST_ASSERT_EQUAL(0, r.h.remainingMs()); r.run(20 * 60000); TEST_ASSERT_EQUAL(2, r.s.powers); }
void timerOffOutage() { Rig r; r.h.requestOn(10, false); r.run(5 * 60000); r.s.alive = false; r.run(20 * 60000); TEST_ASSERT_TRUE(Heater::isOn(r.s.state)); r.s.alive = true; r.run(3 * 60000); TEST_ASSERT_FALSE(Heater::isOn(r.s.state)); }
void maxRun() { Rig r; r.cfg([](HeaterCfg& c) { c.maxRunMin = 15; }); r.h.requestOn(0, false); r.run(14 * 60000); TEST_ASSERT_TRUE(Heater::isOn(r.s.state)); r.run(3 * 60000); TEST_ASSERT_FALSE(Heater::isOn(r.s.state)); }
void lowVolt() { Rig r; r.cfg([](HeaterCfg& c) { c.lowV = 11.5; c.minStartV = 12; }); r.h.requestOn(0, true); r.run(3 * 60000); TEST_ASSERT_EQUAL(5, r.s.state); r.s.volt = 112; r.run(30000); TEST_ASSERT_EQUAL(5, r.s.state); r.run(60000); TEST_ASSERT_FALSE(Heater::isOn(r.s.state));
  r.run(200000); r.h.requestOn(0, true); r.run(30000); TEST_ASSERT_FALSE(Heater::isOn(r.s.state)); }
void setTemp() { Rig r; r.h.requestOn(0, false); r.h.requestTemp(27); r.run(60000); TEST_ASSERT_TRUE(r.s.autoM); TEST_ASSERT_EQUAL(27, r.s.sp); TEST_ASSERT_FALSE(r.h.busy()); r.h.requestTemp(15); r.run(60000); TEST_ASSERT_EQUAL(15, r.s.sp); }
void setTempLossy() { int bad = 0; for (int k = 0; k < 100; k++) { srand(k); Rig r; r.s.loss = .4; r.h.requestTemp(31); r.run(240000); if (r.s.sp != 31 || !r.s.autoM) bad++; } printf("nastawa przy stratach 40%%: bledy %d/100\n", bad); TEST_ASSERT_EQUAL(0, bad); }
void setPump() { for (int st = 1; st <= 5; st += 2) { Rig r; r.s.pumpStep = st; r.h.requestPump(3.3); r.run(120000); TEST_ASSERT_FALSE(r.h.busy()); TEST_ASSERT_TRUE(abs(r.s.pump - 33) <= st / 2 + 1); } }
void offWins() { Rig r; r.h.requestOn(0, false); r.run(20000); r.h.requestTemp(35); r.h.requestOff(); r.run(20000); TEST_ASSERT_FALSE(Heater::isOn(r.s.state)); TEST_ASSERT_FALSE(r.h.busy()); }
void foreign() { Rig r; r.s.addr = 0x11223344; HeaterCfg c; c.addr = 0xCA00445B; r.h.configure(c); r.s.status(0); r.run(3000); TEST_ASSERT_FALSE(r.h.status().valid); }
void wrap() { Rig r; r.s.t = 0xFFFFFFFF - 200000; r.s.t -= r.s.t % 10; r.h.requestOn(10, false); r.run(5 * 60000); TEST_ASSERT_TRUE(Heater::isOn(r.s.state)); r.run(7 * 60000); TEST_ASSERT_FALSE(Heater::isOn(r.s.state)); }
void duty() { Rig r; r.h.viewerActive = true; r.run(3600000); float d = r.s.txCount * .16f / 3600; printf("zajetosc przy otwartym panelu %.1f%%\n", d * 100); TEST_ASSERT_TRUE(d < .1); }
void pairScan() { for (uint32_t f = 433900000; f <= 434020000; f += 7000) { Sim s; s.hf = f; s.pairing = true; Pairing p(s); PairResult r = p.runAuto(120000); TEST_ASSERT_TRUE(r.ok); TEST_ASSERT_EQUAL_HEX32(s.addr, r.addr); TEST_ASSERT_TRUE(r.verified); TEST_ASSERT_TRUE(abs((int)(r.freq - f)) <= 5000); } }
void pairPick() { Sim s; s.L = 21; Pairing p(s); uint32_t pick = 0; for (int i = 0; i < 60; i++) { s.t += 900; s.status(0); } s.t = 1000; p.onCandidates = [&](const std::vector<Candidate>& c) { pick = c[0].addr; }; p.picked = [&] { return pick; }; s.status(0); PairResult r = p.runAuto(60000); TEST_ASSERT_TRUE(r.ok); TEST_ASSERT_TRUE(r.verified); }
void pairNone() { Sim s; s.alive = false; Pairing p(s); TEST_ASSERT_FALSE(p.runAuto(30000).ok); }
void timers() { Timer t[2]; int32_t k[2] = {-1, -1}; t[0].en = true; t[0].days = 0b0011111; t[0].start = 390;
  TEST_ASSERT_EQUAL(-1, dueTimer(t, 2, 0, 389, 100, k)); TEST_ASSERT_EQUAL(0, dueTimer(t, 2, 0, 390, 100, k)); TEST_ASSERT_EQUAL(-1, dueTimer(t, 2, 0, 390, 100, k)); TEST_ASSERT_EQUAL(-1, dueTimer(t, 2, 0, 391, 100, k));
  TEST_ASSERT_EQUAL(-1, dueTimer(t, 2, 5, 390, 105, k)); TEST_ASSERT_EQUAL(-1, dueTimer(t, 2, 1, 450, 101, k)); TEST_ASSERT_EQUAL(0, dueTimer(t, 2, 1, 391, 101, k)); }
void v1() { Sim s; Heater h(s); HeaterCfg c; c.proto = PROTO_V1; c.addr = 0x0119524B; h.configure(c); Frame f; f.len = 10; uint8_t d[] = {0x2B,1,0x19,0x52,0x4B,0x31,0x20,0x01,0x95,0}; memcpy(f.d, d, 10); h.onFrame(f);
  TEST_ASSERT_EQUAL(5, h.status().state); TEST_ASSERT_FLOAT_WITHIN(.1, 3, h.status().pump); TEST_ASSERT_EQUAL(12, h.status().ambient);
  f.d[7] = 32 + 11; f.d[8] = 0x83; h.onFrame(f); TEST_ASSERT_TRUE(h.status().autoMode); TEST_ASSERT_EQUAL(23, h.status().setpoint); }

// ── V1 ──
struct RigV1 : Rig { RigV1() { s.v1 = true; s.addr = 0x06112233; s.hf = 433920000; s.autoM = false; s.setProto(PROTO_V1); s.setFreq(433920000, 433920000); HeaterCfg c; c.proto = PROTO_V1; c.addr = s.addr; h.configure(c); } };
void v1Real() {  // ramki z raportu użytkownika
  uint8_t h[] = {0x2B,0x06,0x11,0x22,0x33,0x31,0x00,0x07,0x13,0x8A}, g[] = {0x2B,0x06,0x85,0x00,0x01,0xC6,0x20,0x54,0x23,0x20}, o[10];
  TEST_ASSERT_EQUAL_HEX32(0x06112233, v1Id(h)); TEST_ASSERT_TRUE(v1Known(h)); TEST_ASSERT_FALSE(v1Known(g));
  v1Build(0x06112233, 0x29, 0, 0, 0, o); const uint8_t w[] = {0x2B,0x06,0x11,0x22,0x33,0x29,0,0,0}; TEST_ASSERT_EQUAL_MEMORY(w, o, 9);
  RigV1 r; Frame f; memcpy(f.d, h, 10); f.len = 10; r.h.onFrame(f); TEST_ASSERT_TRUE(r.h.status().valid); TEST_ASSERT_EQUAL(ST_OFF, r.h.status().state); }
void v1Values() {  // kolejne ramki z drugiego raportu, pilot pokazywał 8°C
  RigV1 r; auto feed = [&](std::vector<uint8_t> v) { Frame f; const uint8_t p[] = {0x2B,0x06,0x11,0x22,0x33}; memcpy(f.d, p, 5); memcpy(f.d + 5, v.data(), 5); f.len = 10; r.h.onFrame(f); }; auto& s = r.h.status();
  feed({0x31,0x00,0x07,0x13,0x8A}); TEST_ASSERT_EQUAL(9, s.ambient); TEST_ASSERT_FLOAT_WITHIN(.1, 14, s.volt); TEST_ASSERT_TRUE(s.ambientValid); TEST_ASSERT_EQUAL(0, s.error);
  feed({0x31,0x00,0x06,0x93,0x04}); TEST_ASSERT_EQUAL(8, s.ambient); TEST_ASSERT_FLOAT_WITHIN(.1, 13, s.volt);
  feed({0x31,0x20,0x03,0x13,0x0D}); TEST_ASSERT_EQUAL(8, s.ambient); TEST_ASSERT_FLOAT_WITHIN(.1, 6, s.pump); TEST_ASSERT_FALSE(s.autoMode); TEST_ASSERT_EQUAL(ST_RUNNING, s.state);
  feed({0x32,0x20,0x06,0x93,0x08}); TEST_ASSERT_FLOAT_WITHIN(.1, 13, s.volt); TEST_ASSERT_EQUAL(8, s.ambient);
  feed({0x31,0xA0,0x38,0x00,0x09}); TEST_ASSERT_EQUAL(112, s.caseT); TEST_ASSERT_EQUAL(8, s.ambient);
  feed({0x31,0x20,0x28,0x13,0x01}); TEST_ASSERT_TRUE(s.autoMode); TEST_ASSERT_EQUAL(16, s.setpoint);
  feed({0x31,0x60,0x00,0x13,0x0B}); TEST_ASSERT_EQUAL(ST_COOLING, s.state); TEST_ASSERT_EQUAL(8, s.ambient); }
void v1Pair() { Sim s; s.v1 = true; s.addr = 0x06112233; s.hf = 433920000; s.remote = true; s.loss = .2; Pairing p(s); uint32_t pick = 0; int kind = -1;
  p.onCandidates = [&](const std::vector<Candidate>& c) { TEST_ASSERT_EQUAL(1, c.size()); kind = c[0].kind; if (c[0].count > 6) pick = c[0].addr; }; p.picked = [&] { return pick; };
  PairResult r = p.runAuto(120000); TEST_ASSERT_TRUE(r.ok); TEST_ASSERT_TRUE(r.verified); TEST_ASSERT_EQUAL(PROTO_V1, r.proto); TEST_ASSERT_EQUAL_HEX32(0x06112233, r.addr); TEST_ASSERT_EQUAL(0, kind); }
void v1Cycle() { int bad = 0, rep = 0; for (int k = 0; k < 200; k++) { srand(k + 1); RigV1 r; r.s.loss = k % 2 ? .4 : 0; r.s.remote = k % 4 > 1; r.h.requestOn(0, false); r.run(120000); if (!Heater::isOn(r.s.state) || r.h.busy()) bad++;
    r.h.requestPump(5); r.run(120000); if (r.s.level != 5) (r.h.lastError().size() ? rep : bad)++; r.h.requestTemp(24); r.run(180000); if (!r.s.autoM || r.s.sp != 24) (r.h.lastError().size() ? rep : bad)++;
    r.h.requestOff(); r.run(120000); if (Heater::isOn(r.s.state) || r.s.v1on != 1) bad++; } printf("V1, straty do 40%%: ciche bledy %d/800, zgloszone %d\n", bad, rep); TEST_ASSERT_EQUAL(0, bad); TEST_ASSERT_TRUE(rep < 8); }
void v1Timer() { RigV1 r; r.h.requestOn(10, false); r.run(9 * 60000); TEST_ASSERT_TRUE(Heater::isOn(r.s.state)); r.run(3 * 60000); TEST_ASSERT_FALSE(Heater::isOn(r.s.state)); }

int main() { UNITY_BEGIN();
  RUN_TEST(realFrame); RUN_TEST(shortFrame); RUN_TEST(v24); RUN_TEST(onOff); RUN_TEST(offWhenOffNeverStarts); RUN_TEST(lossy); RUN_TEST(lossyOffNeverStarts); RUN_TEST(slowState); RUN_TEST(dead); RUN_TEST(refuses); RUN_TEST(cooldown);
  RUN_TEST(timerOff); RUN_TEST(timerOffOutage); RUN_TEST(maxRun); RUN_TEST(lowVolt); RUN_TEST(setTemp); RUN_TEST(setTempLossy); RUN_TEST(setPump); RUN_TEST(offWins); RUN_TEST(foreign); RUN_TEST(wrap); RUN_TEST(duty);
  RUN_TEST(pairScan); RUN_TEST(pairPick); RUN_TEST(pairNone); RUN_TEST(timers); RUN_TEST(v1); RUN_TEST(v1Real); RUN_TEST(v1Values); RUN_TEST(v1Pair); RUN_TEST(v1Cycle); RUN_TEST(v1Timer); return UNITY_END(); }
