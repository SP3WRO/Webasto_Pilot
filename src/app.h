#pragma once
#include <Arduino.h>
#include <string>
#include <vector>
#include "heater.h"
#include "pairing.h"
#include "timers.h"
#include "radio.h"

#define FW_VERSION "1.3.0"

struct Net { char ssid[33] = ""; char pass[65] = ""; };
struct Config {
  Net nets[3];
  bool apAlways = false;
  char apPass[17] = "";
  char host[25] = "webasto";
  char admin[33] = "";
  uint8_t proto = PROTO_V2;
  uint32_t addr = 0;
  uint32_t freq = 433937000;
  int8_t dbm = 10;
  float minStartV = 0, lowV = 0;
  uint16_t maxRun = 0;
  bool mqttOn = false; char mqttHost[65] = ""; uint16_t mqttPort = 1883;
  char mqttUser[33] = "", mqttPass[65] = "", mqttTopic[33] = "webasto"; bool ha = true;
  uint8_t lang = 0; bool langSet = false;   // langSet = false: język wybierze pierwsza przeglądarka
  char tz[48] = "CET-1CEST,M3.5.0,M10.5.0/3";
};

enum CmdType : uint8_t { C_ON, C_OFF, C_MODE, C_TEMP, C_PUMP, C_RUN, C_PAIR, C_TUNE, C_APPLY, C_CLEAR_ERR };
struct Cmd { CmdType t; float v = 0; uint32_t u = 0; bool b = false; };

struct PairSnap { bool active = false, done = false, ok = false, verified = false; int stage = 0, pct = 0, replies = 0; uint32_t addr = 0, freq = 0; std::vector<Candidate> list; };
struct Snap {
  Status st; bool paired = false, link = false, busy = false, cooldown = false; int goal = -1;
  uint32_t remain = 0, run = 0, takenAt = 0; std::string err; RadioStats radio; PairSnap pair;
};

struct LogItem { time_t t = 0; uint32_t up = 0; String s; };
struct RawItem { uint32_t up = 0; Frame f; bool ok = false; uint32_t n = 0; };
struct Hist { int8_t amb; uint8_t cas; uint16_t dv; uint8_t st; };   // próbka co minutę
constexpr int HIST_N = 720;

// app.cpp
extern volatile bool otaActive;
extern volatile uint32_t lastViewer;
Config cfgGet();
void cfgSet(const Config& c);
void timersGet(Timer out[MAX_TIMERS]);
void timersSet(const Timer in[MAX_TIMERS]);
Snap snapGet();
bool post(const Cmd& c);
void pairAbort();
void pairChoose(uint32_t addr);
void logAdd(const String& s);
std::vector<LogItem> logGet();
std::vector<RawItem> rawGet();
std::vector<Hist> histGet();
bool timeOk();
void timeFromBrowser(time_t t);
void requestReboot();
void factoryReset();
void appBegin();
void appLoop();

// net.cpp
struct NetInfo { bool sta = false, ap = false; String ip, apIp, ssid; int rssi = 0; };
void netBegin();
void netLoop();
void netReconnect();
NetInfo netInfo();
int mqttState();  // 0 wyłączone, 1 łączenie, 2 połączone
// web.cpp
void webBegin();
// oled.cpp
void oledBegin();
void oledLoop();
