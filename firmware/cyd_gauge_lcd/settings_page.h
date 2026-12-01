#pragma once
// SETTINGS page (included from cyd_gauge_lcd.ino after link_page.h): opened by tapping the logo at the left of the
// header; any tab leaves it. One row per setting: tap the "<" end of a value for the previous choice, anywhere
// else on the row for the next one. Every change is used at once and saved.
//
// Backlight and theme are worked out here every 200 ms (backlightUpdate):
//  - brightness: the set % or, with AUTO BRIGHT, from the light sensor (LDR on IO34, front of the CYD)
//  - night (NIGHT MODE by GPS clock 18:30-06:00 Thai time, by the light sensor, or always): night theme + night %
//  - idle = no touch, engine not running and not moving: dim after DIM AFTER, dark after SCREEN OFF.
//    A touch (only wakes, does nothing else), the engine starting or the gauge coming on wakes the screen.
const int PAGE_SET = 6, PAGE_CAL = 7;
bool logoTapHit(int x, int y) { return x < 40 && y < HEAD_H - 2; }

#define PIN_LDR     34
#define LDR_BRIGHT  100    // raw reading in daylight (the CYD LDR reads lower in more light)
#define LDR_DARK    1500   // raw reading in the dark: tune both from the AUTO BRIGHT row
const int DIM_MIN[] = {0, 1, 3, 5, 10};   // minutes, 0 = never
const int OFF_MIN[] = {0, 5, 10, 30};
const int N_DIM = sizeof DIM_MIN / sizeof DIM_MIN[0], N_OFF = sizeof OFF_MIN / sizeof OFF_MIN[0];
const char *const NIGHT_MODES[] = {"OFF", "CLOCK", "SENSOR", "ALWAYS"};
int ldrRaw = 0;
float ldrAvg = -1;
uint32_t resetAskAt = 0, nightPreviewUntil = 0;
uint8_t blNow = 0;

float ldrLight() {   // 0 = dark .. 1 = daylight
  return constrain((LDR_DARK - ldrAvg) / (float)(LDR_DARK - LDR_BRIGHT), 0.0f, 1.0f);
}
bool nightCheck() {
  if (millis() < nightPreviewUntil) return true;     // just changed a night setting: show it
  switch (nightMode) {
    case 1: {
      if (!val.date) return false;                   // no GPS time yet = day
      int t = ((val.utc / 10000 + 7) % 24) * 60 + (val.utc / 100) % 100;
      return t >= 18 * 60 + 30 || t < 6 * 60;
    }
    case 2: return ldrLight() < (nightNow ? 0.25f : 0.15f);   // a gap so it doesn't flicker at dusk
    case 3: return true;
  }
  return false;
}
void backlightUpdate(bool force) {
  uint32_t now = millis();
  static uint32_t at = 0;
  if (!force && now - at < 200) return;
  at = now;
  ldrRaw = analogRead(PIN_LDR);
  ldrAvg = ldrAvg < 0 ? ldrRaw : ldrAvg * 0.85f + ldrRaw * 0.15f;
  // activity: engine running, moving, or the gauge just came on
  static bool linkPrev = false;
  bool link = lastGood && now - lastGood < STALE_MS;
  if ((val.ecu && val.rpm > 300) || (!isnan(val.speed) && val.speed > 3) || (link && !linkPrev)) lastActive = now;
  linkPrev = link;
  nightNow = nightCheck();
  const Theme *t = &THEMES[nightNow ? nightThemeIdx : themeIdx];
  if (t != TH) { TH = t; mapMakeLut(); }
  int pct = nightNow ? nightPct : autoBright ? (int)(15 + 85 * ldrLight()) : brightPct;
  uint32_t idle = now - lastActive;
  if (DIM_MIN[dimIdx] && idle > DIM_MIN[dimIdx] * 60000UL) pct = min(pct, 8);
  screenOff = OFF_MIN[offIdx] && idle > OFF_MIN[offIdx] * 60000UL;
  uint8_t v = screenOff ? 0 : (uint8_t)constrain(pct * 255 / 100, 8, 255);
  if (v != blNow || force) { blNow = v; ledcWrite(PIN_TFT_BL, v); }
}

void settingsSave() {
  prefs.putUChar("theme", themeIdx); prefs.putUChar("nth", nightThemeIdx);
  prefs.putUChar("bright", brightPct); prefs.putUChar("abr", autoBright);
  prefs.putUChar("night", nightMode); prefs.putUChar("nbr", nightPct);
  prefs.putUChar("dim", dimIdx); prefs.putUChar("off", offIdx);
  prefs.putUChar("vcom", vcomIdx);
  prefs.putUChar("lay", layoutIdx); prefs.putUChar("dig", digitStyle);
  prefs.putUChar("crd", cardStyle); prefs.putUChar("cor", cornerStyle); prefs.putUChar("mlay", mapLayout);
}
void settingsLoad() {
  themeIdx = min((int)prefs.getUChar("theme", 0), N_THEMES - 1);
  nightThemeIdx = min((int)prefs.getUChar("nth", THEME_NIGHT), N_THEMES - 1);
  // older firmware saved a backlight level index ("bl": 90/120/150/190/230)
  static const uint8_t OLD_BL[] = {90, 120, 150, 190, 230};
  int old = prefs.isKey("bl") ? OLD_BL[min((int)prefs.getUChar("bl", 2), 4)] * 100 / 255 : 60;
  brightPct = constrain((int)prefs.getUChar("bright", (old + 5) / 10 * 10), 10, 100);
  autoBright = prefs.getUChar("abr", 0) ? 1 : 0;
  nightMode = min((int)prefs.getUChar("night", 0), 3);
  nightPct = constrain((int)prefs.getUChar("nbr", 20), 5, 100);
  dimIdx = min((int)prefs.getUChar("dim", 0), N_DIM - 1);
  offIdx = min((int)prefs.getUChar("off", 0), N_OFF - 1);
  layoutIdx = min((int)prefs.getUChar("lay", 0), N_LAYOUTS - 1);
  digitStyle = min((int)prefs.getUChar("dig", 0), N_DIGITS - 1);
  cardStyle = min((int)prefs.getUChar("crd", 0), N_CARDSTY - 1);
  cornerStyle = min((int)prefs.getUChar("cor", 0), N_CORNERS - 1);
  mapLayout = min((int)prefs.getUChar("mlay", 0), N_MAPLAY - 1);
  TH = &THEMES[themeIdx];
  mapMakeLut();
}
void settingsDefaults() {
  themeIdx = 0; nightThemeIdx = THEME_NIGHT; brightPct = 60; autoBright = 0;
  nightMode = 0; nightPct = 20; dimIdx = 0; offIdx = 0; vcomIdx = 7;
  layoutIdx = 0; digitStyle = 0; cardStyle = 0; cornerStyle = 0; mapLayout = 0;
  applyTune();
}

// ---- touch calibration: tap two crosses (near opposite corners); the raw readings at both give a straight-line
// fit per axis, saved as "tcal". Until it is done the fixed TOUCH_RAW_LO / HI mapping is used.
bool touchCal = false;
float calAx = 0, calBx = 0, calAy = 0, calBy = 0;   // x = calAx * rawY + calBx, y = calAy * rawX + calBy
int touchRawX = 0, touchRawY = 0;
int calStep = 0, calRaw[2][2];
uint32_t calMsgAt = 0;
const int CAL_PT[2][2] = {{30, 64}, {210, 262}};
void calLoad() {
  float f[4];
  if (prefs.getBytes("tcal", f, sizeof f) != sizeof f) return;
  calAx = f[0]; calBx = f[1]; calAy = f[2]; calBy = f[3];
  touchCal = calAx != 0 && calAy != 0;
}
void calTap(int rx, int ry) {
  calRaw[calStep][0] = rx; calRaw[calStep][1] = ry;
  if (++calStep < 2) return;
  int drx = calRaw[1][0] - calRaw[0][0], dry = calRaw[1][1] - calRaw[0][1];
  if (abs(drx) < 400 || abs(dry) < 400) { calStep = 0; calMsgAt = millis(); return; }   // taps too close: again
  calAy = (CAL_PT[1][1] - CAL_PT[0][1]) / (float)drx; calBy = CAL_PT[0][1] - calAy * calRaw[0][0];
  calAx = (CAL_PT[1][0] - CAL_PT[0][0]) / (float)dry; calBx = CAL_PT[0][0] - calAx * calRaw[0][1];
  float f[4] = {calAx, calBx, calAy, calBy};
  prefs.putBytes("tcal", f, sizeof f);
  touchCal = true;
  Serial.printf("touch cal: x = %.4f * ry + %.1f, y = %.4f * rx + %.1f\n", calAx, calBx, calAy, calBy);
  page = PAGE_SET;
}
void pageCal() {
  int px = CAL_PT[calStep][0], py = CAL_PT[calStep][1];
  HL(px - 14, py, 29, C_RED); VL(px, py - 14, 29, C_RED);
  DC(px, py, 6, C_RED);
  txt(u8g2_font_helvB10_tr, C_TITLE, "TOUCH CALIBRATION", SW / 2, 140, 0);
  txt(u8g2_font_helvB08_tr, C_SCALE, calStep == 0 ? "tap the centre of the cross (1 / 2)" : "now the second cross (2 / 2)", SW / 2, 162, 0);
  txt(u8g2_font_helvB08_tr, C_DIM, "use the stylus, tap and lift", SW / 2, 178, 0);
  if (millis() - calMsgAt < 3000) txt(u8g2_font_helvB08_tr, C_RED, "taps too close, start again", SW / 2, 200, 0);
}

// ---- page: two sub-pages picked at the top, SCREEN (light, night, timers) and LOOK (theme, layout, styles)
enum { R_THEME, R_BRIGHT, R_ABR, R_NIGHT, R_NTH, R_NBR, R_VCOM, R_DIM, R_OFF, R_SIM, R_RESET,
       R_LAYOUT, R_DIGITS, R_CARDS, R_CORNERS, R_TCAL, R_MAPLAY };
const char *const SET_LABEL[] = {"THEME", "BRIGHTNESS", "AUTO BRIGHT", "NIGHT MODE", "NIGHT THEME", "NIGHT BRIGHT",
                                 "CONTRAST", "DIM AFTER", "SCREEN OFF", "SIMULATION", "RESET ALL",
                                 "RIDE LAYOUT", "DIGITS", "CARDS", "CORNERS", "TOUCH CAL", "MAP LAYOUT"};
const uint8_t SET_ROWS[2][10] = {
  {R_BRIGHT, R_ABR, R_NIGHT, R_NTH, R_NBR, R_VCOM, R_DIM, R_OFF, R_TCAL, R_RESET},
  {R_THEME, R_LAYOUT, R_MAPLAY, R_DIGITS, R_CARDS, R_CORNERS, R_SIM, 255, 255, 255},
};
int setSub = 0;                                  // 0 SCREEN, 1 LOOK, 2 ABOUT (credits)
const int N_SETSUB = 3;
const int SET_TAB_Y = HEAD_H + 4, SET_TAB_H = 20, SET_Y0 = SET_TAB_Y + SET_TAB_H + 4, SET_RH = 22;
const int SET_BX = 112, SET_BW = SW - 4 - SET_BX;   // value box

// ABOUT: what the map and the firmware are made from, and their licences (OSM and Copernicus ask for this credit)
static void pageCredits() {
  static const char *const L[] = {
    "#MAP DATA",
    "Roads: (c) OpenStreetMap contributors",
    "  licence ODbL  openstreetmap.org/copyright",
    "Hill shade: Copernicus DEM GLO-30",
    "  (c) DLR e.V. 2010-2014 and (c) Airbus",
    "  Defence and Space GmbH 2014-2018,",
    "  provided under COPERNICUS by the",
    "  European Union and ESA",
    "#SOFTWARE",
    "GFX Library for Arduino   BSD",
    "U8g2 and its fonts        BSD",
    "ESP32 Arduino core        LGPL 2.1",
    "ESP-IDF                   Apache 2.0",
  };
  int y = SET_Y0 + 4;
  txt(u8g2_font_helvB10_tr, C_TITLE, "THUNDER GAUGE  CYD", SW / 2, y + 10, 0);
  y += 20;
  for (const char *l : L) {
    if (l[0] == '#') { y += 4; txt(u8g2_font_helvB08_tr, C_AMBER, l + 1, 8, y + 9, -1); y += 13; }
    else { txt(u8g2_font_5x7_tr, C_SCALE, l, 8, y + 8, -1); y += 11; }
  }
}
static void minutes(char *b, size_t n, int m) { if (m) snprintf(b, n, "%d MIN", m); else snprintf(b, n, "NEVER"); }
void pageSettings() {
  char b[24];
  // sub-page buttons
  const char *SUB[N_SETSUB] = {"SCREEN", "LOOK", "ABOUT"};
  for (int k = 0; k < N_SETSUB; k++) {
    int x = 4 + k * 78, w = 74;
    if (k == setSub) FRR(x, SET_TAB_Y, w, SET_TAB_H, RADI(4), C_AMBER);
    else DRR(x, SET_TAB_Y, w, SET_TAB_H, RADI(4), C_BORD);
    txt(u8g2_font_helvB08_tr, k == setSub ? C_BG : C_TITLE, SUB[k], x + w / 2, SET_TAB_Y + 14, 0);
  }
  if (setSub == 2) { pageCredits(); return; }
  for (int n = 0; n < 10; n++) {
    int i = SET_ROWS[setSub][n];
    if (i == 255) break;
    int y = SET_Y0 + n * SET_RH;
    if (y > OY + BAND || y + SET_RH < OY) continue;   // not in this band
    uint16_t vc = C_AMBER;
    switch (i) {
      case R_THEME: snprintf(b, sizeof b, "%s", THEMES[themeIdx].name); break;
      case R_BRIGHT: snprintf(b, sizeof b, "%d%%", brightPct); vc = autoBright || nightNow ? C_DIM : C_AMBER; break;
      case R_ABR: if (autoBright) snprintf(b, sizeof b, "SENSOR %d", (int)ldrAvg); else snprintf(b, sizeof b, "OFF  (%d)", (int)ldrAvg); break;
      case R_NIGHT: snprintf(b, sizeof b, "%s", NIGHT_MODES[nightMode]); break;
      case R_NTH: snprintf(b, sizeof b, "%s", THEMES[nightThemeIdx].name); break;
      case R_NBR: snprintf(b, sizeof b, "%d%%", nightPct); break;
      case R_VCOM: snprintf(b, sizeof b, "%d / %d", vcomIdx + 1, N_VCOM); break;
      case R_DIM: minutes(b, sizeof b, DIM_MIN[dimIdx]); break;
      case R_OFF: minutes(b, sizeof b, OFF_MIN[offIdx]); break;
      case R_SIM: snprintf(b, sizeof b, demo ? "ON" : "OFF"); vc = demo ? C_SEG_LO : C_AMBER; break;
      case R_RESET: snprintf(b, sizeof b, millis() - resetAskAt < 3000 ? "TAP AGAIN" : "DEFAULTS"); vc = millis() - resetAskAt < 3000 ? C_RED : C_DIM; break;
      case R_LAYOUT: snprintf(b, sizeof b, "%s", LAYOUTS[layoutIdx]); break;
      case R_MAPLAY: snprintf(b, sizeof b, "%s", MAP_LAYOUTS[mapLayout]); break;
      case R_DIGITS: snprintf(b, sizeof b, "%s", DIGIT_STYLES[digitStyle]); break;
      case R_CARDS: snprintf(b, sizeof b, "%s", CARD_STYLES[cardStyle]); break;
      case R_CORNERS: snprintf(b, sizeof b, "%s", CORNER_STYLES[cornerStyle]); break;
      case R_TCAL: snprintf(b, sizeof b, touchCal ? "SET  (AGAIN)" : "NOT SET"); vc = touchCal ? C_GREEN : C_AMBER; break;
    }
    txt(u8g2_font_helvB08_tr, C_TITLE, SET_LABEL[i], 8, y + 15, -1);
    if (i == R_THEME || i == R_NTH) {          // theme swatches: main, title, bar, red
      const Theme &t = THEMES[i == R_THEME ? themeIdx : nightThemeIdx];
      uint16_t sw[4] = {t.amber, t.title, t.segLo, t.red};
      for (int k = 0; k < 4; k++) FRR(70 + k * 9, y + 6, 7, 10, RADI(2), sw[k]);
    }
    if (i == R_NIGHT && nightNow) FC(SET_BX - 8, y + 11, 3, C_GREEN);   // night is on now
    DRR(SET_BX, y + 2, SET_BW, SET_RH - 4, RADI(5), C_BORD);
    txt(u8g2_font_helvB08_tr, C_DIM, "<", SET_BX + 8, y + 15, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, ">", SET_BX + SET_BW - 8, y + 15, 0);
    txt(u8g2_font_helvB08_tr, vc, b, SET_BX + SET_BW / 2, y + 15, 0);
  }
  if (setSub == 1) {   // preview of the look: one card with digits and a bar
    int x = 20, y = SET_Y0 + 7 * SET_RH + 4, w = 200, h = 58;
    if (y < OY + BAND && y + h > OY) {
      card(x, y, w, h, "PREVIEW");
      seg7("1,234", x + w - 12, y + 24, 22, C_AMBER, C_GHOST, 1);
      seg7("88", x + 64, y + 24, 22, C_RED, C_GHOST, 1);
      segBar(x + 10, x + w - 10, y + h - 9, 5, 20, 0.7f, C_SEG_LO, C_SEG_HI, C_OFF, false);
    }
  }
}

bool settingsTap(int x, int y) {
  if (page != PAGE_SET) return false;
  if (y >= SET_TAB_Y && y < SET_TAB_Y + SET_TAB_H + 2) { setSub = constrain(x / 80, 0, N_SETSUB - 1); return true; }
  if (setSub == 2) return true;                      // ABOUT: nothing to tap
  if (y < SET_Y0 || y >= SET_Y0 + 10 * SET_RH) return false;
  int i = SET_ROWS[setSub][(y - SET_Y0) / SET_RH];
  if (i == 255) return true;
  int d = x >= SET_BX && x < SET_BX + 36 ? -1 : 1;   // "<" end = back, anywhere else = next
  auto cyc = [](int v, int d, int n) { return (v + d + n) % n; };
  switch (i) {
    case R_THEME: themeIdx = cyc(themeIdx, d, N_THEMES); break;
    case R_BRIGHT: brightPct = constrain(brightPct + d * 10, 10, 100); autoBright = 0; break;
    case R_ABR: autoBright ^= 1; break;
    case R_NIGHT: nightMode = cyc(nightMode, d, 4); break;
    case R_NTH: nightThemeIdx = cyc(nightThemeIdx, d, N_THEMES); nightPreviewUntil = millis() + 3000; break;
    case R_NBR: nightPct = constrain(nightPct + d * 5, 5, 100); nightPreviewUntil = millis() + 3000; break;
    case R_VCOM: vcomIdx = cyc(vcomIdx, d, N_VCOM); applyTune(); break;
    case R_DIM: dimIdx = cyc(dimIdx, d, N_DIM); break;
    case R_OFF: offIdx = cyc(offIdx, d, N_OFF); break;
    case R_SIM: setSim(!demo); return true;
    case R_RESET:
      if (millis() - resetAskAt < 3000) { resetAskAt = 0; settingsDefaults(); }
      else { resetAskAt = millis(); return true; }
      break;
    case R_LAYOUT: layoutIdx = cyc(layoutIdx, d, N_LAYOUTS); break;
    case R_MAPLAY: mapLayout = cyc(mapLayout, d, N_MAPLAY); mapLoaded = false; break;
    case R_DIGITS: digitStyle = cyc(digitStyle, d, N_DIGITS); break;
    case R_CARDS: cardStyle = cyc(cardStyle, d, N_CARDSTY); break;
    case R_CORNERS: cornerStyle = cyc(cornerStyle, d, N_CORNERS); break;
    case R_TCAL: calStep = 0; page = PAGE_CAL; return true;
  }
  settingsSave();
  backlightUpdate(true);
  return true;
}
