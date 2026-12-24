#include "heater.h"
#include <math.h>
#include <stdio.h>

static bool reached(uint32_t now, uint32_t t) { return (int32_t)(now - t) >= 0; }

static std::string num(float v, int dec) { char b[16]; snprintf(b, sizeof b, "%.*f", dec, v); return b; }

void Heater::configure(const HeaterCfg& c) {
  bool changed = c.addr != _c.addr || c.proto != _c.proto;
  _c = c;
  if (changed) {
    _st = Status(); _pw = _md = _tp = _pp = Goal();
    _wasOn = false; _hasStop = false; _runMin = 0; _pumpStep = 0; _acted = _polled = false;
  }
}

bool Heater::linkOk() const {
  // przy rzadkim odpytywaniu (20 s) dajemy szansę na dwa zgubione cykle
  return _st.valid && (uint32_t)(_r.now() - _st.ms) < 50000;
}

uint32_t Heater::remainingMs() const {
  if (!_hasStop) return 0;
  uint32_t n = _r.now();
  return reached(n, _stopAt) ? 1 : _stopAt - n;
}

// ───────────── żądania użytkownika ─────────────
void Heater::start(Goal& g, float t) { g = Goal(); g.on = true; g.target = t; g.since = _r.now(); }

void Heater::requestOn(uint32_t runMin, bool checkVolt) {
  if (!paired()) return;
  _lastErr.clear();
  _checkVolt = checkVolt; _pendRun = runMin;
  start(_pw, 1);
}
void Heater::requestOff(const char* why) {
  if (!paired()) return;
  if (why) ev(why);
  _lastErr.clear();
  _md = _tp = _pp = Goal();
  start(_pw, 0);
}
void Heater::requestMode(bool a) { if (!paired()) return; _lastErr.clear(); _tp = _pp = Goal(); start(_md, a); }
void Heater::requestTemp(int c) {
  if (!paired()) return;
  _lastErr.clear(); _pp = Goal(); start(_md, 1); start(_tp, c < 8 ? 8 : c > 36 ? 36 : c);
}
void Heater::requestPump(float v) {
  if (!paired()) return;
  _lastErr.clear(); _tp = Goal(); start(_md, 0);
  float lo = _c.proto == PROTO_V1 ? 1 : 0.8f, hi = _c.proto == PROTO_V1 ? 6 : 7.0f;
  start(_pp, v < lo ? lo : v > hi ? hi : v);
}
void Heater::setRunMinutes(uint32_t m) {
  _runMin = m; _hasStop = m > 0;
  if (m) _stopAt = _r.now() + m * 60000UL;
  if (onRunChange) onRunChange(m);
}
void Heater::restoreRun(uint32_t rem, uint32_t runMin) {
  _runMin = runMin; _hasStop = true; _stopAt = _r.now() + (rem ? rem : 1);
}

// ───────────── nadawanie ─────────────
void Heater::sendV2(uint8_t cmd) {
  uint8_t f[V2_TX_LEN];
  v2Build(cmd, _c.addr, _seq++, f);
  _r.send(f, sizeof f, 10);
}
void Heater::sendStep(bool up) {
  if (_c.proto == PROTO_V2) { sendV2(up ? CMD_UP : CMD_DOWN); return; }
  uint8_t f[V1_LEN];
  v1Build(_c.addr, 0x2B, 0xA9, up ? 0x00 : 0x80, 0, f);
  _r.send(f, sizeof f, 1);
}
void Heater::acted(uint32_t settle) {
  _acted = true; _lastAct = _r.now(); _settle = settle; _fresh = _freshCfg = 0;
  _lastPoll = _lastAct;
}
void Heater::poll() {
  if (_c.proto == PROTO_V2) sendV2(CMD_WAKEUP);
  else {  // V1 pokazuje jedną wartość naraz: podczas grzania na zmianę pytamy i przełączamy stronę
    uint8_t f[V1_LEN];
    bool turn = _page && _st.valid && isOn(_st.state);
    if (turn) v1Build(_c.addr, 0x2B, 0xAA, 0x80, 0, f); else v1Build(_c.addr, 0x29, 0, 0, 0, f);
    _page = !turn;
    _r.send(f, sizeof f, 1);
  }
  _polled = true; _lastPoll = _r.now();
}

// ───────────── odbiór ─────────────
void Heater::onFrame(const Frame& f) {
  if (!paired()) return;
  if (_c.proto == PROTO_V2) {
    V2Info i;
    if (v2Check(f.d, f.len, i) && i.isStatus && i.addr == _c.addr) decodeV2(f, i);
  } else if (f.len >= V1_LEN && v1Id(f.d) == _c.addr) decodeV1(f);
}

void Heater::decodeV2(const Frame& f, const V2Info&) {
  const uint8_t* d = f.d;
  uint32_t n = _r.now();
  uint8_t prevErr = _st.error, prevState = _st.state;
  bool first = !_st.valid;
  _st.state = d[6] <= ST_COOLING ? d[6] : ST_UNKNOWN;
  _st.error = d[7];
  _st.volt = ((d[8] << 8) | d[9]) / 10.0f;
  _st.ambient = (int8_t)d[10];
  _st.caseT = d[12];
  _st.setpoint = (int8_t)d[13];
  _st.autoMode = d[14] == 0x32;
  _st.pump = d[15] / 10.0f;
  _st.rssi = f.rssi;
  _st.ms = _st.cfgMs = n;
  _st.valid = _st.cfgValid = _st.ambientValid = _st.caseValid = _st.voltValid = true;
  if (!_acted || n - _lastAct > _settle) { _fresh++; _freshCfg++; }
  if (first || prevState != _st.state) ev(std::string(tr("Stan: ", "State: ")) + stateLabel(_st.state));
  if (prevErr != _st.error && isFault(_st.error)) ev(std::string(tr("Błąd pieca: ", "Heater fault: ")) + errorLabel(_st.error) + tr(" (kod ", " (code ") + num(_st.error, 0) + ")");
}

void Heater::decodeV1(const Frame& f) {
  uint8_t cmd = f.d[5], sub = f.d[6], a = f.d[7], b = f.d[8];
  uint32_t n = _r.now();
  uint8_t prevErr = _st.error, prevState = _st.state;
  bool first = !_st.valid;
  uint8_t st = _st.state, err = 0;
  bool cfg = false;
  // Dane są przesunięte o jeden bit względem bajtów, stąd składanie wartości z dwóch sąsiednich.
  int val = a * 2 + (b >> 7);
  int amb = ((b & 0x7F) << 1 | f.d[9] >> 7) - 30;   // sprawdzone z prawdziwym pilotem: 38 to 8°C
  bool hasAmb = (cmd == 0x32 && sub == 0x20) || (cmd == 0x31 && (sub == 0x00 || sub == 0x20 || sub == 0x60));
  if (cmd == 0x32 && sub == 0x20) {
    st = ST_RUNNING; _st.volt = val; _st.voltValid = true;
  } else if (cmd == 0x31 && sub == 0x60) {
    st = ST_COOLING; err = a == 0x64 ? 0x09 : 0;
  } else if (cmd == 0x31 && sub == 0x00) {
    st = ST_OFF;
    err = a == 0x61 ? 0x05 : a == 0x62 ? 0x04 : a == 0x63 ? 0x0A : 0;
    if (val >= 6 && val <= 36) { _st.volt = val; _st.voltValid = true; }   // w spoczynku podaje napięcie
  } else if (cmd == 0x31 && sub == 0x20) {
    st = ST_RUNNING; cfg = true;
    int level = a * 2 + (b >> 7);          // 00/90→1, 01/10→2 … 03/10→6
    if (a <= 3) { _st.autoMode = false; if (level >= 1 && level <= 6) _st.pump = level; }
    else { _st.autoMode = true; _st.setpoint = (a - 32) * 2 + (b >> 7); }
  } else if (cmd == 0x31 && sub == 0xA0) {
    _st.caseT = val; _st.caseValid = true; err = _st.error;
  } else if (cmd == 0x31) {                // inny niezerowy stan: piec coś robi, ale fazy nie znamy
    if (!isOn(st)) st = ST_STARTUP;
  } else return;                           // nieznana ramka (np. nasza własna komenda z oryginalnego pilota)
  if (hasAmb && amb > -30 && amb <= 70) { _st.ambient = amb; _st.ambientValid = true; }
  _st.state = st; _st.error = err; _st.rssi = f.rssi; _st.ms = n; _st.valid = st != ST_UNKNOWN;
  if (cfg) { _st.cfgMs = n; _st.cfgValid = true; }
  if (!_acted || n - _lastAct > _settle) { _fresh++; if (cfg) _freshCfg++; }
  if (first || prevState != _st.state) ev(std::string(tr("Stan: ", "State: ")) + stateLabel(_st.state));
  if (prevErr != err && isFault(err)) ev(std::string(tr("Błąd pieca: ", "Heater fault: ")) + errorLabel(err));
}

// ───────────── pętla główna ─────────────
void Heater::tick() {
  if (!paired()) return;
  supervise();
  if (goals()) return;
  uint32_t every;
  bool v1 = _c.proto == PROTO_V1;
  if (busy()) every = v1 ? 700 : 1200;
  else if (viewerActive || (_st.valid && _st.state != ST_OFF)) every = v1 ? 1500 : 4000;
  else every = 20000;
  if (!_polled || _r.now() - _lastPoll >= every) poll();
}

void Heater::supervise() {
  uint32_t n = _r.now();
  if (!_st.valid) return;
  bool on = isOn(_st.state);
  if (on && !_wasOn) _onSince = n;
  if (!on && !_pw.on && _st.state != ST_UNKNOWN) {    // zgaszony (przez nas, pilotem albo z powodu błędu)
    if (_hasStop || _runMin) { _hasStop = false; _runMin = 0; if (onRunChange) onRunChange(0); }
  }
  if (_st.state != ST_UNKNOWN) _wasOn = on;
  if (!on || (_pw.on && _pw.target == 0)) { _low = false; return; }

  if (_hasStop && reached(n, _stopAt)) {
    _stopAt = n + 60000;                              // gdyby się nie udało, ponowimy za minutę
    requestOff(tr("Koniec ustawionego czasu, wyłączam", "Set time is over, turning off"));
    return;
  }
  if (_c.maxRunMin && n - _onSince >= _c.maxRunMin * 60000UL) {
    _onSince = n - _c.maxRunMin * 60000UL + 60000;
    requestOff(tr("Limit czasu pracy, wyłączam", "Run time limit reached, turning off"));
    return;
  }
  if (_c.lowV > 0 && _st.voltValid && _st.state == ST_RUNNING && _st.volt < _c.lowV) {
    if (!_low) { _low = true; _lowSince = n; }
    else if (n - _lowSince > 60000) { _low = false; requestOff(tr("Niskie napięcie akumulatora, wyłączam", "Low battery voltage, turning off")); }
  } else _low = false;
}

void Heater::fail(Goal& g, const std::string& s) { g = Goal(); _lastErr = s; ev(s); }

bool Heater::goals() {
  if (_pw.on) return powerGoalStep();
  if (_md.on || _tp.on || _pp.on) return cfgGoalStep();
  return false;
}

// POWER w V2 to przełącznik, więc wysyłamy go tylko znając aktualny stan,
// a ponawiamy dopiero gdy dwa kolejne statusy pokażą, że nic się nie zmieniło.
bool Heater::powerGoalStep() {
  uint32_t n = _r.now();
  bool want = _pw.target > 0;
  bool v1 = _c.proto == PROTO_V1;
  uint32_t age = _st.valid ? n - _st.ms : UINT32_MAX;
  bool fresh = age < (v1 ? 6000u : 3000u);

  uint32_t ref = _pw.since;
  if (_st.valid && (int32_t)(_st.ms - ref) > 0) ref = _st.ms;
  if (n - ref > (want ? 45000u : 300000u)) {
    fail(_pw, want ? tr("Piec nie odpowiada, nie włączono", "Heater not responding, not turned on") : tr("Piec nie odpowiada, NIE potwierdzono wyłączenia", "Heater not responding, turning off NOT confirmed"));
    if (want) _md = _tp = _pp = Goal();
    return false;
  }
  if (!fresh || (_pw.tries == 0 ? _fresh < 1 : _fresh < 2)) return false;
  // po żądaniu potrzebny jest co najmniej jeden status młodszy od niego
  if (_pw.tries == 0 && (int32_t)(_st.ms - _pw.since) < 0) return false;
  if (_st.state == ST_UNKNOWN) return false;

  bool on = isOn(_st.state);
  if (want ? on : !on) {
    _pw = Goal();
    if (want) { ev(tr("Włączenie potwierdzone", "Turning on confirmed")); setRunMinutes(_pendRun); }
    else ev(tr("Wyłączenie potwierdzone", "Turning off confirmed"));
    return false;
  }
  if (want && isStopping(_st.state)) {                // piec musi się najpierw wychłodzić
    if (n - _pw.since > 900000u) { fail(_pw, tr("Wychładzanie trwa za długo, nie włączono", "Cooling down takes too long, not turned on")); _md = _tp = _pp = Goal(); }
    return false;
  }
  if (want && _checkVolt && _c.minStartV > 0 && _st.voltValid && _st.volt < _c.minStartV) {
    _md = _tp = _pp = Goal();
    fail(_pw, tr("Za niskie napięcie do startu: ", "Voltage too low to start: ") + num(_st.volt, 1) + " V");
    return false;
  }
  if (_pw.tries >= (want ? 5 : 12)) {                  // wyłączać próbujemy dużo wytrwalej
    fail(_pw, want ? tr("Piec odbiera, ale nie chce się włączyć", "Heater receives, but won't turn on") : tr("Piec odbiera, ale nie chce się wyłączyć", "Heater receives, but won't turn off"));
    if (want) _md = _tp = _pp = Goal();
    return false;
  }
  _pw.tries++;
  ev(want ? tr("Wysyłam: włącz", "Sending: on") : tr("Wysyłam: wyłącz", "Sending: off"));
  if (v1) {
    uint8_t f[V1_LEN];
    v1Build(_c.addr, 0x2B, want ? 0xAD : 0xAE, want ? 0x80 : 0x00, 0, f);
    _r.send(f, sizeof f, 3);                           // V1 ma osobne WŁ i WYŁ, powtórki są bezpieczne
  } else sendV2(CMD_POWER);
  acted(v1 ? 8000 : 6000);
  return true;
}

bool Heater::cfgGoalStep() {
  uint32_t n = _r.now();
  bool v1 = _c.proto == PROTO_V1;
  Goal& g = _md.on ? _md : _tp.on ? _tp : _pp;
  uint32_t ref = g.since;
  if (_st.cfgValid && (int32_t)(_st.cfgMs - ref) > 0) ref = _st.cfgMs;
  if (n - ref > 45000u) {
    bool off = _st.valid && _st.state == ST_OFF && linkOk();
    _md = _tp = _pp = Goal();
    fail(g, off ? tr("Tę nastawę można zmienić dopiero podczas grzania", "This setting can only be changed while heating") : tr("Piec nie odpowiada, nie zmieniono nastawy", "Heater not responding, setting not changed"));
    return false;
  }
  if (!_st.cfgValid || n - _st.cfgMs > (v1 ? 6000u : 3000u) || _freshCfg < (_md.on && _md.tries ? 2 : 1)) return false;
  if ((int32_t)(_st.cfgMs - g.since) < 0) return false;

  float cur = _md.on ? (_st.autoMode ? 1 : 0) : _tp.on ? _st.setpoint : _st.pump;
  float diff = g.target - cur;
  bool pump = !_md.on && _pp.on;
  if (g.hasSeen) {
    float moved = fabsf(cur - g.seen);
    if (moved < 0.05f) g.stuck++;
    else { g.stuck = 0; if (pump && !v1 && g.tries == 1) _pumpStep = moved; }
  }
  float tol = pump && !v1 ? (_pumpStep > 0 ? _pumpStep * 0.55f : 0.05f) : 0.5f;
  if (fabsf(diff) < tol) {
    if (g.tries) ev(_md.on ? (cur > 0 ? tr("Tryb: termostat", "Mode: thermostat") : tr("Tryb: stała moc", "Mode: fixed power"))
                   : _tp.on ? tr("Temperatura zadana: ", "Set temperature: ") + num(cur, 0) + "°C"
                            : v1 ? tr("Moc: H", "Power: H") + num(cur, 0) : tr("Pompa: ", "Pump: ") + num(cur, 1) + " Hz");
    g = Goal();
    return false;
  }
  if (g.stuck >= 6 || g.tries >= 40) {
    _md = _tp = _pp = Goal();
    fail(g, tr("Piec nie przyjął zmiany nastawy", "Heater did not accept the change"));
    return false;
  }
  g.hasSeen = true; g.seen = cur; g.tries++;
  if (_md.on) {
    if (v1) { uint8_t f[V1_LEN]; v1Build(_c.addr, 0x2B, 0xAA, 0, 0, f); _r.send(f, sizeof f, 1); }
    else sendV2(CMD_MODE);
  } else {
    int steps = 1;
    if (!pump || v1) steps = (int)(fabsf(diff) + 0.5f);
    else if (_pumpStep > 0) steps = (int)(fabsf(diff) / _pumpStep + 0.5f);
    if (steps < 1) steps = 1;
    if (steps > 4) steps = 4;
    for (int i = 0; i < steps; i++) { if (i) _r.sleep(250); sendStep(diff > 0); }
  }
  acted(v1 ? 1500 : 1000);
  return true;
}
