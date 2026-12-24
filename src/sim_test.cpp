#ifdef SIM_BOARD
// Test całego firmware w QEMU: klient HTTP na tej samej płytce rozmawia z prawdziwym API.
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include "app.h"
#ifndef SIM_QUICK
#define SIM_QUICK 0
#endif
static int bad = 0;
static void chk(const char* n, bool v) { Serial.printf("%s %s\n", v ? "PASS" : "FAIL", n); if (!v) bad++; }
static int req(const char* m, const char* p, const char* b, JsonDocument* o, bool hdr = true, const char* pw = nullptr) {
  HTTPClient h; h.setTimeout(8000); h.begin(String("http://127.0.0.1") + p); if (hdr) h.addHeader("X-Webasto", "1"); if (pw) h.setAuthorization("admin", pw);
  h.addHeader("Content-Type", "application/json"); int c = h.sendRequest(m, b ? String(b) : String()); String s = h.getString(); if (o) { o->clear(); deserializeJson(*o, s); } h.end(); return c;
}
static bool until(uint32_t ms, std::function<bool(JsonDocument&)> f) { JsonDocument j; uint32_t t = millis(); while (millis() - t < ms) { if (req("GET", "/api/state", nullptr, &j) == 200 && f(j)) return true; delay(400); } String s; serializeJson(j, s); Serial.println(s); return false; }
static void run(void*) {
  delay(1500); JsonDocument j; Preferences p; p.begin("simt", false); int ph = p.getInt("ph", 0);
  if (p.getInt("quick", 0) == 0 && SIM_QUICK) { p.putInt("quick", 1); p.putInt("ph", 2); abort(); }
  if (ph == 0) {
    chk("strona", req("GET", "/", nullptr, nullptr) == 200); chk("bez parowania", req("POST", "/api/cmd", "{\"a\":\"on\",\"min\":1}", &j) == 400);
    chk("blokada bez naglowka", req("POST", "/api/cmd", "{\"a\":\"off\"}", nullptr, false) == 403);
    chk("czas z telefonu", req("POST", "/api/time", "{\"t\":1798000000}", &j) == 200 && timeOk());
    req("GET", "/api/state", nullptr, &j); chk("nowa plytka bez jezyka", j["langSet"] == false && j["lang"] == "pl");
    chk("jezyk i strefa", req("POST", "/api/config", "{\"lang\":\"en\",\"tz\":\"EST5EDT,M3.2.0,M11.1.0\"}", &j) == 200);
    { time_t t = 1798000000; tm a; localtime_r(&t, &a); tm g; gmtime_r(&t, &g); chk("zegar w nowej strefie", (g.tm_hour - a.tm_hour + 24) % 24 == 5); }
    chk("zla strefa odrzucona", req("POST", "/api/config", "{\"tz\":\"a b;c\"}", &j) == 400);
    chk("blad po angielsku", req("POST", "/api/cmd", "{\"a\":\"on\"}", &j) == 400 && j["error"] == "Pair the heater first");
    chk("start parowania", req("POST", "/api/pair", "{\"a\":\"start\",\"proto\":2}", &j) == 200);
    chk("sparowany i zweryfikowany", until(90000, [](JsonDocument& s) { return s["pair"]["done"] && s["pair"]["ver"]; }));
    req("GET", "/api/config", nullptr, &j); Serial.printf("freq %u (piec 433951000)\n", j["freq"].as<unsigned>()); chk("adres", j["addr"] == "CA00445B"); chk("czestotliwosc", abs((int)(j["freq"].as<long>() - 433951000)) <= 5000);
    chk("wlacz", req("POST", "/api/cmd", "{\"a\":\"on\",\"min\":2}", &j) == 200); chk("grzeje, licznik leci", until(30000, [](JsonDocument& s) { return s["st"]["on"] && s["remain"].as<int>() > 60 && s["goal"] == -1; }));
    req("POST", "/api/cmd", "{\"a\":\"temp\",\"v\":27}", &j); chk("nastawa 27 w termostacie", until(30000, [](JsonDocument& s) { return s["st"]["set"] == 27 && s["st"]["auto"]; }));
    req("POST", "/api/timers", "{\"timers\":[{\"en\":true,\"days\":31,\"start\":390,\"run\":60,\"mode\":1,\"value\":21.5}]}", &j); req("GET", "/api/timers", nullptr, &j); chk("timery", j.size() == 1 && j[0]["start"] == 390 && j[0]["value"] == 21.5f);
    req("POST", "/api/config", "{\"mqtt\":{\"on\":false,\"host\":\"x\",\"port\":1883,\"user\":\"u\",\"pass\":\"sekret\",\"topic\":\"t\"},\"lowV\":11.2,\"maxRun\":300}", &j); req("GET", "/api/config", nullptr, &j); String s; serializeJson(j, s);
    chk("ustawienia bez wycieku hasla", j["mqtt"]["has"] && s.indexOf("sekret") < 0 && j["maxRun"] == 300);
    chk("zle dane odrzucone", req("POST", "/api/pair", "{\"a\":\"manual\",\"addr\":\"CA00445B\",\"freq\":868000000}", &j) == 400);
    chk("historia", req("GET", "/api/history", nullptr, &j) == 200 && j.size() >= 1); chk("diagnostyka", req("GET", "/api/diag", nullptr, &j) == 200 && j["raw"].size() > 0 && j["log"].size() > 3);
    p.putInt("ph", 1); Serial.println("--- restart w trakcie grzania"); req("POST", "/api/system", "{\"a\":\"reboot\"}", &j); vTaskDelete(nullptr);
  }
  if (ph == 2) {
    p.putInt("ph", 0); delay(16000); int rc = req("GET", "/api/diag", nullptr, &j); Serial.printf("diag http %d, fw %s\n", rc, j["fw"] | "?"); String c; serializeJson(j["crash"], c); Serial.println(c);
    chk("slad awarii", j["crash"]["task"] == "simtest" && j["crash"]["bt"].as<String>().length() > 8);
    Serial.printf("KONIEC, bledy: %d\n", bad); vTaskDelete(nullptr);
  }
  p.putInt("ph", 2);
  req("GET", "/api/config", nullptr, &j); chk("po restarcie: jezyk i strefa", j["lang"] == "en" && j["tz"] == "EST5EDT,M3.2.0,M11.1.0");
  chk("stan po angielsku", until(15000, [](JsonDocument& s) { return s["st"]["name"] == "Heating" && s["st"]["code"] == "running"; }));
  chk("po restarcie: sparowany, grzeje, licznik jest", until(20000, [](JsonDocument& s) { return s["paired"] && s["st"]["on"] && s["remain"].as<int>() > 0; }));
  chk("piec sam sie wylaczyl po czasie", until(150000, [](JsonDocument& s) { return s["st"] && !s["st"]["on"] && s["remain"] == 0; }));
  req("POST", "/api/config", "{\"admin\":\"tajne\"}", &j); delay(300);
  chk("panel z haslem: 401", req("GET", "/api/state", nullptr, nullptr) == 401); chk("panel z haslem: 200", req("GET", "/api/state", nullptr, nullptr, true, "tajne") == 200);
  Preferences().begin("x", false); { Config k = cfgGet(); k.admin[0] = 0; cfgSet(k); }
  Serial.printf("wolna pamiec %u, minimum %u\n", ESP.getFreeHeap(), ESP.getMinFreeHeap()); Serial.printf("bledy: %d, teraz celowa awaria\n", bad); delay(500); abort();
}
void simTest() { xTaskCreatePinnedToCore(run, "simtest", 12288, nullptr, 1, nullptr, 0); }
#endif
