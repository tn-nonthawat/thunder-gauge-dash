#pragma once
// STATS: the numbers of the ride being replayed. Tap the REPLAY box on the MAP tab; "<" goes back to the replay
// where it was (paused). Distance, time and top speed come from the GPX summary, like the TRIPS list; everything
// else from the ride's ECU log (tripStatsRead in trips.h, the same numbers the AI is told).
// Included from cyd_gauge_lcd.ino after settings_page.h (uses its UI kit).

TripStats stS;                                     // the ride's numbers (read once per ride)
int stTrip = -1;                                   // which trip stS belongs to
bool stOk = false;                                 // it has an ECU log
int stScroll = 0;                                  // pixels the list is moved up
const int ST_RH = 26, ST_HH = 26;                  // a row, a group title

struct StRow { const char *name; char v[24]; uint16_t col; };   // col 0 = a group title
static void stSecs(uint32_t s, char *b, size_t n) {
  if (s < 60) snprintf(b, n, "%lu s", (unsigned long)s);
  else if (s < 3600) snprintf(b, n, "%lu min", (unsigned long)((s + 30) / 60));
  else durText(s, b, n);
}
static int stRows(StRow *r, int cap) {
  int k = 0;
  auto head = [&](const char *t) { if (k < cap) { r[k].name = t; r[k].v[0] = 0; r[k].col = 0; k++; } };
  auto row = [&](const char *t, uint16_t c) -> char * { if (k >= cap) return nullptr; r[k].name = t; r[k].col = c; return r[k++].v; };
  const TripSum &g = tripSum[replayTrip];
  const TripStats &s = stS;
  char *v;
  head("TRIP");
  float km = g.state == 1 ? g.km : s.kmS / 3600;
  if ((v = row("DISTANCE", C_AMBER))) snprintf(v, 24, "%.1f km", km);
  if ((v = row("TIME", C_AMBER))) stSecs(g.state == 1 ? g.secs : s.n, v, 24);
  if (stOk && s.moveN) {
    if ((v = row("MOVING", C_AMBER))) stSecs(s.moveN, v, 24);
    if ((v = row("AVG SPEED", C_AMBER))) snprintf(v, 24, "%d km/h", (int)lroundf(km / (s.moveN / 3600.0f)));
  }
  if ((v = row("TOP SPEED", C_AMBER))) snprintf(v, 24, "%d km/h", (int)lroundf(g.state == 1 ? g.vmax : s.kmM));
  if (!stOk) { head("NO ECU LOG FOR THIS RIDE"); return k; }
  if (s.run) {
    const float run = s.run;
    head("ENGINE");
    if ((v = row("ENGINE ON", C_AMBER))) stSecs(s.run, v, 24);
    if ((v = row("AVG RPM", C_AMBER))) snprintf(v, 24, "%d", (int)lroundf(s.rpmS / run));
    if ((v = row("MAX RPM", s.rpmM >= RPM_RED ? C_RED : C_AMBER))) snprintf(v, 24, "%d", (int)lroundf(s.rpmM));
    if ((v = row("OVER 7000 RPM", C_AMBER))) stSecs(s.rhi, v, 24);
    if ((v = row("AVG THROTTLE", C_AMBER))) snprintf(v, 24, "%d %%", (int)lroundf(s.tpsS / run));
    if ((v = row("MAX THROTTLE", C_AMBER))) snprintf(v, 24, "%d %%", (int)lroundf(s.tpsM));
    if ((v = row("THROTTLE > 70%", C_AMBER))) stSecs(s.wideN, v, 24);
    head("HEAT");
    if ((v = row("START ECT", C_AMBER))) snprintf(v, 24, "%d C", (int)lroundf(s.ect0));
    if ((v = row("MAX ECT", s.ectM >= EOT_CRIT ? C_RED : C_AMBER))) snprintf(v, 24, "%d C", (int)lroundf(s.ectM));
    if ((v = row("110 - 134 C", C_AMBER))) snprintf(v, 24, "%d min  %d %%", (int)lroundf((s.hot - s.red) / 60.0f), (int)(100 * (s.hot - s.red) / s.run));
    if ((v = row("135 C AND UP", s.red >= 600 ? C_RED : C_AMBER))) stSecs(s.red, v, 24);
    head("POWER AND FUEL");
    if (s.btMax > 0) {
      if ((v = row("BATT LOW", s.btMin < BATT_LOW ? C_RED : C_AMBER))) snprintf(v, 24, "%.1f V", s.btMin);
      if ((v = row("BATT AVG", C_AMBER))) snprintf(v, 24, "%.1f V", s.btS / run);
      if ((v = row("BATT HIGH", s.btMax > BATT_HIGH ? C_RED : C_AMBER))) snprintf(v, 24, "%.1f V", s.btMax);
    }
    if (s.idle >= 10 && (v = row("HOT IDLE", C_AMBER))) snprintf(v, 24, "%d rpm", (int)lroundf(s.idS / s.idle));
    if (s.trimN && (v = row("FUEL TRIM AVG", C_AMBER))) snprintf(v, 24, "%+.1f %%", s.trimS / s.trimN);
    if (s.o2n && (v = row("O2 RANGE", C_AMBER))) snprintf(v, 24, "%.2f - %.2f V", s.o2lo, s.o2hi);
    if ((v = row("FUEL CUT", C_AMBER))) stSecs(s.cut, v, 24);
  } else head("ENGINE NEVER RAN");
  if ((v = row("ECU DATA", C_DIM))) snprintf(v, 24, "%d %%", (int)(100 * s.on / max<uint32_t>(1, s.n)));
  return k;
}
static int stHeight() {
  static StRow r[40];
  int n = stRows(r, 40), h = 0;
  for (int i = 0; i < n; i++) h += r[i].col ? ST_RH : ST_HH;
  return h;
}
int statsScrollMax() { return max(0, stHeight() + 6 - (UI_LIST_Y1 - UI_LIST_Y)); }

void statsOpen() {
  if (!replayOn) return;
  if (stTrip != replayTrip) {
    char p[40], e[40];
    snprintf(p, sizeof p, "/track/%s.gpx", tripName[replayTrip]);
    ecuPathOf(p, e, sizeof e);
    uint32_t t0 = millis();
    stOk = tripStatsRead(e, stS);
    stTrip = replayTrip;
    Serial.printf("stats %s: %s, %u records, %lu ms\n", e, stOk ? "ok" : "no ECU log", (unsigned)stS.n, (unsigned long)(millis() - t0));
  }
  replayPlay = false;                              // the replay waits where it was
  stScroll = 0;
  page = PAGE_STATS;
}

void pageStats() {
  static StRow r[40];
  int n = stRows(r, 40);
  stScroll = constrain(stScroll, 0, statsScrollMax());
  int y = UI_LIST_Y + 2 - stScroll;
  for (int i = 0; i < n; i++) {
    int h = r[i].col ? ST_RH : ST_HH;
    if (y + h > UI_LIST_Y && y < UI_LIST_Y1 && y + h >= OY && y <= OY + BAND) {
      if (!r[i].col) {                             // group title
        txt(UI_FS, C_TITLE, r[i].name, 10, y + 18, -1);
        HL(10, y + h - 3, SW - 20, C_BORD);
      } else {
        txt(UI_FS, C_DIM, r[i].name, 14, y + 17, -1);
        txt(UI_F, r[i].col, r[i].v, SW - 12, y + 18, 1);
      }
    }
    y += h;
  }
  FR(0, UI_LIST_Y1, SW, TAB_Y - UI_LIST_Y1, C_BG);   // rows scrolled past the bottom
  char t[40], l[24];
  tripLabel(tripName[replayTrip], l, sizeof l);
  snprintf(t, sizeof t, "STATS %s", strlen(l) > 5 ? l + 5 : l);
  uiBar(t);                                        // over rows scrolled past the top
  int mx = statsScrollMax();
  if (mx > 0) {
    int h = UI_LIST_Y1 - UI_LIST_Y, all = h + mx, bh = max(12, h * h / all), by = UI_LIST_Y + (h - bh) * stScroll / mx;
    FRR(SW - 3, by, 2, bh, 1, C_DIM);
  }
}
bool statsTap(int x, int y) {
  if (page != PAGE_STATS) return false;
  if (y >= TAB_Y - 6) return false;                // tab bar: openPage() ends the replay
  if (uiBarHit(x, y)) page = 3;                    // back to the replay, still paused
  return true;
}
