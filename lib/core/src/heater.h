// Sterowanie piecem w pętli zamkniętej: każda komenda jest sprawdzana w odebranym statusie.
#pragma once
#include <functional>
#include <string>
#include "radio_if.h"

struct Status {
  uint8_t state = ST_UNKNOWN;
  uint8_t error = 0;
  float volt = 0;
  int ambient = 0;
  int caseT = 0;
  int setpoint = 0;
  bool autoMode = false;
  float pump = 0;     // Hz (V2) albo stopień 1..6 (V1)
  int rssi = 0;
  uint32_t ms = 0;    // ostatni status
  uint32_t cfgMs = 0; // ostatni status z trybem i nastawą
  bool valid = false, cfgValid = false, ambientValid = false, caseValid = false, voltValid = false;
};

struct HeaterCfg {
  Proto proto = PROTO_V2;
  uint32_t addr = 0;
  float minStartV = 0;      // 0 = nie sprawdzaj
  float lowV = 0;           // 0 = wyłączone
  uint32_t maxRunMin = 0;   // 0 = bez limitu
};

class Heater {
 public:
  explicit Heater(IRadio& r) : _r(r) {}
  std::function<void(const std::string&)> onEvent;
  std::function<void(uint32_t runMin)> onRunChange;  // do zapisania w pamięci trwałej

  void configure(const HeaterCfg& c);
  void onFrame(const Frame& f);
  void tick();

  void requestOn(uint32_t runMin, bool checkVolt);
  void requestOff(const char* why = nullptr);
  void requestMode(bool autoMode);
  void requestTemp(int c);
  void requestPump(float v);
  void setRunMinutes(uint32_t m);        // zmiana czasu w trakcie grzania, 0 = bez limitu
  void restoreRun(uint32_t remainingMs, uint32_t runMin);  // po restarcie sterownika

  static bool isOn(uint8_t s) { return s >= ST_STARTUP && s <= ST_RUNNING; }
  static bool isStopping(uint8_t s) { return s >= ST_SHUTDOWN && s <= ST_COOLING; }

  const Status& status() const { return _st; }
  bool linkOk() const;
  bool paired() const { return _c.addr != 0; }
  bool busy() const { return _pw.on || _md.on || _tp.on || _pp.on; }
  bool waitingCooldown() const { return _pw.on && _pw.target > 0 && _st.valid && isStopping(_st.state); }
  int powerGoal() const { return _pw.on ? (_pw.target > 0 ? 1 : 0) : -1; }
  uint32_t remainingMs() const;           // 0 = brak wyłącznika czasowego
  uint32_t runMin() const { return _runMin; }
  const std::string& lastError() const { return _lastErr; }
  void clearError() { _lastErr.clear(); }
  bool viewerActive = false;               // ktoś patrzy w panel => częstsze odpytywanie

 private:
  struct Goal { bool on = false; float target = 0; int tries = 0; int stuck = 0; uint32_t since = 0; float seen = 0; bool hasSeen = false; };
  IRadio& _r;
  HeaterCfg _c;
  Status _st;
  Goal _pw, _md, _tp, _pp;
  bool _checkVolt = false;
  uint32_t _pendRun = 0;
  uint8_t _seq = 0;
  bool _page = false;
  uint32_t _lastPoll = 0, _lastAct = 0;
  bool _polled = false, _acted = false;
  uint32_t _settle = 0;
  int _fresh = 0, _freshCfg = 0;           // statusy odebrane po ustaniu ostatniej komendy
  uint32_t _stopAt = 0; bool _hasStop = false; uint32_t _runMin = 0;
  bool _wasOn = false; uint32_t _onSince = 0;
  uint32_t _lowSince = 0; bool _low = false;
  float _pumpStep = 0;
  std::string _lastErr;

  void ev(const std::string& s) { if (onEvent) onEvent(s); }
  void fail(Goal& g, const std::string& s);
  void start(Goal& g, float target);
  void acted(uint32_t settle);
  void sendV2(uint8_t cmd);
  void sendStep(bool up);
  void poll();
  bool goals();
  bool powerGoalStep();
  bool cfgGoalStep();
  void supervise();
  void decodeV2(const Frame& f, const V2Info& i);
  void decodeV1(const Frame& f);
};
