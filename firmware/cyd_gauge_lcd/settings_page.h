#pragma once
// SETTINGS tab (5th tab, included from cyd_gauge_lcd.ino after link_page.h): a menu like a phone's settings app.
// Each menu row (icon, name, value now) opens a sub-page (DISPLAY, LOOK, MAP, AI, SYSTEM, ABOUT) or another page
// (GPS, GAUGE LINK, the WI-FI list). The menu is taller than the screen: drag it up and down like a phone's. A sub-page has a "<" back button and its name as a label, then one row per setting: tap the
// "<" end of a value for the previous choice, anywhere else on the row for the next one. Every change is used at
// once and saved. Tapping the SETTINGS tab again always shows the menu.
//
// Backlight and theme are worked out here every 200 ms (backlightUpdate):
//  - brightness: the set % or, with AUTO BRIGHT, from the light sensor (LDR on IO34, front of the CYD)
//  - night (NIGHT MODE by GPS clock 18:30-06:00 Thai time, by the light sensor, or always): night theme + night %
//  - idle = no touch, engine not running and not moving: dim after DIM AFTER, dark after SCREEN OFF.
//    A touch (only wakes, does nothing else), the engine starting or the gauge coming on wakes the screen.
const int PAGE_SET = 4, PAGE_CAL = 7;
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
  prefs.putUChar("crd", cardStyle); prefs.putUChar("cor", cornerStyle); prefs.putUChar("mlay", mapLayout); prefs.putUChar("mhu", mapHeadUp);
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
  layoutIdx = min((int)prefs.getUChar("lay", 5), N_LAYOUTS - 1);   // PRO by default
  digitStyle = min((int)prefs.getUChar("dig", 0), N_DIGITS - 1);
  cardStyle = min((int)prefs.getUChar("crd", 0), N_CARDSTY - 1);
  cornerStyle = min((int)prefs.getUChar("cor", 0), N_CORNERS - 1);
  mapLayout = min((int)prefs.getUChar("mlay", 2), N_MAPLAY - 1);
  mapHeadUp = prefs.getUChar("mhu", 1) ? 1 : 0;
  TH = &THEMES[themeIdx];
  mapMakeLut();
}
void settingsDefaults() {
  themeIdx = 0; nightThemeIdx = THEME_NIGHT; brightPct = 60; autoBright = 0;
  nightMode = 0; nightPct = 20; dimIdx = 0; offIdx = 0; vcomIdx = 7;
  layoutIdx = 5; digitStyle = 0; cardStyle = 0; cornerStyle = 0; mapLayout = 2; mapHeadUp = 1;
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

// ---- one look for every SETTINGS screen and the WI-FI list: sizes and fonts live here only
#define UI_F  u8g2_font_helvB10_tr               // titles, row names, values you change, buttons
#define UI_FS u8g2_font_helvB08_tr               // small: read-only info next to a row (and nothing else)
const int UI_RH = 38;                            // every list row
const int UI_BAR_Y = HEAD_H + 2, UI_BAR_H = 30;  // a sub-page's "<" title bar
const int UI_LIST_Y = UI_BAR_Y + UI_BAR_H + 4, UI_LIST_Y1 = TAB_Y - 6;   // a sub-page's list (scrolls between these)
const int UI_BOX_X = 118, UI_BOX_W = SW - 6 - UI_BOX_X, UI_BOX_H = 28;  // the value box at the right of a row
const int UI_BTN_H = 36;                         // buttons
static inline int uiBase(int y, int h) { return y + h / 2 + 5; }        // UI_F baseline centred in a box
const int UI_BACK_W = 44;                        // the back button at the left of the title row
void uiBar(const char *title) {                  // back button "<" + the page's name as a plain label; drawn last,
  FR(0, HEAD_H, SW, UI_LIST_Y - HEAD_H, C_BG);  // over a list scrolled under it
  DRR(6, UI_BAR_Y, UI_BACK_W, UI_BAR_H, RADI(6), C_BORD);
  txt(UI_F, C_AMBER, "<", 6 + UI_BACK_W / 2, uiBase(UI_BAR_Y, UI_BAR_H), 0);
  txt(UI_F, C_AMBER, title, 6 + UI_BACK_W + 12, uiBase(UI_BAR_Y, UI_BAR_H), -1);
  HL(6, UI_LIST_Y - 2, SW - 12, C_BORD);
}
bool uiBarHit(int x, int y) { return x < 6 + UI_BACK_W + 10 && y >= UI_BAR_Y - 6 && y < UI_LIST_Y; }   // the back button only
void uiButton(int x, int y, int w, const char *t) {
  DRR(x, y, w, UI_BTN_H, RADI(6), C_BORD);
  txt(UI_F, C_TITLE, t, x + w / 2, uiBase(y, UI_BTN_H), 0);
}
void uiRowLine(int x, int y) { HL(x, y + UI_RH - 1, SW - 6 - x, C_BORD); }   // under a row

// ---- the menu and its sub-pages
enum { R_THEME, R_BRIGHT, R_ABR, R_NIGHT, R_NTH, R_NBR, R_VCOM, R_DIM, R_OFF, R_SIM, R_RESET,
       R_LAYOUT, R_DIGITS, R_CARDS, R_CORNERS, R_TCAL, R_MAPLAY, R_MAPDIR, R_REC, R_ZOOM, R_GPSPOS,
       R_AIMODEL, R_AIMOOD, R_AIKEY, R_GECO, R_GBT, R_GAP, R_GTEMP, R_GLINK, R_GPAIR };
const char *const SET_LABEL[] = {"THEME", "BRIGHTNESS", "AUTO BRIGHT", "NIGHT MODE", "NIGHT THEME", "NIGHT BRIGHT",
                                 "CONTRAST", "DIM AFTER", "SCREEN OFF", "SIMULATION", "RESET ALL",
                                 "RIDE LAYOUT", "DIGITS", "CARDS", "CORNERS", "TOUCH CAL", "MAP LAYOUT", "MAP TURNS",
                                 "RECORD RIDES", "MAP ZOOM", "GPS LAT / LON", "AI MODEL", "CHARACTER", "API KEY",
                                 "POWER SAVE", "BLUETOOTH", "GAUGE WI-FI", "CHIP TEMP", "LINK DETAILS", "PAIRED"};
enum { SUB_DISPLAY, SUB_LOOK, SUB_MAP, SUB_SYSTEM, SUB_AI, SUB_GAUGE, SUB_ABOUT, N_SETSUB };
const char *const SUB_NAME[N_SETSUB] = {"DISPLAY", "LOOK", "MAP", "SYSTEM", "AI", "GAUGE", "ABOUT"};
const uint8_t SET_ROWS[SUB_ABOUT][10] = {
  {R_BRIGHT, R_ABR, R_NIGHT, R_NTH, R_NBR, R_VCOM, R_DIM, R_OFF, 255, 255},
  {R_THEME, R_LAYOUT, R_DIGITS, R_CARDS, R_CORNERS, 255, 255, 255, 255, 255},
  {R_MAPLAY, R_MAPDIR, R_ZOOM, R_REC, R_GPSPOS, 255, 255, 255, 255, 255},
  {R_SIM, R_TCAL, R_RESET, 255, 255, 255, 255, 255, 255, 255},
  {R_AIMODEL, R_AIMOOD, R_AIKEY, 255, 255, 255, 255, 255, 255, 255},
  {R_GPAIR, R_GECO, R_GBT, R_GAP, R_GTEMP, R_GLINK, 255, 255, 255, 255},
};
const uint8_t GAP_MIN[] = {0, 2, 5, 10};          // GAUGE WI-FI: 0 = AUTO (the gauge's old rule)
static uint16_t tempColor(int t) { return t < 55 ? C_GREEN : t < 70 ? C_AMBER : C_RED; }
int setSub = -1;                                 // -1 = the menu, else SUB_*
enum { M_DISPLAY, M_LOOK, M_MAP, M_GPS, M_LINK, M_WIFI, M_AI, M_SYSTEM, M_ABOUT, N_MENU };
const char *const MENU_NAME[N_MENU] = {"DISPLAY", "LOOK", "MAP", "GPS", "GAUGE", "WI-FI", "AI", "SYSTEM", "ABOUT"};
const int MENU_Y0 = HEAD_H + 2, MENU_RH = UI_RH, MENU_Y1 = UI_LIST_Y1;   // the menu has no title bar
const int LOOK_PREVIEW_H = 70;                   // LOOK: the preview card under its rows
int setScroll = 0;                               // the menu or the sub-page dragged up by this many px
static int subRows(int sub) { int n = 0; while (n < 10 && SET_ROWS[sub][n] != 255) n++; return n; }
int setListY0() { return setSub < 0 ? MENU_Y0 : UI_LIST_Y; }
int setScrollMax() {
  if (setSub < 0) return max(0, N_MENU * MENU_RH - (MENU_Y1 - MENU_Y0));
  if (setSub == SUB_ABOUT) return 0;
  int h = subRows(setSub) * UI_RH + (setSub == SUB_LOOK ? LOOK_PREVIEW_H : 0);
  return max(0, h - (UI_LIST_Y1 - UI_LIST_Y));
}
static void scrollBar(int y0) {                  // thin bar at the right edge while there is more to see
  int mx = setScrollMax();
  if (mx <= 0) return;
  int h = UI_LIST_Y1 - y0, all = h + mx, bh = max(12, h * h / all), by = y0 + (h - bh) * setScroll / mx;
  FRR(SW - 3, by, 2, bh, 1, C_DIM);
}
// ai_dash.h: the Wi-Fi list and the phone page for the API key, run on their own; AI model / character from NVS
bool aiMoving(); void aiWifiOpen(); void aiKeyOpen(); void aiPrefsPeek(); bool aiKeySaved();
const char *aiPickName(); const char *aiMoodName(); void aiPickNext(int d); void aiMoodNext(int d);

int tabOf(int p) {                               // the tab lit for a page
  if (p == PAGE_GPS || p == PAGE_LINK || p == PAGE_CAL || p == PAGE_PAIR) return PAGE_SET;
  if (p == PAGE_TRIPS || p == PAGE_STATS) return 3;
  return p;
}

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
  int y = UI_LIST_Y;
  txt(UI_F, C_TITLE, "THUNDER GAUGE  CYD", SW / 2, y + 10, 0);
  y += 20;
  for (const char *l : L) {
    if (l[0] == '#') { y += 4; txt(UI_FS, C_AMBER, l + 1, 8, y + 9, -1); y += 13; }
    else { txt(u8g2_font_5x7_tr, C_SCALE, l, 8, y + 8, -1); y += 11; }
  }
}
static void minutes(char *b, size_t n, int m) { if (m) snprintf(b, n, "%d MIN", m); else snprintf(b, n, "NEVER"); }

// menu icons: a rounded tile in the theme colour with a small drawing on it in the background colour
static void arcPts(int cx, int cy, int r, int a0, int a1, uint16_t c) {   // degrees, 0 = up, clockwise; 2 px thick
  for (int a = a0; a <= a1; a += 6) {
    float s = sinf(a * DEG_TO_RAD), k = -cosf(a * DEG_TO_RAD);
    FC(cx + lroundf(s * r), cy + lroundf(k * r), 1, c);
  }
}
static void menuIcon(int m, int x, int y) {
  const int S = 28;
  uint16_t t = C_AMBER, g = C_BG;
  FRR(x, y, S, S, RADI(7), t);
  int cx = x + S / 2, cy = y + S / 2;
  switch (m) {
    case M_DISPLAY:                                // sun
      FC(cx, cy, 5, g);
      for (int k = 0; k < 8; k++) { float a = k * 45 * DEG_TO_RAD, s = sinf(a), c = cosf(a);
        G->drawLine(cx + lroundf(s * 8), cy - OY + lroundf(c * 8), cx + lroundf(s * 10), cy - OY + lroundf(c * 10), g);
        G->drawLine(cx + 1 + lroundf(s * 8), cy - OY + lroundf(c * 8), cx + 1 + lroundf(s * 10), cy - OY + lroundf(c * 10), g); }
      break;
    case M_LOOK:                                   // palette
      FC(cx, cy, 10, g);
      FC(cx - 4, cy - 4, 2, t); FC(cx + 3, cy - 5, 2, t); FC(cx - 5, cy + 3, 2, t); FC(cx + 6, cy + 5, 3, t);
      break;
    case M_MAP:                                    // pin
      FC(cx, cy - 3, 7, g); tri(cx - 6, cy, cx + 6, cy, cx, cy + 10, g); FC(cx, cy - 3, 3, t);
      break;
    case M_GPS:                                    // target
      DC(cx, cy, 8, g); DC(cx, cy, 7, g); FC(cx, cy, 3, g);
      FR(cx - 11, cy - 1, 5, 2, g); FR(cx + 7, cy - 1, 5, 2, g); FR(cx - 1, cy - 11, 2, 5, g); FR(cx - 1, cy + 7, 2, 5, g);
      break;
    case M_LINK:                                   // signal bars
      for (int k = 0; k < 4; k++) FR(cx - 9 + k * 5, cy + 7 - (k + 1) * 4, 3, (k + 1) * 4 + 1, g);
      break;
    case M_WIFI:                                   // Wi-Fi arcs and dot
      FC(cx, cy + 7, 2, g);
      arcPts(cx, cy + 7, 6, -45, 45, g); arcPts(cx, cy + 7, 11, -45, 45, g);
      break;
    case M_AI:                                     // sparkle
      tri(cx - 2, cy - 1, cx + 2, cy - 1, cx - 2 + 2, cy - 10, g); tri(cx - 2, cy + 1, cx + 2, cy + 1, cx, cy + 10, g);
      tri(cx - 1, cy - 2, cx - 1, cy + 2, cx - 10, cy, g); tri(cx + 1, cy - 2, cx + 1, cy + 2, cx + 10, cy, g);
      FC(cx, cy, 2, g); FC(cx + 7, cy - 7, 2, g);
      break;
    case M_SYSTEM:                                 // gear
      for (int k = 0; k < 8; k++) { float a = k * 45 * DEG_TO_RAD; FC(cx + lroundf(sinf(a) * 8), cy + lroundf(cosf(a) * 8), 2, g); }
      FC(cx, cy, 8, g); FC(cx, cy, 3, t);
      break;
    case M_ABOUT:                                  // i
      FC(cx, cy - 6, 2, g); FR(cx - 2, cy - 2, 4, 10, g);
      break;
  }
}

static void settingsMenu() {
  char b[24];
  uint32_t now = millis();
  setScroll = constrain(setScroll, 0, setScrollMax());
  for (int m = 0; m < N_MENU; m++) {
    int y = MENU_Y0 + m * MENU_RH - setScroll;
    if (y + MENU_RH <= HEAD_H || y >= MENU_Y1 + 6) continue;   // scrolled away (the header and tabs are drawn over)
    if (y > OY + BAND || y + MENU_RH < OY) continue;          // not in this band
    uint16_t vc = C_DIM;
    b[0] = 0;
    switch (m) {
      case M_DISPLAY:
        if (nightNow) snprintf(b, sizeof b, "NIGHT %d%%", nightPct);
        else if (autoBright) snprintf(b, sizeof b, "AUTO");
        else snprintf(b, sizeof b, "%d%%", brightPct);
        break;
      case M_LOOK: snprintf(b, sizeof b, "%s", THEMES[themeIdx].name); break;
      case M_MAP: snprintf(b, sizeof b, mapHeadUp ? "HEADING UP" : "NORTH UP"); break;
      case M_GPS:
        if (!val.gpsSeen) snprintf(b, sizeof b, "NO GPS");
        else { snprintf(b, sizeof b, val.fix ? "%d SATS  FIX" : "%d SATS", val.sats); if (val.fix) vc = C_GREEN; }
        break;
      case M_LINK: {
        bool link = lastGood && now - lastGood < STALE_MS;
        if (demo) { snprintf(b, sizeof b, "SIMULATION"); vc = C_SEG_LO; }
        else if (gaugePowKnown() && gaugePow.tempC > -128) {   // the gauge's chip temperature
          snprintf(b, sizeof b, "%s%d C", gaugePow.eco ? "ECO  " : "", gaugePow.tempC); vc = tempColor(gaugePow.tempC);
        }
        else if (link) { snprintf(b, sizeof b, val.ecu ? "ECU OK" : "GAUGE OK"); vc = C_GREEN; }
        else snprintf(b, sizeof b, "NO LINK");
        break;
      }
      case M_WIFI: if (aiMoving()) snprintf(b, sizeof b, "STOP FIRST"); break;
      case M_AI: snprintf(b, sizeof b, "%s", aiKeySaved() ? aiPickName() : "NO KEY"); if (!aiKeySaved()) vc = C_RED; break;
      case M_SYSTEM: if (demo) { snprintf(b, sizeof b, "SIM ON"); vc = C_SEG_LO; } break;
    }
    menuIcon(m, 8, y + (MENU_RH - 28) / 2);
    txt(UI_F, C_TITLE, MENU_NAME[m], 46, uiBase(y, MENU_RH), -1);
    if (b[0]) txt(UI_FS, vc, b, SW - 22, uiBase(y, MENU_RH) - 1, 1);
    txt(UI_F, C_DIM, ">", SW - 12, uiBase(y, MENU_RH), 0);
    if (m < N_MENU - 1) uiRowLine(46, y);
  }
  scrollBar(MENU_Y0);
}

void pageSettings() {
  if (setSub < 0) { settingsMenu(); return; }
  char b[24];
  if (setSub == SUB_ABOUT) { pageCredits(); uiBar(SUB_NAME[setSub]); return; }
  setScroll = constrain(setScroll, 0, setScrollMax());
  for (int n = 0; n < 10; n++) {
    int i = SET_ROWS[setSub][n];
    if (i == 255) break;
    int y = UI_LIST_Y + n * UI_RH - setScroll;
    if (y + UI_RH <= HEAD_H || y > OY + BAND || y + UI_RH < OY) continue;   // scrolled away / not in this band
    uint16_t vc = C_AMBER;
    switch (i) {
      case R_THEME: snprintf(b, sizeof b, "%s", THEMES[themeIdx].name); break;
      case R_BRIGHT: snprintf(b, sizeof b, "%d%%", brightPct); vc = autoBright || nightNow ? C_DIM : C_AMBER; break;
      case R_ABR: snprintf(b, sizeof b, autoBright ? "ON %d" : "OFF %d", (int)ldrAvg); break;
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
      case R_MAPDIR: snprintf(b, sizeof b, mapHeadUp ? "HEADING UP" : "NORTH UP"); break;
      case R_REC: snprintf(b, sizeof b, recOn ? "ON" : "OFF"); vc = recOn ? C_RED : C_AMBER; break;
      case R_ZOOM: snprintf(b, sizeof b, "%d", mapZ); break;
      case R_GPSPOS: snprintf(b, sizeof b, gpsPosShown ? "SHOWN" : "HIDDEN"); break;
      case R_AIMODEL: snprintf(b, sizeof b, "%s", aiPickName()); break;
      case R_GECO: if (gaugePowKnown()) snprintf(b, sizeof b, gaugePow.eco ? "ON" : "OFF"); else { snprintf(b, sizeof b, "--"); vc = C_DIM; } break;
      case R_GBT: if (gaugePowKnown()) snprintf(b, sizeof b, gaugePow.btAuto ? "AUTO OFF" : "ALWAYS"); else { snprintf(b, sizeof b, "--"); vc = C_DIM; } break;
      case R_GAP:
        if (!gaugePowKnown()) { snprintf(b, sizeof b, "--"); vc = C_DIM; }
        else if (gaugePow.apMin) snprintf(b, sizeof b, "OFF %d MIN", gaugePow.apMin); else snprintf(b, sizeof b, "AUTO");
        break;
      case R_GTEMP: case R_GLINK: case R_GPAIR: break;
      case R_AIMOOD: snprintf(b, sizeof b, "%s", aiMoodName()); break;
      case R_AIKEY: snprintf(b, sizeof b, aiKeySaved() ? "SET" : "NOT SET"); vc = aiKeySaved() ? C_GREEN : C_RED; break;
      case R_DIGITS: snprintf(b, sizeof b, "%s", DIGIT_STYLES[digitStyle]); break;
      case R_CARDS: snprintf(b, sizeof b, "%s", CARD_STYLES[cardStyle]); break;
      case R_CORNERS: snprintf(b, sizeof b, "%s", CORNER_STYLES[cornerStyle]); break;
      case R_TCAL: snprintf(b, sizeof b, touchCal ? "SET" : "NOT SET"); vc = touchCal ? C_GREEN : C_AMBER; break;
    }
    txt(UI_F, C_TITLE, SET_LABEL[i], 12, uiBase(y, UI_RH), -1);
    if (i == R_GTEMP || i == R_GLINK || i == R_GPAIR) {   // info row / a row that opens a page: no value box
      if (i == R_GPAIR) {                        // the gauge's name without "ThunderGauge-", then > (PAIR page)
        const char *g = myGauge ? myGaugeName : "NOT PAIRED";
        if (!strncmp(g, "ThunderGauge-", 13)) g += 13;
        txt(UI_F, myGauge ? C_AMBER : C_RED, g, SW - 28, uiBase(y, UI_RH), 1);
        txt(UI_F, C_DIM, ">", SW - 12, uiBase(y, UI_RH), 0);
      } else if (i == R_GTEMP) {
        bool k = gaugePowKnown() && gaugePow.tempC > -128;
        if (k) snprintf(b, sizeof b, "%d C  %d MHZ", gaugePow.tempC, gaugePow.cpuMhz); else snprintf(b, sizeof b, gaugePowKnown() ? "--" : "NO GAUGE");
        txt(UI_F, k ? tempColor(gaugePow.tempC) : C_DIM, b, SW - 12, uiBase(y, UI_RH), 1);
      } else txt(UI_F, C_DIM, ">", SW - 12, uiBase(y, UI_RH), 0);
      if (n < subRows(setSub) - 1) uiRowLine(12, y);
      continue;
    }
    int by = y + (UI_RH - UI_BOX_H) / 2;
    DRR(UI_BOX_X, by, UI_BOX_W, UI_BOX_H, RADI(6), C_BORD);
    if (i == R_THEME || i == R_NTH) {          // the theme's colours as a strip along the bottom of the box
      const Theme &t = THEMES[i == R_THEME ? themeIdx : nightThemeIdx];
      uint16_t sw[4] = {t.amber, t.title, t.segLo, t.red};
      int w = (UI_BOX_W - 28) / 4;
      for (int k = 0; k < 4; k++) FR(UI_BOX_X + 14 + k * w, by + UI_BOX_H - 6, w - 2, 3, sw[k]);
    }
    if (i == R_NIGHT && nightNow) FC(UI_BOX_X - 7, y + UI_RH / 2, 3, C_GREEN);   // night is on now
    txt(UI_F, C_DIM, "<", UI_BOX_X + 9, uiBase(by, UI_BOX_H), 0);
    txt(UI_F, C_DIM, ">", UI_BOX_X + UI_BOX_W - 9, uiBase(by, UI_BOX_H), 0);
    txt(UI_F, vc, b, UI_BOX_X + UI_BOX_W / 2, uiBase(by, UI_BOX_H) - ((i == R_THEME || i == R_NTH) ? 2 : 0), 0);
    if (n < subRows(setSub) - 1) uiRowLine(12, y);
  }
  if (setSub == SUB_LOOK) {   // preview of the look: one card with digits and a bar
    int x = 20, y = UI_LIST_Y + subRows(SUB_LOOK) * UI_RH + 8 - setScroll, w = 200, h = 58;
    if (y < OY + BAND && y + h > OY) {
      card(x, y, w, h, "PREVIEW");
      seg7("1,234", x + w - 12, y + 24, 22, C_AMBER, C_GHOST, 1);
      seg7("88", x + 64, y + 24, 22, C_RED, C_GHOST, 1);
      segBar(x + 10, x + w - 10, y + h - 9, 5, 20, 0.7f, C_SEG_LO, C_SEG_HI, C_OFF, false);
    }
  }
  scrollBar(UI_LIST_Y);
  uiBar(SUB_NAME[setSub]);
}

bool settingsTap(int x, int y) {
  if (page != PAGE_SET) return false;
  if (setSub < 0) {                                  // the menu: open a sub-page or another page
    if (y < MENU_Y0 || y >= MENU_Y1) return false;
    switch ((y - MENU_Y0 + setScroll) / MENU_RH) {
      case M_DISPLAY: setSub = SUB_DISPLAY; setScroll = 0; break;
      case M_LOOK: setSub = SUB_LOOK; setScroll = 0; break;
      case M_MAP: setSub = SUB_MAP; setScroll = 0; break;
      case M_SYSTEM: setSub = SUB_SYSTEM; setScroll = 0; break;
      case M_AI: aiPrefsPeek(); setSub = SUB_AI; setScroll = 0; break;
      case M_ABOUT: setSub = SUB_ABOUT; setScroll = 0; break;
      case M_GPS: page = PAGE_GPS; break;
      case M_LINK: setSub = SUB_GAUGE; setScroll = 0; break;
      case M_WIFI: aiWifiOpen(); break;
    }
    return true;
  }
  if (uiBarHit(x, y)) { setSub = -1; setScroll = 0; return true; }   // "<" bar: back to the menu
  if (y < UI_LIST_Y) return true;                    // the title label: nothing to tap
  if (setSub == SUB_ABOUT) return true;              // ABOUT: nothing to tap
  if (y < UI_LIST_Y || y >= UI_LIST_Y1) return false;
  int n = (y - UI_LIST_Y + setScroll) / UI_RH;
  if (n >= subRows(setSub)) return true;
  int i = SET_ROWS[setSub][n];
  int d = x >= UI_BOX_X && x < UI_BOX_X + 36 ? -1 : 1;   // "<" end = back, anywhere else = next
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
    case R_MAPDIR: mapHeadUp = !mapHeadUp; mapLoaded = false; break;
    case R_REC: recToggle(); return true;
    case R_ZOOM: mapZoomNext(); return true;
    case R_GPSPOS: gpsPosShown = !gpsPosShown; prefs.putBool("gpspos", gpsPosShown); return true;
    case R_AIMODEL: aiPickNext(d); return true;
    case R_AIMOOD: aiMoodNext(d); return true;
    case R_AIKEY: aiKeyOpen(); return true;
    case R_GLINK: page = PAGE_LINK; return true;
    case R_GPAIR: page = PAGE_PAIR; return true;
    case R_GTEMP: return true;
    case R_GECO: case R_GBT: case R_GAP: {         // gauge settings: only once the gauge has said what it has now
      if (!gaugePowKnown()) return true;
      uint8_t e = gaugePow.eco, bt = gaugePow.btAuto, ap = gaugePow.apMin;
      if (i == R_GECO) e = !e;
      else if (i == R_GBT) bt = !bt;
      else { int k = 0; while (k < 3 && GAP_MIN[k] != ap) k++; ap = GAP_MIN[(k + d + 4) % 4]; }
      gaugePowSend(e, bt, ap);
      return true;
    }
    case R_DIGITS: digitStyle = cyc(digitStyle, d, N_DIGITS); break;
    case R_CARDS: cardStyle = cyc(cardStyle, d, N_CARDSTY); break;
    case R_CORNERS: cornerStyle = cyc(cornerStyle, d, N_CORNERS); break;
    case R_TCAL: calStep = 0; page = PAGE_CAL; return true;
  }
  settingsSave();
  backlightUpdate(true);
  return true;
}
