#include "app.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <esp_random.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <time.h>

volatile bool otaActive = false;
volatile uint32_t lastViewer = 0;
static SemaphoreHandle_t mtx;
static QueueHandle_t q;
static Preferences prefs;
static Config cfg;
static Timer timers[MAX_TIMERS];
static int32_t lastKey[MAX_TIMERS];
static Snap snap;
static std::vector<LogItem> logs;
static std::vector<RawItem> raws;
static Hist hist[HIST_N]; static int histN = 0, histPos = 0;
#ifdef SIM_BOARD   // firmware z symulowanym piecem, do testów w QEMU
#include "sim_heater.h"
struct SimBoard : Sim {
  RadioStats stats; void (*onRaw)(const Frame&, bool) = nullptr;
  bool begin(int8_t) { stats.ok = true; pairing = false; hf = 433951000; Preferences q; q.begin("simt", true); if (q.getInt("ph", 0) == 1) { state = shown = 5; } return true; }
  void setPower(int8_t) {}
  void realDelay(uint32_t ms) override { esp_task_wdt_reset(); vTaskDelay(pdMS_TO_TICKS(ms)); }
  void setFreq(uint32_t a, uint32_t b) override { Sim::setFreq(a, b); stats.freq = a; }
  bool receive(Frame& f, uint32_t to) override { bool r = Sim::receive(f, to); if (r) { stats.good++; if (onRaw) onRaw(f, true); } return r; }
};
SimBoard radio;
#else
static RadioSX1278 radio;
#endif
static Heater heater(radio);
static volatile bool pairCancel = false; static volatile uint32_t pairPick = 0;
static volatile bool ntpDone = false;
static uint32_t rebootAt = 0;

struct Lock { Lock() { xSemaphoreTakeRecursive(mtx, portMAX_DELAY); } ~Lock() { xSemaphoreGiveRecursive(mtx); } };

// ───────── pamięć trwała ─────────
static void cp(char* d, size_t n, const char* s) { strlcpy(d, s ? s : "", n); }

static void cfgLoad() {
  JsonDocument j;
  deserializeJson(j, prefs.getString("cfg", "{}"));
  Config c;
  for (int i = 0; i < 3; i++) { cp(c.nets[i].ssid, 33, j["n"][i]["s"]); cp(c.nets[i].pass, 65, j["n"][i]["p"]); }
  c.apAlways = j["apa"] | false;
  cp(c.apPass, 17, j["app"] | "");
  cp(c.host, 25, j["host"] | "webasto");
  cp(c.admin, 33, j["adm"] | "");
  c.proto = j["proto"] | (int)PROTO_V2; c.addr = j["addr"] | 0u; if (c.proto == PROTO_V1 && c.addr && c.addr < 0x1000000) c.addr |= 0x1000000; c.freq = j["freq"] | 433937000u; c.dbm = j["dbm"] | 10;
  c.minStartV = j["msv"] | 0.0f; c.lowV = j["lv"] | 0.0f; c.maxRun = j["mr"] | 0;
  c.mqttOn = j["mq"]["on"] | false; cp(c.mqttHost, 65, j["mq"]["h"] | ""); c.mqttPort = j["mq"]["port"] | 1883;
  cp(c.mqttUser, 33, j["mq"]["u"] | ""); cp(c.mqttPass, 65, j["mq"]["p"] | ""); cp(c.mqttTopic, 33, j["mq"]["t"] | "webasto"); c.ha = j["mq"]["ha"] | true;
  cp(c.tz, 48, j["tz"] | "CET-1CEST,M3.5.0,M10.5.0/3");
  // sparowana płytka ze starszej wersji zostaje przy polskim
  c.langSet = !j["lang"].isNull() || c.addr != 0; c.lang = (j["lang"] | 0) == 1; uiLang = c.lang;
  cfg = c;
}
static void cfgSave() {
  JsonDocument j; const Config& c = cfg;
  for (int i = 0; i < 3; i++) { j["n"][i]["s"] = c.nets[i].ssid; j["n"][i]["p"] = c.nets[i].pass; }
  j["apa"] = c.apAlways; j["app"] = c.apPass; j["host"] = c.host; j["adm"] = c.admin;
  j["proto"] = c.proto; j["addr"] = c.addr; j["freq"] = c.freq; j["dbm"] = c.dbm;
  j["msv"] = c.minStartV; j["lv"] = c.lowV; j["mr"] = c.maxRun;
  j["mq"]["on"] = c.mqttOn; j["mq"]["h"] = c.mqttHost; j["mq"]["port"] = c.mqttPort; j["mq"]["u"] = c.mqttUser; j["mq"]["p"] = c.mqttPass; j["mq"]["t"] = c.mqttTopic; j["mq"]["ha"] = c.ha;
  j["tz"] = c.tz; if (c.langSet) j["lang"] = c.lang;
  String s; serializeJson(j, s); prefs.putString("cfg", s);
}
static void timersLoad() {
  JsonDocument j; deserializeJson(j, prefs.getString("tim", "[]"));
  for (int i = 0; i < MAX_TIMERS; i++) {
    lastKey[i] = -1; JsonVariant o = j[i]; if (o.isNull()) continue;
    timers[i].en = o["e"]; timers[i].days = o["d"]; timers[i].start = o["s"]; timers[i].run = o["r"]; timers[i].mode = o["m"]; timers[i].value = o["v"];
  }
}
static void timersSave() {
  JsonDocument j;
  for (int i = 0; i < MAX_TIMERS; i++) { JsonObject o = j.add<JsonObject>(); auto& t = timers[i]; o["e"] = t.en; o["d"] = t.days; o["s"] = t.start; o["r"] = t.run; o["m"] = t.mode; o["v"] = t.value; }
  String s; serializeJson(j, s); prefs.putString("tim", s);
}
Config cfgGet() { Lock l; return cfg; }
void cfgSet(const Config& c) { { Lock l; if (strcmp(cfg.tz, c.tz)) { setenv("TZ", c.tz, 1); tzset(); } cfg = c; uiLang = c.lang; cfgSave(); } post({C_APPLY}); }
void timersGet(Timer o[]) { Lock l; for (int i = 0; i < MAX_TIMERS; i++) o[i] = timers[i]; }
void timersSet(const Timer in[]) { Lock l; for (int i = 0; i < MAX_TIMERS; i++) timers[i] = in[i]; timersSave(); }
Snap snapGet() { Lock l; return snap; }
bool post(const Cmd& c) {
  if (c.t == C_OFF) pairCancel = true;             // wyłączenie ma pierwszeństwo przed parowaniem
  return xQueueSend(q, &c, 0) == pdTRUE;
}
void pairAbort() { pairCancel = true; }
void pairChoose(uint32_t a) { pairPick = a; }

// ───────── czas ─────────
bool timeOk() { return time(nullptr) > 1735689600; }
void timeFromBrowser(time_t t) {
  if (ntpDone || t < 1735689600) return;           // NTP ma pierwszeństwo
  if (llabs((long long)t - time(nullptr)) < 3) return;
  timeval tv = {t, 0}; settimeofday(&tv, nullptr);
}

// ───────── dziennik ─────────
void logAdd(const String& s) {
  Serial.println(s);
  Lock l; LogItem i; i.t = timeOk() ? time(nullptr) : 0; i.up = millis() / 1000; i.s = s;
  if (logs.size() >= 60) logs.erase(logs.begin());
  logs.push_back(i);
}
std::vector<LogItem> logGet() { Lock l; return logs; }
std::vector<RawItem> rawGet() { Lock l; return raws; }
std::vector<Hist> histGet() { Lock l; std::vector<Hist> v; v.reserve(histN); for (int i = 0; i < histN; i++) v.push_back(hist[(histPos - histN + i + HIST_N) % HIST_N]); return v; }
static void onRaw(const Frame& f, bool ok) {
  Lock l;
  // powtórki zliczamy, żeby odpytywanie nie wypychało z listy rzadkich ramek; ostatni bajt V1 to szum
  size_t cmp = f.len == V1_LEN ? 9 : 23;
  for (auto& r : raws) if (r.ok == ok && r.f.len == f.len && !memcmp(r.f.d, f.d, cmp)) { r.n++; r.up = millis() / 1000; r.f.rssi = f.rssi; return; }
  if (raws.size() >= 40) { size_t o = 0; for (size_t i = 1; i < raws.size(); i++) if (raws[i].ok < raws[o].ok || (raws[i].ok == raws[o].ok && raws[i].up < raws[o].up)) o = i; raws.erase(raws.begin() + o); }
  RawItem r; r.up = millis() / 1000; r.f = f; r.ok = ok; r.n = 1; raws.push_back(r);
}

// ───────── zadanie radiowe: jedyne miejsce, które dotyka pieca i SX1278 ─────────
static void apply() {
  Config c = cfgGet();
  HeaterCfg h; h.proto = (Proto)c.proto; h.addr = c.addr; h.minStartV = c.minStartV; h.lowV = c.lowV; h.maxRunMin = c.maxRun;
  heater.configure(h);
  radio.setPower(c.dbm); radio.setProto((Proto)c.proto); radio.setFreq(c.freq, c.freq);
}
static void takeSnap() {
  Lock l;
  snap.st = heater.status(); snap.paired = heater.paired(); snap.link = heater.linkOk(); snap.busy = heater.busy(); snap.cooldown = heater.waitingCooldown();
  snap.goal = heater.powerGoal(); snap.remain = heater.remainingMs(); snap.run = heater.runMin(); snap.err = heater.lastError(); snap.radio = radio.stats; snap.takenAt = millis();
}
static void doPair(const Cmd& c, bool tuneOnly) {
  pairCancel = false; pairPick = 0;
  { Lock l; snap.pair = PairSnap(); snap.pair.active = true; }
  Pairing p(radio);
  p.cancelled = [] { return (bool)pairCancel; };
  p.picked = [] { return (uint32_t)pairPick; };
  p.onCandidates = [](const std::vector<Candidate>& v) { Lock l; snap.pair.list = v; };
  p.onProgress = [](int pct, int st) { esp_task_wdt_reset(); Lock l; snap.pair.pct = pct; snap.pair.stage = st; snap.radio = radio.stats; };
  Config k = cfgGet();
  PairResult r;
  Proto proto = tuneOnly ? (Proto)k.proto : (Proto)c.u;
  logAdd(tuneOnly ? tr("Strojenie częstotliwości", "Tuning the frequency") : proto == PROTO_V1 ? tr("Uczenie sterownika nowego pilota V1", "Teaching the controller a new V1 remote") : tr("Szukanie pieca", "Searching for the heater"));
  if (proto == PROTO_V1) r = p.runV1(0x01010101 | (esp_random() & 0x00FEFEFE), 433920000);
  else if (tuneOnly) { radio.setProto(PROTO_V2); r = p.tuneV2(k.addr, k.freq); if (!r.verified) r.ok = false; }
  else {
#ifdef SIM_BOARD
    radio.pairing = true;
#endif
    r = p.runAuto(120000);
#ifdef SIM_BOARD
    radio.pairing = false;
#endif
  }
  if (pairCancel) { r = PairResult(); logAdd(tr("Przerwano", "Cancelled")); }
  if (r.ok) {
    { Lock l; cfg.proto = r.proto; cfg.addr = r.addr; cfg.freq = r.freq; cfgSave(); }
    char b[96]; snprintf(b, sizeof b, tr("Piec V%d %08lX, %.3f MHz, %s", "Heater V%d %08lX, %.3f MHz, %s"), (int)r.proto, (unsigned long)r.addr, r.freq / 1e6, r.verified ? tr("łączność potwierdzona", "connection confirmed") : tr("bez potwierdzenia łączności", "connection not confirmed"));
    logAdd(b);
  } else if (!pairCancel) logAdd(tuneOnly ? tr("Piec nie odpowiedział podczas strojenia", "Heater did not respond during tuning") : tr("Nie znaleziono pieca", "Heater not found"));
  apply();
  Lock l; snap.pair.active = false; snap.pair.done = true; snap.pair.ok = r.ok; snap.pair.verified = r.verified; snap.pair.addr = r.addr; snap.pair.freq = r.freq; snap.pair.replies = r.replies;
}
static void handle(const Cmd& c) {
  switch (c.t) {
    case C_ON: heater.requestOn(c.u, c.b); break;
    case C_OFF: heater.requestOff(); break;
    case C_MODE: heater.requestMode(c.b); break;
    case C_TEMP: heater.requestTemp((int)lroundf(c.v)); break;
    case C_PUMP: heater.requestPump(c.v); break;
    case C_RUN: heater.setRunMinutes(c.u); break;
    case C_PAIR: doPair(c, false); break;
    case C_TUNE: if (heater.paired() && cfgGet().proto == PROTO_V2) doPair(c, true); break;
    case C_APPLY: apply(); break;
    case C_CLEAR_ERR: heater.clearError(); { Lock l; snap.pair.done = false; } break;
    default: break;
  }
}
static int64_t stopEpoch = 0; static bool stopPending = false;
static void saveRun(uint32_t m) {
  stopEpoch = m && timeOk() ? time(nullptr) + (int64_t)m * 60 : 0;
  stopPending = m && !timeOk();
  prefs.putUInt("runMin", m); prefs.putLong64("stopAt", stopEpoch);
}
static void rfTask(void*) {
  esp_task_wdt_add(nullptr);
  Config c = cfgGet();
  radio.onRaw = onRaw;
  if (!radio.begin(c.dbm)) logAdd(tr("Radio SX1278 nie odpowiada, kod ", "SX1278 radio not responding, code ") + String(radio.stats.code));
  heater.onEvent = [](const std::string& s) { logAdd(s.c_str()); };
  heater.onRunChange = saveRun;
  apply();
  // Rozruch pieca potrafi przysiąść napięciem i zresetować płytkę, dlatego wyłącznik czasowy przeżywa restart.
  uint32_t rm = prefs.getUInt("runMin", 0); int64_t se = prefs.getLong64("stopAt", 0);
  bool resolve = rm && se;
  if (rm) { heater.restoreRun(rm * 60000UL, rm); logAdd(tr("Po restarcie przywrócono wyłącznik czasowy", "Shut-off timer restored after restart")); }
  uint32_t radioRetry = millis();
  for (;;) {
    esp_task_wdt_reset();
    if (otaActive) { vTaskDelay(100); continue; }
    if (!radio.stats.ok && millis() - radioRetry > 10000) { radioRetry = millis(); if (radio.begin(cfgGet().dbm)) { apply(); logAdd(tr("Radio działa", "Radio is working")); } }
    if (resolve && timeOk()) { resolve = false; int64_t left = se - time(nullptr); if (heater.remainingMs() && heater.runMin() == rm) heater.restoreRun(left > 0 ? (uint32_t)(left * 1000) : 1, rm); }
    if (stopPending && timeOk() && heater.remainingMs()) { stopPending = false; prefs.putLong64("stopAt", time(nullptr) + heater.remainingMs() / 1000); }
    Cmd cmd;
    while (xQueueReceive(q, &cmd, 0) == pdTRUE) handle(cmd);
    heater.viewerActive = lastViewer && (int32_t)(millis() - lastViewer) < 15000;
    Frame f;
    if (radio.receive(f, 40)) heater.onFrame(f);
    if (radio.stats.ok) heater.tick();
    takeSnap();
  }
}

// ───────── timery i historia ─────────
static void timersTick() {
  static uint32_t last = 0;
  if (millis() - last < 1000 || !timeOk()) return;
  last = millis();
  time_t t = time(nullptr); tm lt; localtime_r(&t, &lt);
  Timer hit; int i;
  {
    Lock l;
    i = dueTimer(timers, MAX_TIMERS, (lt.tm_wday + 6) % 7, lt.tm_hour * 60 + lt.tm_min, (lt.tm_year * 366) + lt.tm_yday, lastKey);
    if (i < 0) return;
    hit = timers[i];
    if (!hit.days) { timers[i].en = false; timersSave(); }
  }
  Snap s = snapGet();
  if (s.link && Heater::isOn(s.st.state)) { logAdd("Timer " + String(i + 1) + tr(": piec już grzeje, pomijam", ": heater already on, skipping")); return; }
  logAdd("Timer " + String(i + 1) + tr(": włączam", ": turning on"));
  Cmd c{C_ON}; c.u = hit.run; c.b = true; post(c);
  if (hit.mode == 1) { Cmd m{C_TEMP}; m.v = hit.value; post(m); }
  if (hit.mode == 2) { Cmd m{C_PUMP}; m.v = hit.value; post(m); }
}
static void histTick() {
  static uint32_t last = 0;
  if (last && millis() - last < 60000) return;
  Snap s = snapGet();
  if (!s.link) return;
  last = millis();
  Lock l;
  hist[histPos] = {(int8_t)s.st.ambient, (uint8_t)constrain(s.st.caseT, 0, 255), (uint16_t)(s.st.volt * 10 + .5f), s.st.state};
  histPos = (histPos + 1) % HIST_N; if (histN < HIST_N) histN++;
}

void requestReboot() { rebootAt = millis() + 800; if (!rebootAt) rebootAt = 1; }
void factoryReset() { prefs.clear(); requestReboot(); }

void appBegin() {
  mtx = xSemaphoreCreateRecursiveMutex();
  q = xQueueCreate(16, sizeof(Cmd));
  prefs.begin("webasto", false);
  cfgLoad(); timersLoad();
  if (strlen(cfg.apPass) < 8) { snprintf(cfg.apPass, sizeof cfg.apPass, "%08lu", (unsigned long)(esp_random() % 100000000UL)); cfgSave(); }
  setenv("TZ", cfg.tz, 1); tzset();
  sntp_set_time_sync_notification_cb([](timeval*) { ntpDone = true; });
  logAdd("Webasto Pilot " FW_VERSION);
  xTaskCreatePinnedToCore(rfTask, "rf", 8192, nullptr, 3, nullptr, 1);
}
void appLoop() {
  timersTick(); histTick();
  if (rebootAt && (int32_t)(millis() - rebootAt) > 0) ESP.restart();
}
