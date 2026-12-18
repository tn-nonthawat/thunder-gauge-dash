#pragma once
// Ride tab layouts (SETTINGS > LOOK > RIDE LAYOUT), included from cyd_gauge_lcd.ino after rideClassic().
// All use the screen area between the header (y 36) and the tab bar (y 292), and the theme colours.

static void rpmText(char *b, size_t n, bool on) {   // "4,500" with the comma room kept below 1,000 ('_')
  int r = on ? (int)lroundf(val.rpm) : -1;
  char d5[8];
  if (r >= 0) snprintf(d5, sizeof d5, "%5d", min(r, 99999)); else strcpy(d5, "    -");
  snprintf(b, n, "%c%c%c%c%c%c", d5[0], d5[1], r >= 1000 ? ',' : '_', d5[2], d5[3], d5[4]);
}
static uint16_t ectColor(bool on) { return !on ? C_OFF : val.eot >= EOT_CRIT ? C_RED : C_AMBER; }
static uint16_t battColor(bool on) { return !on ? C_OFF : (val.batt < BATT_LOW || val.batt > BATT_HIGH) ? C_RED : C_AMBER; }
static uint16_t barColor(float f, float redFrom, bool lit) {
  if (f >= redFrom) return lit ? C_RED : C_RED_OFF;
  return lit ? lerp565(C_SEG_LO, C_SEG_HI, f / min(1.0f, redFrom)) : C_OFF;
}
// ---- value cards the rider picks: tap a card on the Ride tab = the next value (not one already on another card).
// Layouts with such cards: CIRCUIT (6), PRO (6), ANALOG (3), RACE (3). Saved per layout as "rv<layout>".
// in order of importance (the order a tap goes through), as the phone's sensor tab
enum { RV_RPM, RV_SPEED, RV_ECT, RV_BATT, RV_TPS, RV_O2, RV_TRIM, RV_INJ, RV_IGT, RV_MAP, RV_IAT, RV_TPSV, RV_ECTV, RV_N };
const int RV_SLOTS = 6;
uint8_t rideSel[7][RV_SLOTS] = {                        // first values: by importance, after what the layout already shows big
  {RV_ECT, RV_BATT, RV_TPS, RV_O2, RV_TRIM, RV_INJ},     // 0 CIRCUIT (rpm and speed are big)
  {RV_ECT, RV_BATT, RV_TPS, RV_O2, RV_TRIM, RV_INJ},     // 1 ANALOG (first 3)
  {RV_ECT, RV_BATT, RV_TPS, RV_O2, RV_TRIM, RV_INJ},     // 2 MINIMAL (no cards)
  {RV_SPEED, RV_ECT, RV_BATT, RV_O2, RV_TRIM, RV_INJ},   // 3 RACE (first 3; rpm big, TPS / INJ bars)
  {RV_ECT, RV_BATT, RV_TPS, RV_O2, RV_TRIM, RV_INJ},     // 4 BARS (no cards)
  {RV_ECT, RV_BATT, RV_TPS, RV_O2, RV_TRIM, RV_INJ},     // 5 PRO
  {RV_ECT, RV_BATT, RV_TPS, RV_O2, RV_TRIM, RV_INJ}};    // 6 RETRO (no cards)
const int RV_COUNT[7] = {6, 3, 0, 3, 0, 6, 0};
struct RideBox { int16_t x, y, w, h; } rideBox[RV_SLOTS];  // where the open layout drew its cards (for taps)
struct RideVal { char t[8]; const char *u; char v[12]; uint16_t c; bool deg; float bar; };
static void rideVal(int id, RideVal &r) {
  bool on = val.ecu;
  static const char *const T[RV_N] = {"RPM", "KM/H", "ECT", "BATT", "TPS", "O2", "TRIM", "INJ", "IGT", "MAP", "IAT", "TPS V", "ECT V"};
  static const char *const U[RV_N] = {"", "GPS", "C", "V", "%", "V", "%", "ms", "", "kPa", "C", "V", "V"};
  snprintf(r.t, sizeof r.t, "%s", T[id]); r.u = U[id];
  r.deg = id == RV_ECT || id == RV_IGT || id == RV_IAT; r.bar = -1;
  bool ok = on;
  float x = 0; const char *f = "%d";
  switch (id) {
    case RV_TPS: x = val.tps; r.bar = val.tps / 100; break;
    case RV_ECT: x = val.eot; break;
    case RV_BATT: ok = on && val.batt > 0; x = val.batt; f = "%.1f"; break;
    case RV_INJ: x = val.inj; f = "%.2f"; break;
    case RV_IGT: x = val.igt; break;
    case RV_O2: ok = on && val.o2ok; x = val.o2; f = "%.2f"; break;
    case RV_RPM: x = val.rpm; break;
    case RV_SPEED: ok = !isnan(val.speed); x = val.speed; break;   // GPS: works with the ECU off
    case RV_TRIM: ok = on && !isnan(val.trim); x = val.trim; f = "%.1f"; break;
    case RV_MAP: ok = on && !isnan(val.map); x = val.map; break;
    case RV_IAT: ok = on && !isnan(val.iat); x = val.iat; break;
    case RV_TPSV: ok = on && !isnan(val.tpsV); x = val.tpsV; f = "%.2f"; break;
    case RV_ECTV: ok = on && !isnan(val.ectV); x = val.ectV; f = "%.2f"; break;
  }
  if (!ok) { strcpy(r.v, "-"); r.c = C_OFF; r.bar = -1; return; }
  if (f[1] == 'd') snprintf(r.v, sizeof r.v, f, (int)lroundf(x)); else snprintf(r.v, sizeof r.v, f, x);
  r.c = id == RV_ECT ? ectColor(on) : id == RV_BATT ? battColor(on) : id == RV_RPM && val.rpm >= RPM_RED ? C_RED : C_AMBER;
}
static void rideSlot(int k, int x, int y, int w, int h, RideVal &r) {   // the value for card k, and remember where it is
  rideBox[k] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
  rideVal(rideSel[layoutIdx][k], r);
}
void rideSelLoad() {
  for (int l = 0; l < 7; l++) {
    char key[6]; snprintf(key, sizeof key, "rv%d", l);
    uint8_t t[RV_SLOTS];
    if (prefs.getBytes(key, t, sizeof t) != sizeof t) continue;
    bool good = true;
    for (int i = 0; i < RV_SLOTS; i++) if (t[i] >= RV_N) good = false;
    if (good) memcpy(rideSel[l], t, sizeof t);
  }
}
bool rideTap(int x, int y) {
  int n = RV_COUNT[layoutIdx];
  if (page != 0) return false;
  for (int k = 0; k < n; k++) {
    const RideBox &b = rideBox[k];
    if (x < b.x || x >= b.x + b.w || y < b.y || y >= b.y + b.h) continue;
    uint8_t *sel = rideSel[layoutIdx], id = sel[k];
    for (int step = 0; step < RV_N; step++) {
      id = (id + 1) % RV_N;
      bool used = false;
      for (int i = 0; i < n; i++) if (i != k && sel[i] == id) used = true;
      if (!used) break;
    }
    sel[k] = id;
    char key[6]; snprintf(key, sizeof key, "rv%d", layoutIdx);
    prefs.putBytes(key, sel, RV_SLOTS);
    return true;
  }
  return false;
}
static const char *rideTitle(char *b, size_t n, const RideVal &r) {   // "ECT C" for the small cards with no unit line
  if (r.u[0]) snprintf(b, n, "%s %s", r.t, r.u); else snprintf(b, n, "%s", r.t);
  return b;
}

// small card: title on top, number right-aligned under it
static void miniCard(int x, int y, int w, int h, const char *title, const char *v, uint16_t c) {
  card(x, y, w, h, title);
  seg7(v, x + w - 8, y + 22, h - 28, c, C_GHOST, 1);
}
// rpm as a row of blocks, red over the red zone
static void rpmStrip(int x0, int x1, int y, int h, int n, bool on) {
  float pitch = (float)(x1 - x0) / n;
  for (int i = 0; i < n; i++) {
    int a = x0 + (int)lroundf(i * pitch), b = x0 + (int)lroundf((i + 1) * pitch) - 2;
    float f = (i + 0.5f) / n;
    FR(a, y, max(1, b - a), h, barColor(f, (float)RPM_RED / RPM_SCALE, on && f * RPM_SCALE <= val.rpm + RPM_SCALE / n / 2));
  }
}

// ---- ANALOG: round dial with a needle, speed in the middle
void rideAnalog() {
  bool on = val.ecu;
  char b[16];
  const float CX = 120, CY = 146, R = 96, A0 = 135, A1 = 405;    // degrees, y down: 135 = bottom left, clockwise
  auto ang = [&](float rpm) { return (A0 + constrain(rpm / RPM_SCALE, 0.0f, 1.0f) * (A1 - A0)) * DEG_TO_RAD; };
  // lit ring outside the ticks
  const int N = 54;
  for (int i = 0; i < N; i++) {
    float f = (i + 0.5f) / N, a0 = ang(i * (float)RPM_SCALE / N) + 0.012f, a1 = ang((i + 1) * (float)RPM_SCALE / N) - 0.012f;
    bool lit = on && f * RPM_SCALE <= val.rpm + RPM_SCALE / N / 2;
    uint16_t c = barColor(f, (float)RPM_RED / RPM_SCALE, lit);
    float r0 = R + 2, r1 = R + 9;
    quad(CX + cosf(a0) * r0, CY + sinf(a0) * r0, CX + cosf(a0) * r1, CY + sinf(a0) * r1,
         CX + cosf(a1) * r1, CY + sinf(a1) * r1, CX + cosf(a1) * r0, CY + sinf(a1) * r0, c);
  }
  // ticks every 250 rpm, numbers every 1000
  for (int i = 0; i <= RPM_SCALE / 250; i++) {
    float v = i * 250.0f, a = ang(v), c = cosf(a), s = sinf(a);
    bool major = i % 4 == 0, mid = i % 2 == 0;
    float r0 = major ? R - 13 : mid ? R - 8 : R - 4, w = major ? 1.4f : 0.6f;
    uint16_t col = v >= RPM_RED ? C_RED : major ? C_SCALE : C_BORD;
    quad(CX + c * r0 - s * w, CY + s * r0 + c * w, CX + c * R - s * w, CY + s * R + c * w,
         CX + c * R + s * w, CY + s * R - c * w, CX + c * r0 + s * w, CY + s * r0 - c * w, col);
    if (major) {
      snprintf(b, sizeof b, "%d", (int)(v / 1000));
      txt(u8g2_font_helvB10_tr, v >= RPM_RED ? C_RED : C_SCALE, b, CX + c * (R - 24), CY + s * (R - 24) + 5, 0);
    }
  }
  // rpm number above the hub, speed under it
  rpmText(b, sizeof b, on);
  seg7(b, CX, CY - 52, 18, on ? C_AMBER : C_OFF, C_GHOST, 0);
  txt(u8g2_font_helvB08_tr, C_TITLE, "rpm", CX, CY - 22, 0);
  bool sp = !isnan(val.speed);
  if (sp) snprintf(b, sizeof b, "%3d", (int)lroundf(val.speed)); else strcpy(b, " --");
  seg7(b, CX, CY + 20, 32, sp ? C_AMBER : C_OFF, C_GHOST, 0);
  txt(u8g2_font_helvB08_tr, sp ? C_AMBER : C_TITLE, "km/h", CX, CY + 66, 0);
  // needle over everything, then the hub
  float a = ang(on ? val.rpm : 0), c = cosf(a), s = sinf(a);
  uint16_t nc = on && val.rpm >= RPM_RED ? C_RED : C_SEG_HI;
  tri(CX + c * (R - 6), CY + s * (R - 6), CX - s * 4 - c * 14, CY + c * 4 - s * 14, CX + s * 4 - c * 14, CY - c * 4 - s * 14, nc);
  FC(CX, CY, 9, C_BORD);
  FC(CX, CY, 5, C_BG);
  // three picked values along the bottom (ECT, battery, throttle at first): tap one to change it
  const int MX[3] = {4, 83, 161}, MW[3] = {75, 74, 75};
  for (int k = 0; k < 3; k++) {
    RideVal r; char t[16];
    rideSlot(k, MX[k], 240, MW[k], 48, r);
    miniCard(MX[k], 240, MW[k], 48, rideTitle(t, sizeof t, r), r.v, r.c);
  }
}

// ---- MINIMAL: huge speed, rpm under it, a thin rpm strip, two small values
void rideMinimal() {
  bool on = val.ecu;
  char b[16];
  bool sp = !isnan(val.speed);
  if (sp) snprintf(b, sizeof b, "%3d", (int)lroundf(val.speed)); else strcpy(b, " --");
  seg7(b, 120, 52, 104, sp ? C_AMBER : C_OFF, C_GHOST, 0);
  txt(u8g2_font_helvB12_tr, C_TITLE, "km/h", 120, 178, 0);
  rpmText(b, sizeof b, on);
  uint16_t rc = !on ? C_OFF : val.rpm >= RPM_RED ? C_RED : C_AMBER;
  seg7(b, 120, 190, 40, rc, C_GHOST, 0);
  rpmStrip(8, 234, 240, 8, 30, on);
  txt(u8g2_font_helvB08_tr, C_TITLE, "rpm", 120, 260, 0);
  if (on) snprintf(b, sizeof b, "ECT %d C", (int)lroundf(val.eot)); else strcpy(b, "ECT -");
  txt(u8g2_font_helvB12_tr, ectColor(on) == C_OFF ? C_DIM : ectColor(on), b, 8, 282, -1);
  if (on && val.batt > 0) snprintf(b, sizeof b, "%.1f V", val.batt); else strcpy(b, "- V");
  txt(u8g2_font_helvB12_tr, battColor(on) == C_OFF ? C_DIM : battColor(on), b, 232, 282, 1);
}

// ---- RACE: shift lights across the top, big rpm, three cards, throttle and injection bars
void rideRace() {
  bool on = val.ecu;
  char b[16];
  const int NB = 12;
  bool shift = on && val.rpm >= RPM_RED, blink = (millis() / 110) % 2;
  for (int i = 0; i < NB; i++) {
    int x = 6 + i * 19;
    float at = RPM_RED * (0.55f + 0.45f * i / (NB - 1));      // lights from 55 % of the red line up
    bool lit = on && val.rpm >= at;
    uint16_t c = i < 5 ? C_GREEN : i < 9 ? C_SEG_HI : C_RED;
    uint16_t off = i < 5 ? C_GRN_OFF : i < 9 ? C_OFF : C_RED_OFF;
    if (shift) c = blink ? C_RED : C_RED_OFF;
    FRR(x, 42, 16, 22, RADI(3), shift || lit ? c : off);
  }
  rpmText(b, sizeof b, on);
  seg7(b, 120, 74, 58, !on ? C_OFF : shift ? C_RED : C_AMBER, C_GHOST, 0);
  txt(u8g2_font_helvB08_tr, C_TITLE, "RPM", 120, 146, 0);
  {                                          // three picked values (speed, ECT, battery at first): tap one to change it
    const int MX[3] = {4, 83, 161}, MW[3] = {75, 74, 75};
    for (int k = 0; k < 3; k++) {
      RideVal r; char t[16];
      rideSlot(k, MX[k], 154, MW[k], 58, r);
      miniCard(MX[k], 154, MW[k], 58, rideTitle(t, sizeof t, r), r.v, r.c);
    }
  }
  txt(u8g2_font_helvB08_tr, C_TITLE, "TPS", 8, 230, -1);
  if (on) { snprintf(b, sizeof b, "%d %%", (int)lroundf(val.tps)); txt(u8g2_font_helvB08_tr, C_AMBER, b, 232, 230, 1); }
  segBar(8, 234, 234, 14, 24, on ? val.tps / 100 : 0, C_SEG_LO, C_SEG_HI, C_OFF, false);
  txt(u8g2_font_helvB08_tr, C_TITLE, "INJ", 8, 264, -1);
  if (on) { snprintf(b, sizeof b, "%.2f ms", val.inj); txt(u8g2_font_helvB08_tr, C_AMBER, b, 232, 264, 1); }
  segBar(8, 234, 268, 14, 24, on ? val.inj / INJ_SCALE : 0, C_SEG_LO, C_SEG_HI, C_OFF, false);
}

// ---- BARS: five vertical bar meters side by side
static void vBar(int x, int w, int y0, int y1, int n, float frac, float redFrom, bool allRed) {
  float pitch = (float)(y1 - y0) / n;
  int lit = (int)lroundf(constrain(frac, 0.0f, 1.0f) * n);
  for (int i = 0; i < n; i++) {          // i = 0 at the bottom
    int b = y1 - (int)lroundf(i * pitch), t = y1 - (int)lroundf((i + 1) * pitch) + 2;
    float f = (i + 0.5f) / n;
    uint16_t c = allRed && i < lit ? C_RED : barColor(f, redFrom, i < lit);
    FR(x, t, w, max(1, b - t), c);
  }
}
void rideBars() {
  bool on = val.ecu;
  char b[16];
  bool sp = !isnan(val.speed);
  struct Col { const char *name, *unit; float frac, redFrom; bool allRed; bool ok; } C[5] = {
    {"RPM", "x1000", on ? val.rpm / RPM_SCALE : 0, (float)RPM_RED / RPM_SCALE, false, on},
    {"TPS", "%", on ? val.tps / 100 : 0, 2, false, on},
    {"KM/H", "GPS", sp ? val.speed / 120 : 0, 2, false, sp},
    {"ECT", "C", on ? val.eot / 150 : 0, (float)EOT_HOT / 150, false, on},
    {"BATT", "V", on ? (val.batt - 10) / 6 : 0, 2, on && (val.batt < BATT_LOW || val.batt > BATT_HIGH), on && val.batt > 0},
  };
  for (int i = 0; i < 5; i++) {
    int x = 4 + i * 47, w = 44;
    txt(u8g2_font_helvB08_tr, C_TITLE, C[i].name, x + w / 2, 52, 0);
    vBar(x + 6, w - 12, 58, 248, 24, C[i].frac, C[i].redFrom, C[i].allRed);
    if (!C[i].ok) strcpy(b, "-");
    else if (i == 0) snprintf(b, sizeof b, "%.1f", val.rpm / 1000);
    else if (i == 1) snprintf(b, sizeof b, "%d", (int)lroundf(val.tps));
    else if (i == 2) snprintf(b, sizeof b, "%d", (int)lroundf(val.speed));
    else if (i == 3) snprintf(b, sizeof b, "%d", (int)lroundf(val.eot));
    else snprintf(b, sizeof b, "%.1f", val.batt);
    uint16_t c = !C[i].ok ? C_DIM : C[i].allRed || C[i].frac >= C[i].redFrom ? C_RED : C_AMBER;
    txt(u8g2_font_helvB10_tr, c, b, x + w / 2, 266, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, C[i].unit, x + w / 2, 282, 0);
  }
}

// ---- PRO: part dial with needle, speed box, big rpm, throttle / O2 history, six bevel cards, frame
// (made after a race dash picture; looks best with the INFERNO theme)
const int HIST_N = 113;                     // 2 px per point across the chart
// chart history for every channel (0..100 = bottom..top of the chart); the charts show two of them, picked by
// tapping the chart: left half = line A, right half = line B (saved as "chA" / "chB")
const char *const CH_NAME[] = {"TPS", "RPM", "O2", "INJ", "IGT", "ECT", "BATT", "SPEED", "TRIM"};
const int N_CH = sizeof CH_NAME / sizeof CH_NAME[0];
uint8_t hist[N_CH][HIST_N];
int histHead = 0, chA = 0, chB = 2;
static float chValue(int c) {            // 0..100, or -1 = no value
  bool on = val.ecu;
  switch (c) {
    case 0: return on ? val.tps : -1;
    case 1: return on ? val.rpm * 100 / RPM_SCALE : -1;
    case 2: return on ? val.o2 * 100 : -1;
    case 3: return on ? val.inj * 100 / INJ_SCALE : -1;
    case 4: return on ? val.igt * 100 / IGT_SCALE : -1;
    case 5: return on ? val.eot * 100 / 150 : -1;
    case 6: return on && val.batt > 0 ? (val.batt - 10) * 100 / 6 : -1;
    case 7: return isnan(val.speed) ? -1 : val.speed * 100 / 120;
    case 8: return on && !isnan(val.trim) ? (val.trim + TRIM_SCALE) * 100 / (2 * TRIM_SCALE) : -1;
  }
  return -1;
}
void histSample(uint32_t now) {          // from loop(): every 150 ms, about 17 s across the chart
  static uint32_t at = 0;
  if (now - at < 150) return;
  at = now;
  for (int c = 0; c < N_CH; c++) {
    float v = chValue(c);
    hist[c][histHead] = v < 0 ? 0 : (uint8_t)constrain(lroundf(v), 0, 100);
  }
  histHead = (histHead + 1) % HIST_N;
}
void chartLoad() {
  chA = min((int)prefs.getUChar("chA", 0), N_CH - 1);
  chB = min((int)prefs.getUChar("chB", 2), N_CH - 1);
  if (chB == chA) chB = (chA + 1) % N_CH;
}
// the chart area of the open Ride layout (PRO, CLASSIC)
static bool chartRect(int &x0, int &y0, int &x1, int &y1) {
  if (layoutIdx == 5) { x0 = 8; y0 = 190; x1 = 236; y1 = 226; return true; }
  if (layoutIdx == 0) { x0 = 8; y0 = 118; x1 = 232; y1 = 170; return true; }
  return false;
}
bool chartTap(int x, int y) {
  int x0, y0, x1, y1;
  if (page != 0 || !chartRect(x0, y0, x1, y1) || x < x0 || x > x1 || y < y0 || y > y1) return false;
  bool a = x < (x0 + x1) / 2;
  int &c = a ? chA : chB, other = a ? chB : chA;
  do c = (c + 1) % N_CH; while (c == other);
  prefs.putUChar("chA", chA); prefs.putUChar("chB", chB);
  return true;
}
#define H_TPS RGB565(255, 215, 0)   // line A (yellow)
#define H_O2  RGB565(0, 200, 255)   // line B (cyan)
static void proLine(float x0, float y0, float x1, float y1, uint16_t c) {
  G->drawLine(lroundf(x0), lroundf(y0) - OY, lroundf(x1), lroundf(y1) - OY, c);
}
static void proCard(int x, int y, int w, int h, const char *title, const char *unit, const char *v, uint16_t c, float bar, int cbl = 0) {
  bevelBox(x, y, w, h, 6, C_BORD, TH->pillOff, true, cbl);
  txt(u8g2_font_helvB08_tr, C_TITLE, title, x + 7, y + 12, -1);
  txt(u8g2_font_5x7_tr, C_DIM, unit, x + 7, y + 22, -1);
  seg7(v, x + w - 6, y + 5, 17, c, C_GHOST, 1);
  if (bar >= 0) {
    FR(x + 7, y + h - 4, w - 20, 2, C_OFF);
    FR(x + 7, y + h - 4, (int)((w - 20) * constrain(bar, 0.0f, 1.0f)), 2, C_SEG_HI);
  }
}
void ridePro() {
  bool on = val.ecu;
  char b[16];
  // frame with cut corners, red on the left fading to orange on the right
  {
    const int x0 = 1, y0 = 38, x1 = 238, y1 = 290, c = 9;
    int X[8] = {x0 + c, x1 - c, x1, x1, x1 - c, x0, x0, x0}, Y[8] = {y0, y0, y0 + c, y1 - c, y1, y1, y1, y0 + c};   // bottom left square: the INJ card sits in that corner
    for (int i = 0; i < 8; i++) {
      int j = (i + 1) % 8;
      proLine(X[i], Y[i], X[j], Y[j], lerp565(C_RED, C_SEG_LO, (X[i] + X[j]) / 2.0f / SW));
    }
  }
  // dial: 135 deg (down left) clockwise to 360 deg (right): rim, red zone, ticks, numbers
  const float CX = 96, CY = 128, R = 82, A0 = 135, A1 = 360;   // x 96: room for the speed box
  auto ang = [&](float rpm) { return (A0 + constrain(rpm / RPM_SCALE, 0.0f, 1.0f) * (A1 - A0)) * DEG_TO_RAD; };
  for (int i = 0; i < 60; i++) {
    float a0 = (A0 + i * (A1 - A0) / 60) * DEG_TO_RAD, a1 = (A0 + (i + 1) * (A1 - A0) / 60) * DEG_TO_RAD;
    for (int k = 0; k < 2; k++)
      proLine(CX + cosf(a0) * (R + 3 + k), CY + sinf(a0) * (R + 3 + k), CX + cosf(a1) * (R + 3 + k), CY + sinf(a1) * (R + 3 + k), C_SCALE);
  }
  for (int i = 0; i < 24; i++) {
    float v0 = RPM_RED + (RPM_SCALE - RPM_RED) * i / 24.0f, v1 = RPM_RED + (RPM_SCALE - RPM_RED) * (i + 1) / 24.0f;
    float a0 = ang(v0), a1 = ang(v1), r0 = R - 7, r1 = R + 1;
    quad(CX + cosf(a0) * r0, CY + sinf(a0) * r0, CX + cosf(a0) * r1, CY + sinf(a0) * r1,
         CX + cosf(a1) * r1, CY + sinf(a1) * r1, CX + cosf(a1) * r0, CY + sinf(a1) * r0, C_RED_OFF);
  }
  for (int i = 0; i <= RPM_SCALE / 250; i++) {
    float v = i * 250.0f, a = ang(v), c = cosf(a), s = sinf(a);
    bool major = i % 4 == 0, mid = i % 2 == 0;
    float r0 = major ? R - 12 : mid ? R - 7 : R - 4, w = major ? 1.3f : 0.5f;
    uint16_t col = v >= RPM_RED ? C_RED : C_SCALE;
    quad(CX + c * r0 - s * w, CY + s * r0 + c * w, CX + c * R - s * w, CY + s * R + c * w,
         CX + c * R + s * w, CY + s * R - c * w, CX + c * r0 + s * w, CY + s * r0 - c * w, col);
    if (major) {
      snprintf(b, sizeof b, "%d", (int)(v / 1000));
      txt(u8g2_font_helvB10_tr, v >= RPM_RED ? C_RED : C_SCALE, b, CX + c * (R - 22), CY + s * (R - 22) + 5, 0);
    }
  }
  txt(u8g2_font_helvB08_tr, C_TITLE, "x1000 RPM", CX + 6, CY - 22, 0);
  // speed box at the top right (the picture has a gear there; the ECU doesn't send one)
  // x 174..233, y 43..100, 5 px inside the frame all round: the top right corner is cut parallel to the frame's
  // corner, the bottom left corner is cut away from the dial rim. Wide enough for "100" at full size.
  {
    const int x0 = 174, y0 = 43, x1 = 233, y1 = 100, c1 = 5, c2 = 16;
    int X[6] = {x0, x1 - c1, x1, x1, x0 + c2, x0}, Y[6] = {y0, y0, y0 + c1, y1, y1, y1 - c2};
    for (int i = 0; i < 6; i++) proLine(X[i], Y[i], X[(i + 1) % 6], Y[(i + 1) % 6], C_RED);
  }
  bool sp = !isnan(val.speed);
  if (sp) snprintf(b, sizeof b, "%d", (int)lroundf(val.speed)); else strcpy(b, "--");
  seg7(b, 205, 50, 26, sp ? C_SEG_HI : C_OFF, C_GHOST, 0);
  txt(u8g2_font_helvB08_tr, C_TITLE, "KM/H", 207, 94, 0);
  // big rpm under the dial's right end
  int r = on ? (int)lroundf(val.rpm) : -1;
  if (r >= 0) snprintf(b, sizeof b, "%5d", min(r, 99999)); else strcpy(b, "    -");
  seg7(b, 206, 150, 26, !on ? C_OFF : val.rpm >= RPM_RED ? C_RED : C_AMBER, C_GHOST, 1);
  txt(u8g2_font_helvB08_tr, C_TITLE, "RPM", 234, 176, 1);
  // needle with a glow, then the hub
  {
    float a = ang(on ? val.rpm : 0), c = cosf(a), s = sinf(a);
    tri(CX + c * (R - 4), CY + s * (R - 4), CX - s * 6 - c * 10, CY + c * 6 - s * 10, CX + s * 6 - c * 10, CY - c * 6 - s * 10, C_RED_OFF);
    tri(CX + c * (R - 6), CY + s * (R - 6), CX - s * 3 - c * 10, CY + c * 3 - s * 10, CX + s * 3 - c * 10, CY - c * 3 - s * 10, C_RED);
    FC(CX, CY, 12, C_RED_OFF);
    FC(CX, CY, 9, C_BG);
  }
  // history chart: throttle (filled) and O2, newest on the right
  {
    const int x0 = 8, y0 = 190, x1 = 236, y1 = 226, c = 30, hh = y1 - y0 - 16;   // lines stay under the legend
    if (y1 >= OY && y0 <= OY + BAND) {
      for (int k = 0; k < HIST_N; k++) {
        int i = (histHead + k) % HIST_N, x = x1 - 2 - (HIST_N - 1 - k) * 2;
        int top = y1 - 2 - hist[chA][i] * hh / 100, cut = c - (x - x0);   // stay under the cut corner
        if (cut > 0) top = max(top, y0 + cut + 1);
        if (top < y1 - 1) VL(x, top, y1 - 1 - top, TH->pillOff);
      }
      for (int k = 1; k < HIST_N; k++) {
        int i = (histHead + k) % HIST_N, p = (histHead + k - 1) % HIST_N, x = x1 - 2 - (HIST_N - 1 - k) * 2;
        if (x - 2 - x0 < c) continue;
        proLine(x - 2, y1 - 2 - hist[chA][p] * hh / 100, x, y1 - 2 - hist[chA][i] * hh / 100, H_TPS);
        proLine(x - 2, y1 - 2 - hist[chB][p] * hh / 100, x, y1 - 2 - hist[chB][i] * hh / 100, H_O2);
      }
      proLine(x0, y1, x0, y0 + c, C_RED); proLine(x0, y0 + c, x0 + c, y0, C_RED);
      proLine(x0 + c, y0, x1, y0, C_SEG_HI); proLine(x1, y0, x1, y1, C_SEG_HI); proLine(x0, y1, x1, y1, C_SEG_HI);
      // legend on dark patches over the lines: line A at the left (tap the left half to change it), B at the right
      int lx = x0 + c + 4, wa = txtW(u8g2_font_helvB08_tr, CH_NAME[chA]), wb = txtW(u8g2_font_helvB08_tr, CH_NAME[chB]);
      FR(lx, y0 + 2, wa + 16, 11, C_BG);
      FR(lx + 2, y0 + 6, 7, 3, H_TPS);
      txt(u8g2_font_helvB08_tr, C_SCALE, CH_NAME[chA], lx + 12, y0 + 11, -1);
      int rx = x1 - 4 - wb - 14;
      FR(rx, y0 + 2, wb + 16, 11, C_BG);
      FR(rx + 2, y0 + 6, 7, 3, H_O2);
      txt(u8g2_font_helvB08_tr, C_SCALE, CH_NAME[chB], rx + 12, y0 + 11, -1);
    }
  }
  // six cards
  const int W = 76, H = 28, X[3] = {4, 82, 160}, Y[2] = {230, 261};   // picked values: tap one to change it
  for (int k = 0; k < 6; k++) {
    RideVal r;
    rideSlot(k, X[k % 3], Y[k / 3], W, H, r);
    proCard(X[k % 3], Y[k / 3], W, H, r.t, r.u[0] ? r.u : r.deg ? "deg" : "", r.v, r.c, r.bar >= 0 ? r.bar : -1);
  }
  (void)on; (void)b;
}

// ---- CLASSIC (new): gradient rpm sweep, big rpm, speed box, live telemetry chart, six value rows
// (made after a green / magenta race dash picture; looks best with the TOXIC theme. The first CLASSIC is now RETRO.)
#define C2_TPS RGB565(150, 255, 60)    // chart: green throttle
#define C2_O2  RGB565(200, 80, 255)    //        purple O2
static uint16_t sweepColor(float f) {  // green -> orange -> red along the sweep
  const uint16_t G0 = RGB565(110, 230, 60), G1 = RGB565(255, 150, 30), G2 = RGB565(235, 30, 50);
  return f < 0.5f ? lerp565(G0, G1, f * 2) : lerp565(G1, G2, (f - 0.5f) * 2);
}
// sweep path: quarter arc from the left, up, then straight to the right
// band y 44..60 along the top, its left end stops at y 114 (the chart starts at 118)
const float SW_CX = 78, SW_CY = 114, SW_RO = 70, SW_RI = 54, SW_A0 = 180, SW_A1 = 270, SW_ST = 98;
const float SW_LARC = (SW_RO + SW_RI) / 2 * (SW_A1 - SW_A0) * DEG_TO_RAD, SW_LTOT = SW_LARC + SW_ST;
static void sweepPt(float s, float r, float &x, float &y) {
  if (s <= SW_LARC) {
    float a = (SW_A0 + s / SW_LARC * (SW_A1 - SW_A0)) * DEG_TO_RAD;
    x = SW_CX + r * cosf(a); y = SW_CY + r * sinf(a);
  } else { x = SW_CX + (s - SW_LARC); y = SW_CY - r; }
}
// value card: cut corners, label and unit on the left, number in the theme's digit style on the right
static void valBox(int x, int y, int w, int h, const char *label, const char *v, uint16_t c, const char *unit, bool deg = false) {
  bevelBox(x, y, w, h, 6, C_BORD, TH->pillOff, true);
  txt(u8g2_font_helvB10_tr, C_TITLE, label, x + 9, y + 16, -1);
  uint16_t uc = c == C_OFF ? C_DIM : c;
  int ux = x + 9;
  if (deg) { degreeMark(ux + 3, y + 23, 2, uc); ux += 8; }
  txt(u8g2_font_helvB08_tr, uc, unit, ux, y + 30, -1);
  seg7(v, x + w - 8, y + 7, 22, c, C_GHOST, 1);
}
void rideCircuit() {
  bool on = val.ecu;
  char b[16];
  // frame: green at the top left fading to red at the bottom right, steps in along the sides
  {
    const int x0 = 1, y0 = 38, x1 = 238, y1 = 290, c = 9, n = 4, s0 = 112, s1 = 214;
    int X[16] = {x0 + c, x1 - c, x1, x1, x1 - n, x1 - n, x1, x1, x1 - c, x0 + c, x0, x0, x0 + n, x0 + n, x0, x0};
    int Y[16] = {y0, y0, y0 + c, s0, s0 + n, s1 - n, s1, y1 - c, y1, y1, y1 - c, s1, s1 - n, s0 + n, s0, y0 + c};
    for (int i = 0; i < 16; i++) {
      int j = (i + 1) % 16;
      float t = ((X[i] + X[j]) / 2.0f + (Y[i] + Y[j]) / 2.0f - 38) / (SW + 252);
      proLine(X[i], Y[i], X[j], Y[j], lerp565(C_SEG_LO, C_RED, t));
    }
  }
  // rpm sweep: lit segments in the gradient, red outline around the straight part
  const int N = 46;
  float pitch = SW_LTOT / N;
  for (int i = 0; i < N; i++) {
    float s0 = i * pitch + 0.5f, s1 = (i + 1) * pitch - 1.2f, f = (i + 0.5f) / N;
    bool lit = on && f * RPM_SCALE <= val.rpm + RPM_SCALE / N / 2;
    float ax, ay, bx, by, cx, cy, dx, dy;
    sweepPt(s0, SW_RI, ax, ay); sweepPt(s0, SW_RO, bx, by); sweepPt(s1, SW_RO, cx, cy); sweepPt(s1, SW_RI, dx, dy);
    quad(ax, ay, bx, by, cx, cy, dx, dy, lit ? sweepColor(f) : C_OFF);
  }
  {   // outline around the whole sweep: outer and inner edge along the arc and the straight part, both ends closed
    const float RO2 = SW_RO + 2, RI2 = SW_RI - 2, END = SW_LTOT + 1;
    const int K = 40;
    float pxo, pyo, pxi, pyi;
    sweepPt(0, RO2, pxo, pyo); sweepPt(0, RI2, pxi, pyi);
    proLine(pxo, pyo, pxi, pyi, C_RED);                        // left end
    for (int k = 1; k <= K; k++) {
      float sk = k == K ? END : k * SW_LARC / (K - 4), xo, yo, xi, yi;
      if (k >= K - 4) sk = SW_LARC + (END - SW_LARC) * (k - (K - 4)) / 4.0f;
      sweepPt(sk, RO2, xo, yo); sweepPt(sk, RI2, xi, yi);
      proLine(pxo, pyo, xo, yo, C_RED); proLine(pxi, pyi, xi, yi, C_RED);
      pxo = xo; pyo = yo; pxi = xi; pyi = yi;
    }
    proLine(pxo, pyo, pxi, pyi, C_RED);                        // right end
  }
  // big rpm with RPM after it
  int r = on ? (int)lroundf(val.rpm) : -1;
  if (r >= 0) snprintf(b, sizeof b, "%5d", min(r, 99999)); else strcpy(b, "    -");
  seg7(b, 150, 75, 28, !on ? C_OFF : val.rpm >= RPM_RED ? C_RED : C_AMBER, C_GHOST, 1);
  txt(u8g2_font_helvB08_tr, C_TITLE, "RPM", 153, 103, -1);   // ends near x 175, the speed box starts at 180
  // speed box (the picture has a gear; the ECU doesn't send one): one digit size for every speed
  bevelBox(180, 44, 50, 68, 7, C_RED, TH->pillOff, true);   // clear of the frame's cut corner
  bool sp = !isnan(val.speed);
  if (sp) snprintf(b, sizeof b, "%d", (int)lroundf(val.speed)); else strcpy(b, "--");
  seg7(b, 205, 53, 26, sp ? C_RED : C_OFF, C_GHOST, 0);
  txt(u8g2_font_helvB10_tr, C_RED, "KM/H", 205, 102, 0);
  // live telemetry chart: throttle green, O2 purple, newest on the right
  {
    const int x0 = 8, y0 = 118, x1 = 232, y1 = 170, top = y0 + 16, hh = y1 - 3 - top;
    if (y1 >= OY && y0 <= OY + BAND) {
      HL(x0, y0, x1 - x0 + 1, C_SEG_LO); HL(x0, y1, x1 - x0 + 1, C_SEG_LO);
      VL(x0, y0, y1 - y0, C_SEG_LO); VL(x1, y0, y1 - y0, C_SEG_LO);
      txt(u8g2_font_helvB08_tr, C_SEG_LO, "LIVE TELEMETRY", (x0 + x1) / 2, y0 + 12, 0);
      // line A at the left, B at the right: tap that half of the chart to change it
      FR(x0 + 6, y0 + 6, 7, 3, C2_TPS); txt(u8g2_font_5x7_tr, C_SCALE, CH_NAME[chA], x0 + 16, y0 + 11, -1);
      int wb = txtW(u8g2_font_5x7_tr, CH_NAME[chB]);
      FR(x1 - 16 - wb, y0 + 6, 7, 3, C2_O2); txt(u8g2_font_5x7_tr, C_SCALE, CH_NAME[chB], x1 - 6 - wb, y0 + 11, -1);
      int pts = (x1 - x0 - 4) / 2;
      for (int k = 1; k < pts && k < HIST_N; k++) {
        int i = (histHead - k + HIST_N) % HIST_N, p = (histHead - k - 1 + HIST_N) % HIST_N, x = x1 - 2 - (k - 1) * 2;
        proLine(x - 2, y1 - 3 - hist[chA][p] * hh / 100, x, y1 - 3 - hist[chA][i] * hh / 100, C2_TPS);
        proLine(x - 2, y1 - 3 - hist[chB][p] * hh / 100, x, y1 - 3 - hist[chB][i] * hh / 100, C2_O2);
      }
    }
  }
  // six picked values, 2 x 3 cards (TPS, ECT, BATT, INJ, IGT, O2 at first): tap one to change it
  const int CW = 108, CH = 36, X[2] = {14, 124}, Y[3] = {174, 212, 250};
  for (int k = 0; k < 6; k++) {
    RideVal r;
    int x = X[k % 2], y = Y[k / 2];
    rideSlot(k, x, y, CW, CH, r);
    valBox(x, y, CW, CH, r.t, r.v, r.c, r.u, r.deg);
    if (r.bar >= 0 || rideSel[0][k] == RV_TPS) {          // throttle bar along the bottom
      FR(x + 9, y + CH - 4, CW - 22, 2, C_OFF);
      if (r.bar >= 0) FR(x + 9, y + CH - 4, (int)((CW - 22) * constrain(r.bar, 0.0f, 1.0f)), 2, C2_TPS);
    }
  }
  (void)on; (void)b;
}

void pageRide() {
  switch (layoutIdx) {
    case 1: rideAnalog(); break;
    case 2: rideMinimal(); break;
    case 3: rideRace(); break;
    case 4: rideBars(); break;
    case 5: ridePro(); break;
    case 6: rideClassic(); break;      // RETRO: the first CLASSIC
    default: rideCircuit();
  }
}
