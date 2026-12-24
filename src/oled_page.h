#pragma once
#ifdef ARDUINO
#include <U8g2lib.h>
#else
#include <u8g2.h>
#endif
#include <string.h>
// Jedna duża wartość na ekranie, nad nią stan, pod nią opis.
static inline void oledPage(u8g2_t* g, const char* title, const char* right, const char* value, const char* label, int dx) {
  u8g2_SetFont(g, u8g2_font_helvB10_te);
  int rw = *right ? u8g2_GetUTF8Width(g, right) : 0;
  if (u8g2_GetUTF8Width(g, title) + rw + 4 > 126) u8g2_SetFont(g, u8g2_font_6x12_te);
  if (u8g2_GetUTF8Width(g, title) + rw + 4 > 126) right = "";   // stan i błędy są ważniejsze niż licznik
  u8g2_DrawUTF8(g, dx, 11, title);
  if (*right) { u8g2_SetFont(g, u8g2_font_helvB10_te); u8g2_DrawUTF8(g, 126 - rw + dx, 11, right); }
  u8g2_SetFont(g, u8g2_font_logisoso32_tf);
  int w = u8g2_GetUTF8Width(g, value), y = 51;
  if (w > 126) { u8g2_SetFont(g, u8g2_font_logisoso24_tf); w = u8g2_GetUTF8Width(g, value); y = 46; }
  if (w > 126) { u8g2_SetFont(g, u8g2_font_helvB12_te); w = u8g2_GetUTF8Width(g, value); y = 40; }
  u8g2_DrawUTF8(g, (126 - w) / 2 + dx, y, value);
  u8g2_SetFont(g, u8g2_font_6x12_te);
  w = u8g2_GetUTF8Width(g, label);
  u8g2_DrawUTF8(g, (126 - w) / 2 + dx, 62, label);
}
