#pragma once
// GPS page, SETTINGS > GPS (included from cyd_gauge_lcd.ino after map_track.h): the GPS module on the gauge in detail.
// Sky plot of the satellites (where they are, coloured by signal), fix / DOP / altitude / speed / heading / time /
// position on the right, and a signal-strength bar per satellite at the bottom. Data: TglGps once a second plus
// the fix fields of TglLive.
// gpsInfo / gpsInfoAt are declared in the .ino next to the ESP-NOW receive buffers
float maxKmh = 0;                                // top GPS speed since power-on
bool gpsPosShown = true;                         // LAT / LON rows: tap them to hide or show (saved, "gpspos")
const int PAGE_GPS = 9;
const int GPS_POS_Y = 48 + 9 * 12;               // baseline of the LAT row (10th row of the numbers)
bool gpsPosHit(int x, int y) { return page == PAGE_GPS && x >= 124 && y >= GPS_POS_Y - 14 && y < GPS_POS_Y + 16; }

static uint16_t snrColor(const TglSat &t) {
  if (!t.snr) return C_OFF;                      // in view but not tracked
  if (!t.used) return C_DIM;
  return t.snr >= 35 ? C_GREEN : t.snr >= 25 ? C_AMBER : C_RED;
}
static const char *compass8(float deg) {
  static const char *N[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return N[((int)lroundf(deg / 45)) & 7];
}

void gpsPageLoop() {                             // from loop(): top speed
  if (val.fix && !isnan(val.speed) && val.speed > maxKmh && val.speed < 300) maxKmh = val.speed;
}

void pageGps() {
  bool have = gpsInfoAt && millis() - gpsInfoAt < 3000;
  if (!have) {
    txt(u8g2_font_helvB12_tr, C_TITLE, val.gpsSeen ? "WAITING FOR GPS" : "NO GPS DATA", SW / 2, 150, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, "GPS module on the gauge, TX -> GPIO0", SW / 2, 168, 0);
    return;
  }
  const TglGps &g = gpsInfo;
  // ---- sky plot: centre = straight up, ring = horizon, north at the top
  const int cx = 62, cy = 104, R = 54;
  DC(cx, cy, R, C_BORD); DC(cx, cy, R * 2 / 3, C_OFF); DC(cx, cy, R / 3, C_OFF);
  HL(cx - R, cy, 2 * R, C_OFF); VL(cx, cy - R, 2 * R, C_OFF);
  txt(u8g2_font_helvB08_tr, C_TITLE, "N", cx, cy - R + 11, 0);
  txt(u8g2_font_5x7_tr, C_DIM, "S", cx, cy + R - 3, 0);
  txt(u8g2_font_5x7_tr, C_DIM, "E", cx + R - 6, cy + 3, 0);
  txt(u8g2_font_5x7_tr, C_DIM, "W", cx - R + 6, cy + 3, 0);
  for (int pass = 0; pass < 2; pass++)            // weak ones first, used ones drawn on top
    for (int i = 0; i < g.n; i++) {
      const TglSat &t = g.sat[i];
      if ((pass == 1) != (bool)t.used) continue;
      float r = R * (90 - t.elev) / 90.0f, a = t.az2 * 2 * DEG_TO_RAD;
      int x = cx + lroundf(r * sinf(a)), y = cy - lroundf(r * cosf(a));
      uint16_t c = snrColor(t);
      if (t.snr) FC(x, y, 4, c); else DC(x, y, 4, c);
      char b[4]; snprintf(b, sizeof b, "%d", t.prn);
      txt(u8g2_font_4x6_tr, t.used ? C_SCALE : C_DIM, b, x + 6, y + 3, -1);
    }
  // ---- numbers
  char b[24];
  int y = 48;
  auto row = [&](const char *label, const char *v, uint16_t c) {
    txt(u8g2_font_helvB08_tr, C_TITLE, label, 128, y, -1);
    txt(u8g2_font_helvB08_tr, c, v, SW - 5, y, 1);
    y += 12;
  };
  bool fix = val.fix;
  row("FIX", !fix ? "NO FIX" : g.fixType >= 3 ? "3D" : g.fixType == 2 ? "2D" : "YES", !fix ? C_RED : g.fixType >= 3 ? C_GREEN : C_AMBER);
  snprintf(b, sizeof b, "%d / %d", g.used, g.view); row("SATS", b, C_AMBER);
  float hd = g.hdop100 / 100.0f;
  if (g.hdop100 < 9999) snprintf(b, sizeof b, "%.2f", hd); else strcpy(b, "-");
  row("HDOP", b, hd < 2 ? C_GREEN : hd < 5 ? C_AMBER : C_RED);
  if (fix) snprintf(b, sizeof b, "%ld m", (long)lroundf(g.altCm / 100.0f)); else strcpy(b, "-");
  row("ALT", b, C_AMBER);
  if (fix && !isnan(val.speed)) snprintf(b, sizeof b, "%.1f km/h", val.speed); else strcpy(b, "-");
  row("SPEED", b, C_AMBER);
  snprintf(b, sizeof b, "%.0f km/h", maxKmh); row("MAX", b, C_AMBER);
  if (fix && val.speed > 3) snprintf(b, sizeof b, "%.0f %s", val.course, compass8(val.course)); else strcpy(b, "-");
  row("HEAD", b, C_AMBER);
  if (val.date) {
    int Y, M, D, h, mi, s;
    gpsStamp(val.date, val.utc, 7, Y, M, D, h, mi, s);   // Thai time
    snprintf(b, sizeof b, "%02d:%02d:%02d", h, mi, s); row("TIME", b, C_AMBER);
    snprintf(b, sizeof b, "%02d/%02d/%04d", D, M, Y); row("DATE", b, C_AMBER);
  } else { row("TIME", "-", C_DIM); row("DATE", "-", C_DIM); }
  if (!gpsPosShown) { row("LAT", "hidden", C_DIM); row("LON", "tap to show", C_DIM); }
  else {
    if (fix) snprintf(b, sizeof b, "%.6f", val.lat); else strcpy(b, "-");
    row("LAT", b, C_AMBER);
    if (fix) snprintf(b, sizeof b, "%.6f", val.lon); else strcpy(b, "-");
    row("LON", b, C_AMBER);
  }
  // ---- signal bars, one per satellite (sorted by system and number)
  const int top = 190, base = 274, H = 66, x0 = 4, x1 = SW - 4;
  HL(x0, top - 4, x1 - x0, C_OFF);
  txt(u8g2_font_helvB08_tr, C_TITLE, "SIGNAL dB-Hz", x0, top + 6, -1);
  txt(u8g2_font_4x6_tr, C_DIM, "50", x1, top + 6, 1);
  int idx[TGL_SATS], n = 0;
  for (int i = 0; i < g.n; i++) idx[n++] = i;
  for (int i = 1; i < n; i++)                    // insertion sort by (sys, prn)
    for (int j = i; j > 0; j--) {
      const TglSat &a = g.sat[idx[j - 1]], &c = g.sat[idx[j]];
      if (a.sys * 256 + a.prn <= c.sys * 256 + c.prn) break;
      int t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t;
    }
  HL(x0, base, x1 - x0, C_BORD);
  if (!n) { txt(u8g2_font_helvB08_tr, C_DIM, "no satellites in view", SW / 2, base - 24, 0); return; }
  int pitch = min(20, (x1 - x0) / n), bw = max(3, pitch - 3);
  int left = x0 + ((x1 - x0) - pitch * n) / 2;
  for (int k = 0; k < n; k++) {
    const TglSat &t = g.sat[idx[k]];
    int x = left + k * pitch, h = min(H, t.snr * H / 50);
    uint16_t c = snrColor(t);
    if (h) FR(x, base - h, bw, h, c); else FR(x, base - 2, bw, 2, C_OFF);
    char p[4]; snprintf(p, sizeof p, "%d", t.prn);
    txt(u8g2_font_4x6_tr, t.used ? C_SCALE : C_DIM, p, x + bw / 2, base + 8, 0);
    if (t.snr && pitch >= 10) { snprintf(p, sizeof p, "%d", t.snr); txt(u8g2_font_4x6_tr, C_DIM, p, x + bw / 2, base - h - 2, 0); }
  }
}
