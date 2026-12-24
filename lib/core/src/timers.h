#pragma once
#include <stdint.h>
constexpr int MAX_TIMERS = 8;
struct Timer {
  bool en = false;
  uint8_t days = 0;       // bit0 = poniedziałek … bit6 = niedziela, 0 = jednorazowo
  uint16_t start = 0;     // minuty od północy
  uint16_t run = 60;      // minuty, 0 = bez limitu
  uint8_t mode = 0;       // 0 bez zmian, 1 termostat, 2 stała moc
  float value = 0;        // °C albo Hz / stopień
};
// Zwraca indeks timera do uruchomienia albo -1. lastKey pilnuje, żeby odpalił raz.
// Okno 2 minut: krótki restart nie gubi startu, a spóźniony o godzinę nie odpala.
inline int dueTimer(const Timer* t, int n, int wdayMon0, int minuteOfDay, int32_t dayNo, int32_t* lastKey) {
  for (int i = 0; i < n; i++) {
    if (!t[i].en) continue;
    if (t[i].days && !(t[i].days & (1 << wdayMon0))) continue;
    int late = minuteOfDay - t[i].start;
    if (late < 0 || late > 1) continue;
    int32_t key = dayNo * 1440 + t[i].start;
    if (lastKey[i] == key) continue;
    lastKey[i] = key;
    return i;
  }
  return -1;
}
