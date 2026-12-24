#pragma once
#include <stdint.h>
// Język programu: 0 polski, 1 angielski. Oba teksty stoją obok siebie, więc żaden się nie zgubi.
// Program language: 0 Polish, 1 English. Both texts sit side by side so none gets lost.
inline volatile uint8_t uiLang = 0;
inline const char* tr(const char* pl, const char* en) { return uiLang == 1 ? en : pl; }
