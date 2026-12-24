#include "app.h"
#include <U8g2lib.h>
#include <Wire.h>
#include "oled_page.h"

static U8G2_SSD1306_128X64_NONAME_F_HW_I2C d(U8G2_R0, U8X8_PIN_NONE);

static bool present = false;

void oledBegin() {
  Wire.begin(21, 22);
  Wire.beginTransmission(0x3C); present = Wire.endTransmission() == 0;
  if (!present) { Serial.println("Brak OLED"); return; }
  d.setBusClock(400000); d.begin(); d.setContrast(160);
  d.clearBuffer(); d.setFont(u8g2_font_helvB12_te); d.drawUTF8(8, 38, "Webasto Pilot"); d.sendBuffer();
}
static void mid(int y, const String& s) { d.drawUTF8(max(0, (128 - d.getUTF8Width(s.c_str())) / 2), y, s.c_str()); }

// Wysyła obraz tylko wtedy, gdy się zmienił: mniej ruchu na I2C i spokojny ekran.
static void show() {
  static uint8_t last[1024]; static bool first = true;
  if (!first && !memcmp(last, d.getBufferPtr(), sizeof last)) return;
  memcpy(last, d.getBufferPtr(), sizeof last); first = false;
  d.sendBuffer();
}

void oledLoop() {
  static uint32_t t = 0, awake = millis(); static bool off = false; static int shift = 0;
  uint32_t n = millis();
  if (!present || n - t < 500) return;
  t = n;
  Snap s = snapGet(); NetInfo w = netInfo();
  bool on = s.link && s.st.state != ST_OFF, active = on || s.busy || s.pair.active || !s.paired || (lastViewer && (int32_t)(n - lastViewer) < 20000) || isFault(s.st.error);
  if (active) awake = n;
  if (n - awake > 600000) { if (!off) { d.setPowerSave(1); off = true; } return; }   // po 10 min bezczynności gasimy ekran
  if (off) { d.setPowerSave(0); off = false; }
  shift = (n / 60000) % 3;                                                            // chroni OLED przed wypaleniem
  d.clearBuffer();
  if (otaActive) { d.setFont(u8g2_font_helvB12_te); mid(38, tr("Aktualizacja", "Updating")); show(); return; }
  String net = w.sta ? w.ip : w.ap ? "Webasto-Pilot" : tr("szukam WiFi", "looking for WiFi");
  if (!s.radio.ok) { d.setFont(u8g2_font_helvB10_te); mid(26, tr("Błąd radia", "Radio error")); d.setFont(u8g2_font_6x12_te); mid(46, String(tr("kod ", "code ")) + String(s.radio.code)); }
  else if (s.pair.active) { d.setFont(u8g2_font_helvB10_te); mid(22, s.pair.stage == 2 ? tr("Strojenie", "Checking") : tr("Szukam pieca", "Searching")); d.drawFrame(8, 32, 112, 10); d.drawBox(10, 34, 108 * s.pair.pct / 100, 6); }
  else if (!s.paired || (w.ap && !w.sta && !s.link)) {
    d.setFont(u8g2_font_6x12_te);
    d.drawUTF8(0, 11, s.paired ? tr("Czekam na piec", "Waiting for heater") : !cfgGet().langSet ? "Webasto Pilot" : tr("Piec niesparowany", "Heater not paired"));
    if (w.ap) { d.drawUTF8(0, 26, "WiFi: Webasto-Pilot"); d.drawUTF8(0, 39, (String(cfgGet().langSet ? tr("Hasło: ", "Password: ") : "Hasło/Pass: ") + cfgGet().apPass).c_str()); d.drawUTF8(0, 52, w.apIp.c_str()); net = ""; }
  } else if (!s.link) { d.setFont(u8g2_font_helvB10_te); mid(24, tr("Brak łączności", "No connection")); d.setFont(u8g2_font_6x12_te); mid(42, tr("z piecem", "to the heater")); }
  else {
    // wartości zmieniają się co 3 s: moc, napięcie, wymiennik, otoczenie
    struct { String v; const char* l; } pg[5]; int k = 0;
    bool v1 = cfgGet().proto == PROTO_V1;
    if (s.st.cfgValid) {
      if (s.st.autoMode) pg[k++] = {String(s.st.setpoint) + "°C", tr("temperatura zadana", "set temperature")};
      else if (v1) { if (s.st.pump >= 1) pg[k++] = {"H" + String((int)s.st.pump), tr("moc", "power")}; }
      else pg[k++] = {String(s.st.pump, 1) + "Hz", tr("pompa", "pump")};
    }
    if (s.st.voltValid) pg[k++] = {(v1 ? String((int)s.st.volt) : String(s.st.volt, 1)) + "V", tr("napięcie", "voltage")};
    if (s.st.caseValid) pg[k++] = {String(s.st.caseT) + "°C", tr("wymiennik", "heat exchanger")};
    if (s.st.ambientValid) pg[k++] = {String(s.st.ambient) + "°C", tr("przy sterowniku", "at controller")};
    if (s.st.state == ST_OFF && net.length()) pg[k++] = {net, w.sta ? tr("adres panelu", "panel address") : tr("sieć WiFi", "WiFi network")};
    static int page = 0; static uint32_t tp = 0;
    if (n - tp >= 3000) { tp = n; page++; }
    if (k) {
      page %= k;
      String title = isFault(s.st.error) ? errorLabel(s.st.error) : s.cooldown ? tr("Czeka na start", "Waiting to start") : stateLabel(s.st.state);
      String right = s.remain ? String((s.remain + 59999) / 60000) + "m" : String();
      oledPage(d.getU8g2(), title.c_str(), right.c_str(), pg[page].v.c_str(), pg[page].l, shift);
    }
    net = "";
  }
  if (net.length()) { d.setFont(u8g2_font_5x8_tf); d.drawUTF8(0, 63, net.c_str()); if (s.link) { String r = String(s.st.rssi) + "dBm"; d.drawUTF8(128 - d.getUTF8Width(r.c_str()), 63, r.c_str()); } }
  show();
}
