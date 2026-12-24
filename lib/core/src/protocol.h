// Protokół radiowy chińskich ogrzewaczy postojowych (433 MHz, GFSK).
// V2 = piloty z OLED ("klucz" 🔧 i nowsze "słoneczko"), V1 = starszy sterownik H1..H6.
// Źródła: jakkik/DieselHeaterRF oraz PPTG/DieselPilot (MIT).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

enum Proto : uint8_t { PROTO_V1 = 1, PROTO_V2 = 2 };

enum V2Cmd : uint8_t { CMD_WAKEUP = 0x23, CMD_MODE = 0x24, CMD_POWER = 0x2B, CMD_UP = 0x3C, CMD_DOWN = 0x3E };

enum HState : uint8_t {
  ST_OFF = 0, ST_STARTUP, ST_WARMING, ST_WARM_WAIT, ST_PRE_RUN, ST_RUNNING,
  ST_SHUTDOWN, ST_SHUTTING, ST_COOLING, ST_UNKNOWN = 255
};

constexpr size_t V2_TX_LEN = 12;  // długość + 9 bajtów + sprzętowe CRC CC1101
constexpr size_t V2_RX_LEN = 26;  // najdłuższa ramka statusu z CRC
constexpr size_t V1_LEN = 10;

struct Frame {
  uint8_t d[32] = {0};
  uint8_t len = 0;
  int16_t rssi = 0;
  uint32_t freq = 0;
};

inline uint16_t crcModbus(const uint8_t* b, size_t n) {
  uint16_t c = 0xFFFF;
  while (n--) {
    c ^= *b++;
    for (int i = 0; i < 8; i++) c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1;
  }
  return c;
}

// CRC, które CC1101 dokleja sprzętowo. SX1278 go nie zna, więc liczymy sami.
inline uint16_t crcCC1101(const uint8_t* b, size_t n) {
  uint16_t c = 0xFFFF;
  while (n--) {
    c ^= (uint16_t)(*b++) << 8;
    for (int i = 0; i < 8; i++) c = (c & 0x8000) ? (c << 1) ^ 0x8005 : c << 1;
  }
  return c;
}

inline void v2Build(uint8_t cmd, uint32_t addr, uint8_t seq, uint8_t out[V2_TX_LEN]) {
  out[0] = 9;
  out[1] = cmd;
  out[2] = addr >> 24; out[3] = addr >> 16; out[4] = addr >> 8; out[5] = addr;
  out[6] = seq;
  uint16_t c = crcModbus(out, 7);
  out[7] = c >> 8; out[8] = c & 0xFF;
  out[9] = 0;
  c = crcCC1101(out, 10);
  out[10] = c >> 8; out[11] = c & 0xFF;
}

struct V2Info { uint8_t len = 0, type = 0; uint32_t addr = 0; bool isStatus = false; };

// Długość ramki zależy od wersji pieca (21 lub 23), a 9 to komenda z pilota.
inline bool v2Check(const uint8_t* d, size_t n, V2Info& o) {
  if (n < 10) return false;
  uint8_t L = d[0];
  if (L != 9 && (L < 19 || L > 25)) return false;
  if (L >= n) return false;
  uint16_t c = crcModbus(d, L - 2);
  if (d[L - 2] != (c >> 8) || d[L - 1] != (c & 0xFF)) return false;
  o.len = L;
  o.type = d[1];
  o.addr = ((uint32_t)d[2] << 24) | ((uint32_t)d[3] << 16) | ((uint32_t)d[4] << 8) | d[5];
  o.isStatus = L != 9;
  return o.addr != 0;
}

inline void v1Build(uint32_t id, uint8_t cmd, uint8_t sub, uint8_t a, uint8_t b, uint8_t out[V1_LEN]) {
  const uint8_t f[V1_LEN] = {0x2B, (uint8_t)(id >> 24), (uint8_t)(id >> 16), (uint8_t)(id >> 8), (uint8_t)id, cmd, sub, a, b, 0};
  memcpy(out, f, V1_LEN);
}

// Adres V1 ma 4 bajty. Pierwszy zależy od pilota (np. 01, 06), nie jest stały.
inline uint32_t v1Id(const uint8_t* d) { return ((uint32_t)d[1] << 24) | ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 8) | d[4]; }

inline bool v1FromHeater(const uint8_t* d) { return d[5] == 0x31 || d[5] == 0x32; }
inline bool v1Known(const uint8_t* d) { return d[0] == 0x2B && (v1FromHeater(d) || d[5] == 0x29 || d[5] == 0x2B || d[5] == 0x21); }

inline const char* stateName(uint8_t s) {
  switch (s) {
    case ST_OFF: return "off"; case ST_STARTUP: return "startup"; case ST_WARMING: return "warming";
    case ST_WARM_WAIT: return "warm_wait"; case ST_PRE_RUN: return "pre_run"; case ST_RUNNING: return "running";
    case ST_SHUTDOWN: return "shutdown"; case ST_SHUTTING: return "shutting"; case ST_COOLING: return "cooling";
  }
  return "unknown";
}

inline const char* statePl(uint8_t s) {
  switch (s) {
    case ST_OFF: return "Wyłączony"; case ST_STARTUP: return "Rozruch"; case ST_WARMING: return "Rozgrzewanie świecy";
    case ST_WARM_WAIT: return "Czeka na zapłon"; case ST_PRE_RUN: return "Zapłon"; case ST_RUNNING: return "Grzeje";
    case ST_SHUTDOWN: return "Zatrzymywanie"; case ST_SHUTTING: return "Wygaszanie"; case ST_COOLING: return "Wychładzanie";
  }
  return "Nieznany stan";
}

inline bool isFault(uint8_t e) { return e > 1 && e != 0x0C; }

inline const char* errorPl(uint8_t e) {
  switch (e) {
    case 0x02: return "Za niskie napięcie"; case 0x03: return "Za wysokie napięcie";
    case 0x04: return "Usterka świecy żarowej"; case 0x05: return "Usterka pompy paliwa";
    case 0x06: return "Przegrzanie"; case 0x07: return "Usterka wentylatora";
    case 0x08: return "Brak połączenia ze sterownikiem"; case 0x09: return "Płomień zgasł";
    case 0x0A: return "Usterka czujnika temperatury"; case 0x0B: return "Nieudany zapłon";
  }
  return isFault(e) ? "Nieznany błąd" : "";
}
