#include "app.h"
void setup() {
  Serial.begin(115200);
  delay(200);
  oledBegin();
  appBegin();
  netBegin();
  webBegin();
#ifdef SIM_BOARD
  void simTest(); simTest();
#endif
}
void loop() {
  appLoop();
  netLoop();
  oledLoop();
  delay(10);
}
