#include "app.h"
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <WiFi.h>

static DNSServer dns;
static WiFiClient sock;
static PubSubClient mqtt(sock);
static SemaphoreHandle_t im;
static NetInfo info;
static volatile bool wantReconnect = false;
static bool apOn = false, dnsOn = false, scanning = false, connecting = false, wasSta = false;
static uint32_t tScan = 0, tConn = 0, tStaUp = 0, tryFrom = 0;
static int tried = 0;   // maska sieci już sprawdzonych w tym podejściu

static bool haveNets(const Config& c) { for (auto& n : c.nets) if (n.ssid[0]) return true; return false; }

static void apStart(const Config& c) {
  if (apOn) return;
  WiFi.mode(haveNets(c) ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAP("Webasto-Pilot", c.apPass);
  dns.start(53, "*", WiFi.softAPIP()); dnsOn = true; apOn = true;
  logAdd(String(tr("Sieć własna Webasto-Pilot, adres ", "Own network Webasto-Pilot, address ")) + WiFi.softAPIP().toString());
}
static void apStop() {
  if (!apOn) return;
  dns.stop(); dnsOn = false; WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); apOn = false;
}
void netBegin() {
  im = xSemaphoreCreateMutex();
#ifdef SIM_BOARD
  Network.begin(); return;
#endif
  Config c = cfgGet();
  WiFi.persistent(false);
  WiFi.setHostname(c.host);
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_STA);
  if (!haveNets(c) || c.apAlways) apStart(c);
  configTzTime(c.tz, "pl.pool.ntp.org", "time.google.com");
}
void netReconnect() { wantReconnect = true; }
NetInfo netInfo() { xSemaphoreTake(im, portMAX_DELAY); NetInfo i = info; xSemaphoreGive(im); return i; }

static void wifiLoop() {
  Config c = cfgGet();
  uint32_t n = millis();
  if (wantReconnect) { wantReconnect = false; WiFi.disconnect(); connecting = scanning = false; WiFi.scanDelete(); tScan = 0; tried = 0; tryFrom = n; wasSta = false; if (c.apAlways) apStart(c); }
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !wasSta) {
    wasSta = true; connecting = false; tStaUp = n; tried = 0;
    MDNS.end(); if (MDNS.begin(c.host)) MDNS.addService("http", "tcp", 80);
    logAdd("WiFi " + WiFi.SSID() + tr(", adres ", ", address ") + WiFi.localIP().toString());
  }
  if (!up && wasSta) { wasSta = false; tryFrom = n; tScan = 0; tried = 0; logAdd(tr("Utracono WiFi", "WiFi lost")); }
  // po połączeniu trzymamy własną sieć jeszcze chwilę, żeby telefon zdążył zobaczyć nowy adres
  if (up && apOn && !c.apAlways && n - tStaUp > 180000) apStop();
  if (!up && !apOn && n - tryFrom > 30000) apStart(c);

  if (!up && haveNets(c)) {
    if (connecting) { if (n - tConn > 15000) { connecting = false; WiFi.disconnect(); tScan = 0; } }
    else if (scanning) {
      int r = WiFi.scanComplete();
      if (r >= 0) {
        int best = -1, net = -1;
        for (int i = 0; i < r; i++) for (int k = 0; k < 3; k++)
          if (c.nets[k].ssid[0] && !(tried & (1 << k)) && WiFi.SSID(i) == c.nets[k].ssid && (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best))) { best = i; net = k; }
        if (net >= 0) { tried |= 1 << net; WiFi.begin(c.nets[net].ssid, c.nets[net].pass); connecting = true; tConn = n; }
        else tried = 0;
        WiFi.scanDelete(); scanning = false; tScan = n;
      } else if (r == WIFI_SCAN_FAILED) { scanning = false; tScan = n; }
    } else {
      // skanowanie zrywa łączność z własną siecią, więc nie robimy tego, gdy ktoś jest podłączony
      bool guest = apOn && WiFi.softAPgetStationNum() > 0;
      if ((!tScan || n - tScan > (apOn ? 60000 : 5000)) && (!guest || !tScan)) { WiFi.scanNetworks(true); scanning = true; if (!tScan) tScan = n; }
    }
  }
  if (dnsOn) dns.processNextRequest();
  static uint32_t ti = 0;
  if (n - ti > 1000) {
    ti = n; NetInfo i; i.sta = up; i.ap = apOn;
    if (up) { i.ip = WiFi.localIP().toString(); i.ssid = WiFi.SSID(); i.rssi = WiFi.RSSI(); }
    if (apOn) i.apIp = WiFi.softAPIP().toString();
    xSemaphoreTake(im, portMAX_DELAY); info = i; xSemaphoreGive(im);
  }
}

// ───────── MQTT + Home Assistant ─────────
static uint32_t mqTry = 0, mqSub = 0, mqPub = 0; static bool mqDisc = false; static volatile int mqSt = 0;
static String lastPub;
int mqttState() { return mqSt; }

static void onMsg(char* topic, uint8_t* p, unsigned int n) {
  // komenda zapisana w brokerze jako "retained" odpalałaby piec po każdym połączeniu
  if (millis() - mqSub < 2500) { logAdd(tr("MQTT: pominięto starą komendę", "MQTT: old command skipped")); return; }
  String t(topic), v; for (unsigned i = 0; i < n && i < 32; i++) v += (char)p[i];
  v.trim(); String u = v; u.toUpperCase();
  int s = t.lastIndexOf('/'); String k = t.substring(s + 1);
  if (k == "power") { if (u == "ON") { Cmd c{C_ON}; c.u = 0; post(c); logAdd(tr("MQTT: włącz", "MQTT: turn on")); } else if (u == "OFF") { post({C_OFF}); logAdd(tr("MQTT: wyłącz", "MQTT: turn off")); } }
  else if (k == "run") { long m = v.toInt(); if (m > 0 && m <= 1440) { Cmd c{C_ON}; c.u = m; post(c); logAdd(String(tr("MQTT: włącz na ", "MQTT: turn on for ")) + String(m) + " min"); } }
  else if (k == "mode") { Cmd c{C_MODE}; if (u == "AUTO") c.b = true; else if (u != "MANUAL") return; post(c); }
  else if (k == "temp") { float x = v.toFloat(); if (x >= 8 && x <= 36) { Cmd c{C_TEMP}; c.v = x; post(c); } }
  else if (k == "pump") { float x = v.toFloat(); if (x >= .8f && x <= 7) { Cmd c{C_PUMP}; c.v = x; post(c); } }
}
static void disc(const Config& c, const char* comp, const char* id, const char* name, std::function<void(JsonDocument&)> f) {
  JsonDocument j; String base = c.mqttTopic, uid = String(c.host) + "_" + id;
  j["name"] = name; j["uniq_id"] = uid; j["avty_t"] = base + "/online"; j["dev"]["ids"][0] = c.host; j["dev"]["name"] = "Webasto"; j["dev"]["mf"] = "Webasto Pilot"; j["dev"]["sw"] = FW_VERSION;
  f(j); String s; serializeJson(j, s);
  mqtt.publish((String("homeassistant/") + comp + "/" + uid + "/config").c_str(), s.c_str(), true);
}
static void discovery(const Config& c) {
  String b = c.mqttTopic, st = b + "/state";
  disc(c, "switch", "power", tr("Ogrzewanie", "Heating"), [&](JsonDocument& j) { j["cmd_t"] = b + "/set/power"; j["stat_t"] = st; j["val_tpl"] = "{{ value_json.on }}"; j["ic"] = "mdi:fire"; });
  disc(c, "select", "mode", tr("Tryb", "Mode"), [&](JsonDocument& j) { j["cmd_t"] = b + "/set/mode"; j["stat_t"] = st; j["val_tpl"] = "{{ value_json.mode }}"; j["options"][0] = "auto"; j["options"][1] = "manual"; });
  disc(c, "number", "temp", tr("Temperatura zadana", "Set temperature"), [&](JsonDocument& j) { j["cmd_t"] = b + "/set/temp"; j["stat_t"] = st; j["val_tpl"] = "{{ value_json.setpoint }}"; j["min"] = 8; j["max"] = 36; j["unit_of_meas"] = "°C"; });
  auto sens = [&](const char* id, const char* n, const char* unit, const char* cls) { disc(c, "sensor", id, n, [&](JsonDocument& j) { j["stat_t"] = st; j["val_tpl"] = String("{{ value_json.") + id + " }}"; if (unit) j["unit_of_meas"] = unit; if (cls) j["dev_cla"] = cls; }); };
  sens("status", tr("Stan", "State"), nullptr, nullptr); sens("ambient", tr("Temperatura otoczenia", "Ambient temperature"), "°C", "temperature"); sens("case", tr("Temperatura wymiennika", "Heat exchanger temperature"), "°C", "temperature");
  sens("voltage", tr("Napięcie", "Voltage"), "V", "voltage"); sens("pump", tr("Pompa", "Pump"), "Hz", "frequency"); sens("remaining", tr("Pozostały czas", "Time left"), "min", "duration"); sens("error", tr("Błąd", "Fault"), nullptr, nullptr);
}
static void mqttLoop() {
  Config c = cfgGet();
  if (!c.mqttOn || !c.mqttHost[0]) { if (mqtt.connected()) mqtt.disconnect(); mqSt = 0; return; }
  if (!info.sta) { mqSt = 1; return; }
  uint32_t n = millis();
  if (!mqtt.connected()) {
    mqSt = 1; if (mqTry && n - mqTry < 15000) return;
    mqTry = n; mqDisc = false; lastPub = "";
    static char host[65]; strlcpy(host, c.mqttHost, sizeof host);
    sock.setTimeout(3000); mqtt.setServer(host, c.mqttPort); mqtt.setCallback(onMsg); mqtt.setBufferSize(1024); mqtt.setSocketTimeout(4);
    String will = String(c.mqttTopic) + "/online";
    if (!mqtt.connect(c.host, c.mqttUser[0] ? c.mqttUser : nullptr, c.mqttUser[0] ? c.mqttPass : nullptr, will.c_str(), 1, true, "offline")) return;
    mqSub = millis(); mqtt.subscribe((String(c.mqttTopic) + "/set/+").c_str()); logAdd(tr("MQTT połączony", "MQTT connected"));
  }
  mqSt = 2;
  static uint8_t discLang = 0;
  if (discLang != c.lang) { discLang = c.lang; mqDisc = false; }   // nowe nazwy w Home Assistant
  if (!mqDisc && c.ha) discovery(c);
  mqDisc = true;
  mqtt.loop();
  if (n - mqPub < 2000) return;
  Snap s = snapGet(); JsonDocument j;
  static bool avail = false; bool av = s.link;
  if (av != avail || lastPub == "") { avail = av; mqtt.publish((String(c.mqttTopic) + "/online").c_str(), av ? "online" : "offline", true); }
  if (av) {
    j["on"] = Heater::isOn(s.st.state) ? "ON" : "OFF"; j["status"] = stateLabel(s.st.state); j["state"] = stateName(s.st.state); j["mode"] = s.st.autoMode ? "auto" : "manual"; j["setpoint"] = s.st.setpoint;
    j["ambient"] = s.st.ambient; j["case"] = s.st.caseT; j["voltage"] = roundf(s.st.volt * 10) / 10; j["pump"] = roundf(s.st.pump * 10) / 10;
    j["remaining"] = (s.remain + 59999) / 60000; j["error"] = isFault(s.st.error) ? errorLabel(s.st.error) : tr("brak", "none");
  }
  String o; serializeJson(j, o);
  static uint32_t full = 0;
  if (av && (o != lastPub || n - full > 60000)) { mqtt.publish((String(c.mqttTopic) + "/state").c_str(), o.c_str(), true); lastPub = o; full = n; }
  mqPub = n;
}
#ifdef SIM_BOARD
void netLoop() {}
#else
void netLoop() { if (otaActive) return; wifiLoop(); mqttLoop(); }
#endif
