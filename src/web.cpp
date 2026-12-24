#include "app.h"
#include <ArduinoJson.h>
#include <AsyncJson.h>
#include <ESPAsyncWebServer.h>
#include <Update.h>
#include <esp_core_dump.h>
#include <WiFi.h>
#include "web_page.h"

static AsyncWebServer srv(80);

static bool authOk(AsyncWebServerRequest* r) {
  Config c = cfgGet();
  return !c.admin[0] || r->authenticate("admin", c.admin);
}
// własny nagłówek blokuje obcym stronom wysyłanie komend z przeglądarki domownika
static bool originOk(AsyncWebServerRequest* r) { return r->method() == HTTP_GET || r->hasHeader("X-Webasto"); }

static void sendJson(AsyncWebServerRequest* r, const JsonDocument& j, int code = 200) {
  String s; serializeJson(j, s);
  AsyncWebServerResponse* a = r->beginResponse(code, "application/json", s);
  a->addHeader("Cache-Control", "no-store"); r->send(a);
}
static void ok(AsyncWebServerRequest* r) { r->send(200, "application/json", "{\"ok\":true}"); }
static void bad(AsyncWebServerRequest* r, const char* m) { JsonDocument j; j["error"] = m; sendJson(r, j, 400); }
static void put(char* d, size_t n, JsonVariant v) { if (v.is<const char*>()) strlcpy(d, v.as<const char*>(), n); }

static void hState(AsyncWebServerRequest* r) {
  lastViewer = millis() | 1;
  Snap s = snapGet(); NetInfo n = netInfo(); Config c = cfgGet(); JsonDocument j;
  j["fw"] = FW_VERSION; j["up"] = millis() / 1000; j["time"] = timeOk() ? time(nullptr) : 0; j["paired"] = s.paired; j["proto"] = c.proto; j["link"] = s.link;
  if (s.st.valid) {
    JsonObject o = j["st"].to<JsonObject>();
    o["age"] = (millis() - s.st.ms) / 1000; o["s"] = s.st.state; o["code"] = stateName(s.st.state); o["name"] = stateLabel(s.st.state); o["on"] = Heater::isOn(s.st.state); o["stopping"] = Heater::isStopping(s.st.state);
    o["err"] = isFault(s.st.error) ? s.st.error : 0; o["errTxt"] = errorLabel(s.st.error); o["rssi"] = s.st.rssi;
    if (s.st.voltValid) o["volt"] = roundf(s.st.volt * 10) / 10;
    if (s.st.ambientValid) o["amb"] = s.st.ambient;
    if (s.st.caseValid) o["case"] = s.st.caseT;
    if (s.st.cfgValid) { o["auto"] = s.st.autoMode; o["set"] = s.st.setpoint; o["pump"] = roundf(s.st.pump * 10) / 10; }
  }
  j["goal"] = s.goal; j["busy"] = s.busy; j["cool"] = s.cooldown; j["remain"] = s.remain / 1000; j["run"] = s.run; j["msg"] = s.err;
  JsonObject x = j["radio"].to<JsonObject>(); x["ok"] = s.radio.ok; x["code"] = s.radio.code; x["tx"] = s.radio.tx; x["good"] = s.radio.good; x["bad"] = s.radio.bad; x["freq"] = s.radio.freq;
  JsonObject w = j["net"].to<JsonObject>(); w["sta"] = n.sta; w["ap"] = n.ap; w["ip"] = n.ip; w["ssid"] = n.ssid; w["rssi"] = n.rssi; w["host"] = c.host; j["mqtt"] = mqttState(); j["lang"] = c.lang ? "en" : "pl"; j["langSet"] = c.langSet;
  JsonObject p = j["pair"].to<JsonObject>(); p["active"] = s.pair.active; p["done"] = s.pair.done; p["ok"] = s.pair.ok; p["ver"] = s.pair.verified; p["stage"] = s.pair.stage; p["pct"] = s.pair.pct;
  JsonArray l = p["list"].to<JsonArray>();
  for (auto& k : s.pair.list) { JsonObject o = l.add<JsonObject>(); char a[9]; snprintf(a, 9, "%08lX", (unsigned long)k.addr); o["addr"] = a; o["proto"] = k.proto; o["freq"] = k.freq; o["rssi"] = k.rssi; o["kind"] = k.kind; o["n"] = k.count; }
  sendJson(r, j);
}
static void hCmd(AsyncWebServerRequest* r, JsonVariant& j) {
  String a = j["a"] | ""; Cmd c{C_OFF};
  if (a == "on") { int m = j["min"] | 0; if (m < 0 || m > 1440) return bad(r, tr("Zły czas", "Invalid time")); c.t = C_ON; c.u = m; }
  else if (a == "off") c.t = C_OFF;
  else if (a == "mode") { c.t = C_MODE; c.b = j["auto"]; }
  else if (a == "temp") { c.t = C_TEMP; c.v = j["v"] | 20; }
  else if (a == "pump") { c.t = C_PUMP; c.v = j["v"] | 2.0f; }
  else if (a == "run") { int m = j["min"] | 0; if (m < 0 || m > 1440) return bad(r, tr("Zły czas", "Invalid time")); c.t = C_RUN; c.u = m; }
  else if (a == "ack") c.t = C_CLEAR_ERR;
  else return bad(r, tr("Nieznana komenda", "Unknown command"));
  if (!cfgGet().addr && a != "ack") return bad(r, tr("Najpierw sparuj piec", "Pair the heater first"));
  if (!post(c)) return bad(r, tr("Kolejka pełna, spróbuj ponownie", "Queue is full, try again"));
  if (a == "on") logAdd(c.u ? String(tr("Panel: włącz na ", "Panel: turn on for ")) + String(c.u) + " min" : String(tr("Panel: włącz bez limitu", "Panel: turn on, no limit")));
  if (a == "off") logAdd(tr("Panel: wyłącz", "Panel: turn off"));
  ok(r);
}
static void hPair(AsyncWebServerRequest* r, JsonVariant& j) {
  String a = j["a"] | "";
  if (a == "start") { if (snapGet().pair.active) return bad(r, tr("Parowanie już trwa", "Pairing is already running")); Cmd c{C_PAIR}; c.u = (j["proto"] | 0) == 1 ? PROTO_V1 : 0; post(c); }
  else if (a == "tune") post({C_TUNE});
  else if (a == "cancel") pairAbort();
  else if (a == "pick") pairChoose(strtoul(j["addr"] | "0", nullptr, 16));
  else if (a == "manual") {
    uint32_t ad = strtoul(j["addr"] | "0", nullptr, 16), f = j["freq"] | 433937000u; int p = (j["proto"] | 2) == 1 ? PROTO_V1 : PROTO_V2;
    if (!ad) return bad(r, tr("Zły adres", "Invalid address"));
    if (f < 433050000 || f > 434790000) return bad(r, tr("Częstotliwość poza 433,05-434,79 MHz", "Frequency outside 433.05-434.79 MHz"));
    Config c = cfgGet(); c.addr = ad; c.freq = f; c.proto = p; cfgSet(c);
  } else if (a == "forget") { Config c = cfgGet(); c.addr = 0; cfgSet(c); }
  else return bad(r, tr("Nieznane", "Unknown"));
  ok(r);
}
static void hCfgGet(AsyncWebServerRequest* r) {
  Config c = cfgGet(); JsonDocument j; char a[9]; snprintf(a, 9, "%08lX", (unsigned long)c.addr);
  for (int i = 0; i < 3; i++) { j["nets"][i]["ssid"] = c.nets[i].ssid; j["nets"][i]["has"] = c.nets[i].pass[0] != 0; }
  j["apAlways"] = c.apAlways; j["apPass"] = c.apPass; j["host"] = c.host; j["hasAdmin"] = c.admin[0] != 0; j["proto"] = c.proto; j["addr"] = c.addr ? a : ""; j["freq"] = c.freq; j["dbm"] = c.dbm;
  j["lang"] = c.lang ? "en" : "pl"; j["tz"] = c.tz; j["minStartV"] = c.minStartV; j["lowV"] = c.lowV; j["maxRun"] = c.maxRun;
  JsonObject m = j["mqtt"].to<JsonObject>(); m["on"] = c.mqttOn; m["host"] = c.mqttHost; m["port"] = c.mqttPort; m["user"] = c.mqttUser; m["has"] = c.mqttPass[0] != 0; m["topic"] = c.mqttTopic; m["ha"] = c.ha;
  sendJson(r, j);
}
// Pola, których nie ma w żądaniu, zostają bez zmian. Puste hasło WiFi/MQTT = zostaw stare.
static void hCfgSet(AsyncWebServerRequest* r, JsonVariant& j) {
  Config c = cfgGet(); bool net = false;
  if (j["nets"].is<JsonArray>()) {
    Net old[3]; memcpy(old, c.nets, sizeof old);
    for (int i = 0; i < 3; i++) {
      Net n; JsonVariant v = j["nets"][i]; put(n.ssid, 33, v["ssid"]); put(n.pass, 65, v["pass"]);
      if (n.ssid[0] && !n.pass[0]) for (auto& o : old) if (!strcmp(o.ssid, n.ssid)) strcpy(n.pass, o.pass);
      size_t L = strlen(n.pass); if (L && L < 8) return bad(r, tr("Hasło WiFi ma mniej niż 8 znaków", "WiFi password is shorter than 8 characters"));
      c.nets[i] = n;
    }
    net = true;
  }
  if (j["apAlways"].is<bool>()) { c.apAlways = j["apAlways"]; net = true; }
  if (j["apPass"].is<const char*>()) { size_t L = strlen(j["apPass"]); if (L < 8 || L > 16) return bad(r, tr("Hasło własnej sieci: 8-16 znaków", "Own network password: 8-16 characters")); put(c.apPass, 17, j["apPass"]); }
  if (j["host"].is<const char*>()) { put(c.host, 25, j["host"]); for (char* p = c.host; *p; p++) if (!isalnum((unsigned char)*p) && *p != '-') return bad(r, tr("Nazwa: tylko litery, cyfry i myślnik", "Name: only letters, digits and hyphens")); if (!c.host[0]) strcpy(c.host, "webasto"); }
  if (j["lang"].is<const char*>()) { c.lang = !strcmp(j["lang"], "en"); c.langSet = true; }
  if (j["tz"].is<const char*>()) {
    const char* z = j["tz"]; size_t L = strlen(z); bool good = L >= 3 && L < sizeof c.tz;
    for (const char* p = z; *p && good; p++) if (!isalnum((unsigned char)*p) && !strchr("<>+-,./:", *p)) good = false;
    if (!good) return bad(r, tr("Zła strefa czasowa", "Invalid time zone"));
    put(c.tz, sizeof c.tz, j["tz"]);
  }
  if (j["admin"].is<const char*>()) put(c.admin, 33, j["admin"]);
  if (j["dbm"].is<int>()) c.dbm = constrain(j["dbm"].as<int>(), 2, 17);
  if (j["minStartV"].is<float>()) c.minStartV = constrain(j["minStartV"].as<float>(), 0.f, 30.f);
  if (j["lowV"].is<float>()) c.lowV = constrain(j["lowV"].as<float>(), 0.f, 30.f);
  if (j["maxRun"].is<int>()) c.maxRun = constrain(j["maxRun"].as<int>(), 0, 1440);
  JsonVariant m = j["mqtt"];
  if (m.is<JsonObject>()) {
    c.mqttOn = m["on"] | false; put(c.mqttHost, 65, m["host"]); c.mqttPort = m["port"] | 1883; put(c.mqttUser, 33, m["user"]); if ((m["pass"] | "")[0]) put(c.mqttPass, 65, m["pass"]);
    put(c.mqttTopic, 33, m["topic"]); if (!c.mqttTopic[0]) strcpy(c.mqttTopic, "webasto"); c.ha = m["ha"] | true;
  }
  cfgSet(c); if (net) netReconnect(); ok(r);
}
static void hTimGet(AsyncWebServerRequest* r) {
  Timer t[MAX_TIMERS]; timersGet(t); JsonDocument j; JsonArray a = j.to<JsonArray>();
  for (auto& x : t) if (x.start || x.days || x.en || x.value) { JsonObject o = a.add<JsonObject>(); o["en"] = x.en; o["days"] = x.days; o["start"] = x.start; o["run"] = x.run; o["mode"] = x.mode; o["value"] = x.value; }
  sendJson(r, j);
}
static void hTimSet(AsyncWebServerRequest* r, JsonVariant& j) {
  JsonArray a = j["timers"]; if (a.isNull() || a.size() > MAX_TIMERS) return bad(r, tr("Najwyżej 8 timerów", "8 timers at most"));
  Timer t[MAX_TIMERS]; int i = 0;
  for (JsonVariant o : a) { Timer& x = t[i++]; x.en = o["en"]; x.days = (o["days"] | 0) & 127; x.start = constrain(o["start"] | 0, 0, 1439); x.run = constrain(o["run"] | 60, 0, 1440); x.mode = constrain(o["mode"] | 0, 0, 2); x.value = o["value"] | 0.0f; }
  timersSet(t); ok(r);
}
static void hHist(AsyncWebServerRequest* r) {
  auto h = histGet(); AsyncResponseStream* s = r->beginResponseStream("application/json");
  s->print("["); bool f = true; for (auto& x : h) { s->printf("%s[%d,%d,%d,%d]", f ? "" : ",", x.amb, x.cas, x.dv, x.st); f = false; } s->print("]"); r->send(s);
}
// Ślad ostatniej awarii, zapisany przez układ w osobnej partycji (przeżywa aktualizację z panelu)
static bool hasCrash = false; static esp_core_dump_summary_t crash;
static void crashRead(void*) {   // raz, w tle, bo czytanie flash blokowałoby serwer
  vTaskDelay(pdMS_TO_TICKS(3000));
  uint32_t t = millis();
  hasCrash = esp_core_dump_image_check() == ESP_OK && esp_core_dump_get_summary(&crash) == ESP_OK;   // ustawiane dopiero po odczycie całości
  Serial.printf("Zrzut awarii: %s, %lu ms\n", hasCrash ? "jest" : "brak", (unsigned long)(millis() - t));
  vTaskDelete(nullptr);
}
static void crashInfo(JsonObject o) {
  if (!hasCrash) return;
  o["task"] = String(crash.exc_task); o["pc"] = String(crash.exc_pc, HEX); o["cause"] = crash.ex_info.exc_cause; o["elf"] = String((const char*)crash.app_elf_sha256);
  String b; for (uint32_t i = 0; i < crash.exc_bt_info.depth && i < 16; i++) b += String(crash.exc_bt_info.bt[i], HEX) + " ";
  o["bt"] = b;
}
static void hDiag(AsyncWebServerRequest* r) {
  Snap s = snapGet(); Config c = cfgGet(); JsonDocument j;
  j["fw"] = FW_VERSION; j["chip"] = s.radio.code; j["tx"] = s.radio.tx; j["good"] = s.radio.good; j["bad"] = s.radio.bad; j["freq"] = c.freq; j["heap"] = ESP.getFreeHeap(); j["heapMin"] = ESP.getMinFreeHeap(); j["reset"] = (int)esp_reset_reason(); crashInfo(j["crash"].to<JsonObject>()); j["proto"] = c.proto; { char a[9]; snprintf(a, 9, "%08lX", (unsigned long)c.addr); j["addr"] = a; }
  JsonArray l = j["log"].to<JsonArray>(); for (auto& x : logGet()) { JsonObject o = l.add<JsonObject>(); o["t"] = x.t; o["up"] = x.up; o["s"] = x.s; }
  JsonArray w = j["raw"].to<JsonArray>();
  for (auto& x : rawGet()) { JsonObject o = w.add<JsonObject>(); String h; char b[4]; for (int i = 0; i < x.f.len; i++) { snprintf(b, 4, "%02X", x.f.d[i]); h += b; } o["up"] = x.up; o["ok"] = x.ok; o["n"] = x.n; o["rssi"] = x.f.rssi; o["freq"] = x.f.freq; o["hex"] = h; }
  sendJson(r, j);
}
static void hUpload(AsyncWebServerRequest* r, const String&, size_t idx, uint8_t* d, size_t len, bool fin) {
  if (!authOk(r) || !originOk(r)) return;
  if (!idx) {
    if (len < 1 || d[0] != 0xE9) { logAdd(tr("To nie jest plik firmware", "This is not a firmware file")); return; }
    // pełny obraz (do wgrania kablem) zaczyna się od 0xFF, więc przejdzie tylko webasto-pilot-ota.bin
    otaActive = true; logAdd(tr("Aktualizacja firmware", "Firmware update")); if (!Update.begin(UPDATE_SIZE_UNKNOWN)) { otaActive = false; return; }
  }
  if (!Update.isRunning()) return;
  if (Update.write(d, len) != len) { Update.abort(); otaActive = false; return; }
  if (fin) { if (Update.end(true)) requestReboot(); else otaActive = false; }
}
void webBegin() {
  xTaskCreatePinnedToCore(crashRead, "crash", 6144, nullptr, 1, nullptr, 1);
  srv.addMiddleware([](AsyncWebServerRequest* r, ArMiddlewareNext next) {
    if (!authOk(r)) return r->requestAuthentication(AsyncAuthType::AUTH_BASIC, "Webasto Pilot");
    if (!originOk(r)) return r->send(403, "text/plain", "Brak naglowka X-Webasto");
    next();
  });
  srv.on("/", HTTP_GET, [](AsyncWebServerRequest* r) { auto* a = r->beginResponse(200, "text/html; charset=utf-8", WEB_PAGE, WEB_PAGE_LEN); a->addHeader("Content-Encoding", "gzip"); a->addHeader("Cache-Control", "no-cache"); r->send(a); });
  srv.on("/manifest.json", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(200, "application/json", "{\"name\":\"Webasto Pilot\",\"short_name\":\"Webasto\",\"start_url\":\"/\",\"display\":\"standalone\",\"background_color\":\"#14181b\",\"theme_color\":\"#14181b\",\"icons\":[{\"src\":\"/icon.svg\",\"sizes\":\"any\",\"type\":\"image/svg+xml\"}]}"); });
  srv.on("/icon.svg", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(200, "image/svg+xml", "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'><rect width='64' height='64' rx='14' fill='#14181b'/><path d='M33 9c3 10 15 15 15 29a16 16 0 0 1-32 0c0-7 4-11 7-15 1 5 3 7 5 8 1-8 0-14 5-22z' fill='#ff8a3d'/></svg>"); });
  srv.on("/api/state", HTTP_GET, hState);
  srv.on("/api/config", HTTP_GET, hCfgGet);
  srv.on("/api/config", HTTP_POST, hCfgSet);
  srv.on("/api/timers", HTTP_GET, hTimGet);
  srv.on("/api/timers", HTTP_POST, hTimSet);
  srv.on("/api/history", HTTP_GET, hHist);
  srv.on("/api/diag", HTTP_GET, hDiag);
  srv.on("/api/cmd", HTTP_POST, hCmd);
  srv.on("/api/pair", HTTP_POST, hPair);
  srv.on("/api/time", HTTP_POST, [](AsyncWebServerRequest* r, JsonVariant& j) { timeFromBrowser(j["t"] | 0L); ok(r); });
  srv.on("/api/system", HTTP_POST, [](AsyncWebServerRequest* r, JsonVariant& j) { String a = j["a"] | ""; if (a == "reboot") requestReboot(); else if (a == "factory") factoryReset(); else return bad(r, tr("Nieznane", "Unknown")); ok(r); });
  srv.on("/api/update", HTTP_POST, [](AsyncWebServerRequest* r) { if (Update.isFinished() && !Update.hasError()) ok(r); else bad(r, tr("Aktualizacja nieudana. Wybierz plik webasto-pilot-ota.bin", "Update failed. Choose the file webasto-pilot-ota.bin")); }, hUpload);
  srv.onNotFound([](AsyncWebServerRequest* r) {
    if (r->url().startsWith("/api/")) return bad(r, tr("Nie ma takiego adresu", "No such address"));
    r->redirect(String("http://") + r->client()->localIP().toString() + "/");   // portal w telefonie
  });
  srv.begin();
}
