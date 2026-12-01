#pragma once
// TRIPS: the rides saved in /track (REC on the MAP tab, also the Dragon Radar's files) as a list, and a replay of
// one on the map like a video: the marker drives the route at 10-120x, the part already driven in red.
// Included from cyd_gauge_lcd.ino after map_track.h.
//
// List: newest first, 6 rows a page. A row: date and time (from the file name), distance, time, top speed.
// Working those out means reading the whole GPX file, so it is done one row at a time while the list is open and
// kept in /track_sum.txt ("name km seconds topspeed" per line); the file being recorded is never kept there.
// Replay: the points are read into RAM (at most RP_MAX, thinned evenly when the ride is longer), map centred on
// the marker, panel under it with the clock at that moment, speed, distance, a seek bar and play / pause / speed.

const int PAGE_TRIPS = 8;
const int TRIP_MAX = 64, TRIP_ROWS = 5, TRIP_ROW_Y = 70, TRIP_ROW_H = 36;   // 5 rows: room for big UP / DOWN under them
const int TRIP_NAV_Y = TRIP_ROW_Y + TRIP_ROWS * TRIP_ROW_H + 2, TRIP_NAV_H = 30;   // UP / DOWN bar (above the tabs)
int tripDelAsk = -1;                               // trip whose DEL was tapped: the YES / NO popup is up
const int POP_X = 20, POP_Y = 104, POP_W = SW - 40, POP_H = 112;   // the popup box
const int POP_BY = POP_Y + POP_H - 40, POP_BH = 30;               // its YES / NO buttons
struct TripSum { float km = 0; uint32_t secs = 0; float vmax = 0; int8_t state = 0; };   // state: 0 not yet, 1 done, -1 unreadable
char tripName[TRIP_MAX][24];                       // file names without ".gpx", newest first
TripSum tripSum[TRIP_MAX];
int tripCount = 0, tripTop = 0;
bool tripsScanned = false;

// ---------------------------------------------------------------- GPX reading
// reads the file 1 KB at a time (a byte at a time from the SD card is ~10x slower) and hands out whole lines
struct LineReader {
  File &f;
  char buf[1024];
  int len = 0, pos = 0;
  explicit LineReader(File &file) : f(file) {}
  bool next(char *out, int cap) {
    int n = 0;
    for (;;) {
      if (pos >= len) {
        len = f.read((uint8_t *)buf, sizeof buf); pos = 0;
        if (len <= 0) { out[n] = 0; return n > 0; }
      }
      char c = buf[pos++];
      if (c == '\n') { out[n] = 0; return true; }
      if (n < cap - 1) out[n++] = c;
    }
  }
};
// one <trkpt> line: lat, lon and the time as UTC seconds since 1970 (0 = no time in the file)
static bool gpxPoint(const char *line, double &lat, double &lon, uint32_t &t) {
  const char *p = strstr(line, "lat=\""), *q = strstr(line, "lon=\"");
  if (!p || !q) return false;
  lat = atof(p + 5); lon = atof(q + 5);
  t = 0;
  const char *tm = strstr(line, "<time>");
  int Y, M, D, h, mi, s;
  if (tm && sscanf(tm + 6, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &mi, &s) == 6) {
    t = (uint32_t)daysFromCivil(Y, M, D) * 86400UL + h * 3600UL + mi * 60UL + s;
    if (strstr(tm, "+07:00")) t -= 7 * 3600UL;   // the Dragon Radar writes Thai time
  }
  return true;
}
static float gpxMeters(double lat0, double lon0, double lat1, double lon1) {
  double dx = (lon1 - lon0) * cos(lat1 * DEG_TO_RAD) * 111320, dy = (lat1 - lat0) * 110540;
  return sqrt(dx * dx + dy * dy);
}

// ---------------------------------------------------------------- list and summaries
static bool tripIsRecording(int i) {
  char p[40]; snprintf(p, sizeof p, "/track/%s.gpx", tripName[i]);
  return trkPath[0] && !strcmp(p, trkPath);
}
void tripsScan() {
  tripsScanned = true; tripCount = 0; tripTop = 0;
  if (!sdOk) return;
  File dir = SD.open("/track");
  if (!dir) return;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const char *nm = f.name();
    const char *slash = strrchr(nm, '/'); if (slash) nm = slash + 1;
    int n = strlen(nm);
    bool gpx = !f.isDirectory() && n > 4 && n - 4 < (int)sizeof tripName[0] && !strcasecmp(nm + n - 4, ".gpx");
    f.close();
    if (!gpx) continue;
    char base[24]; memcpy(base, nm, n - 4); base[n - 4] = 0;
    // keep the newest TRIP_MAX, sorted newest first (the names start with the date, so they sort by time)
    int k = tripCount;
    while (k > 0 && strcmp(base, tripName[k - 1]) > 0) k--;
    if (k >= TRIP_MAX) continue;
    int last = min(tripCount, TRIP_MAX - 1);
    for (int j = last; j > k; j--) strcpy(tripName[j], tripName[j - 1]);
    strcpy(tripName[k], base);
    if (tripCount < TRIP_MAX) tripCount++;
  }
  dir.close();
  for (int i = 0; i < tripCount; i++) tripSum[i] = TripSum();
  File idx = SD.open("/track_sum.txt", FILE_READ);
  if (idx) {
    LineReader lr(idx);
    char line[96], nm[24];
    float km, vmax; unsigned long secs;
    while (lr.next(line, sizeof line))
      if (sscanf(line, "%23s %f %lu %f", nm, &km, &secs, &vmax) == 4)
        for (int i = 0; i < tripCount; i++)
          if (!strcmp(nm, tripName[i]) && !tripIsRecording(i)) { tripSum[i].km = km; tripSum[i].secs = secs; tripSum[i].vmax = vmax; tripSum[i].state = 1; }
    idx.close();
  }
  Serial.printf("trips: %d\n", tripCount);
}
// distance, time and top speed of one file (top speed over >= 5 s, so GPS jitter does not count)
static void tripSummarize(int i) {
  TripSum &s = tripSum[i];
  char p[40]; snprintf(p, sizeof p, "/track/%s.gpx", tripName[i]);
  File f = SD.open(p, FILE_READ);
  if (!f) { s.state = -1; return; }
  LineReader lr(f);
  char line[200];
  double lat, lon, pLat = 0, pLon = 0;
  uint32_t t, t0 = 0, t1 = 0, aT = 0;
  float m = 0, aM = 0;
  int n = 0;
  s = TripSum();
  while (lr.next(line, sizeof line)) {
    if (!gpxPoint(line, lat, lon, t)) continue;
    if (n) {
      float d = gpxMeters(pLat, pLon, lat, lon);
      if (d < 2000) { m += d; aM += d; }
    }
    if (t) {
      if (!t0) { t0 = t; aT = t; aM = 0; }
      t1 = t;
      if (t - aT >= 5) { s.vmax = max(s.vmax, aM / (t - aT) * 3.6f); aT = t; aM = 0; }
    }
    pLat = lat; pLon = lon; n++;
  }
  f.close();
  s.km = m / 1000; s.secs = t1 > t0 ? t1 - t0 : 0; s.state = 1;
  if (!tripIsRecording(i)) {
    File idx = SD.open("/track_sum.txt", FILE_APPEND);
    if (idx) { idx.printf("%s %.3f %lu %.1f\n", tripName[i], s.km, (unsigned long)s.secs, s.vmax); idx.close(); }
  }
}
// "2026-12-01_1430" -> "2026-12-01 14:30", the Dragon Radar's "2026-11-05_12-30-00" -> "2026-11-05 12:30"
static void tripLabel(const char *nm, char *out, size_t cap) {
  int Y, M, D, h, mi;
  if (sscanf(nm, "%d-%d-%d_%2d%2d", &Y, &M, &D, &h, &mi) == 5 || sscanf(nm, "%d-%d-%d_%d-%d", &Y, &M, &D, &h, &mi) == 5)
    snprintf(out, cap, "%04d-%02d-%02d %02d:%02d", Y, M, D, h, mi);
  else snprintf(out, cap, "%s", nm);
}
static void durText(uint32_t s, char *out, size_t cap) {
  if (s >= 3600) snprintf(out, cap, "%luh %02lum", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60));
  else snprintf(out, cap, "%lu min", (unsigned long)((s + 30) / 60));
}

// ---------------------------------------------------------------- replay
struct RPoint { int32_t x, y; uint32_t t, m; };     // zoom-15 pixels, seconds from the start, metres from the start
const int RP_MAX = 1500;
RPoint *rp = nullptr;
int rpN = 0, replayTrip = -1;
bool replayPlay = true;
File rpEcuF;                                         // the ride's ECU log, open while replaying
int rpEcuN = 0, rpSeg = 0;
uint32_t rpT0 = 0, rpBuiltAt = 0;                    // UTC second of the first point (0 = the file has no times)
float rpKm = 0;
double replayT = 0;                                 // seconds into the ride
uint32_t replayAt = 0;
const int RP_SPEEDS[] = {10, 30, 60, 120};
int replaySpd = 1;                                  // index in RP_SPEEDS: 30x
double replayLat0 = 13.75;                          // for the scale bar

void replayStop() {
  if (rp) { free(rp); rp = nullptr; }
  if (rpEcuF) rpEcuF.close();
  rpN = 0; rpEcuN = 0; replayOn = false; mapLoaded = false;
}
// read the ride: every point while it fits, then every 2nd, 4th ... (thinned evenly over the whole ride)
static bool replayLoad(int i) {
  replayStop();
  int cap = RP_MAX;
  rp = (RPoint *)malloc(sizeof(RPoint) * cap);
  if (!rp) { cap = RP_MAX / 3; rp = (RPoint *)malloc(sizeof(RPoint) * cap); }
  if (!rp) { Serial.println("replay: no memory"); return false; }
  char p[40]; snprintf(p, sizeof p, "/track/%s.gpx", tripName[i]);
  if (tripIsRecording(i)) trackFlush();             // the ride being recorded: up to now
  File f = SD.open(p, FILE_READ);
  if (!f) { replayStop(); return false; }
  LineReader lr(f);
  char line[200];
  double lat, lon, pLat = 0, pLon = 0;
  uint32_t t, t0 = 0;
  float m = 0;
  int n = 0, stride = 1;
  bool timed = false;
  while (lr.next(line, sizeof line)) {
    if (!gpxPoint(line, lat, lon, t)) continue;
    if (n) { float d = gpxMeters(pLat, pLon, lat, lon); if (d < 2000) m += d; }
    else replayLat0 = lat;
    pLat = lat; pLon = lon;
    if (t && !t0) t0 = t;
    if (t) timed = true;
    if (n++ % stride) continue;
    if (rpN == cap) {                               // full: keep every 2nd point, take every 2nd from now on
      for (int k = 0; k < cap / 2; k++) rp[k] = rp[2 * k];
      rpN = cap / 2; stride *= 2;
      if ((n - 1) % stride) continue;
    }
    double px, py;
    latLonToPxZ(lat, lon, TRAIL_Z, px, py);
    rp[rpN++] = {(int32_t)px, (int32_t)py, t && t0 ? t - t0 : 0, (uint32_t)m};
  }
  f.close();
  if (rpN < 2) { replayStop(); return false; }
  for (int k = 0; k < rpN; k++) {
    if (!timed) rp[k].t = rp[k].m / 11;               // no times in the file: as if at ~40 km/h
    if (k && rp[k].t < rp[k - 1].t) rp[k].t = rp[k - 1].t;
  }
  rpT0 = timed ? t0 : 0;
  // the ECU log of the ride, if it was recorded with one (rides before it, and the Dragon Radar's, have none)
  char e[40]; ecuPathOf(p, e, sizeof e);
  if (rpT0 && SD.exists(e)) {
    rpEcuF = SD.open(e, FILE_READ);
    if (rpEcuF) rpEcuN = rpEcuF.size() / sizeof(EcuRec);
  }
  replayTrip = i; replayOn = true; replayPlay = true; replayT = 0; replayAt = millis(); rpBuiltAt = 0;
  mapLoaded = false;
  Serial.printf("replay %s: %d points (every %d), %lu s, %.1f km, ECU records %d\n", tripName[i], rpN, stride,
                (unsigned long)rp[rpN - 1].t, rp[rpN - 1].m / 1000.0f, rpEcuN);
  return true;
}
// where the marker is at replayT: zoom-15 pixels, metres from the start, speed (km/h), heading (deg), segment
static void replayPos(double &x, double &y, float &m, float &kmh, float &hd, int &seg) {
  int lo = 0, hi = rpN - 1;
  while (hi - lo > 1) { int mid = (lo + hi) / 2; if (rp[mid].t <= replayT) lo = mid; else hi = mid; }
  const RPoint &a = rp[lo], &b = rp[hi];
  uint32_t dt = b.t - a.t;
  float f = dt ? constrain((float)((replayT - a.t) / dt), 0.0f, 1.0f) : (replayT >= b.t ? 1 : 0);
  x = a.x + (b.x - a.x) * f; y = a.y + (b.y - a.y) * f; m = a.m + (float)(b.m - a.m) * f;
  kmh = dt ? (b.m - a.m) / (float)dt * 3.6f : 0;
  hd = (b.x != a.x || b.y != a.y) ? atan2f(b.x - a.x, -(float)(b.y - a.y)) * RAD_TO_DEG : 0;
  if (hd < 0) hd += 360;
  seg = lo;
}
// the ECU record in force at UTC second T (the last one at or before it)
static bool ecuRecAt(uint32_t T, EcuRec &r) {
  if (!rpEcuN) return false;
  long lo = 0, hi = rpEcuN - 1;
  EcuRec m;
  while (lo < hi) {
    long mid = (lo + hi + 1) / 2;
    rpEcuF.seek(mid * sizeof(EcuRec));
    if (rpEcuF.read((uint8_t *)&m, sizeof m) != sizeof m) return false;
    if (m.t <= T) lo = mid; else hi = mid - 1;
  }
  rpEcuF.seek(lo * sizeof(EcuRec));
  if (rpEcuF.read((uint8_t *)&r, sizeof r) != sizeof r) return false;
  return r.t <= T + 2 && T <= r.t + 5;                // a gap in the log (power cut): show nothing
}
// the values the MAP tab shows at replayT, as if they came in live (built 10 times a second, not per band)
static void replayBuild() {
  double x, y; float m, kmh, hd; int seg;
  replayPos(x, y, m, kmh, hd, seg);
  Values v;
  double n = ldexp((double)TILE, TRAIL_Z);
  v.lon = x / n * 360 - 180;
  v.lat = atan(sinh(PI * (1 - 2 * y / n))) * RAD_TO_DEG;
  v.fix = true; v.gpsSeen = true; v.sats = 0; v.course = hd; v.speed = kmh;
  uint32_t T = rpT0 + (uint32_t)replayT;
  if (rpT0) {                                       // the clock chip: GPS ddmmyy / hhmmss in UTC
    int Y, M, D;
    civilFromDays(T / 86400, Y, M, D);
    v.date = D * 10000UL + M * 100UL + (Y % 100);
    uint32_t s = T % 86400;
    v.utc = (s / 3600) * 10000UL + (s / 60 % 60) * 100UL + s % 60;
  }
  EcuRec r;
  if (ecuRecAt(T, r)) {
    v.ecu = r.flags & EF_ECU;
    v.rpm = r.rpm; v.inj = r.inj / 100.0f; v.igt = r.igt / 10.0f; v.eot = r.ect - 40.0f;
    v.tps = r.tps; v.batt = r.batt / 10.0f; v.o2 = r.o2 / 100.0f;
    v.trim = r.trim == -128 ? NAN : r.trim;
    v.openLoop = r.flags & EF_OPEN; v.cut = r.flags & EF_CUT; v.o2ok = r.flags & EF_O2;
    v.neutral = r.flags & EF_NEUTRAL; v.pump = r.flags & EF_PUMP;
    v.sats = r.sats;
    if (r.flags & EF_FIX) v.speed = r.kmh;           // the GPS speed as it was, not from the thinned route
  }
  rpVal = v; rpSeg = seg; rpKm = m / 1000;
}
// from mapTrackLoop(): move the clock on and rebuild the values
void replayLoop(uint32_t now) {
  if (!replayOn) return;
  uint32_t total = rp[rpN - 1].t;
  if (replayPlay) {
    int32_t dt = (int32_t)(now - replayAt);         // a tap sets replayAt after this loop's `now`: never negative
    if (dt > 0) replayT += dt / 1000.0 * RP_SPEEDS[replaySpd];
    if (replayT >= total) { replayT = total; replayPlay = false; }
  }
  replayAt = now;
  if (!rpBuiltAt || now - rpBuiltAt >= 100) { rpBuiltAt = now ? now : 1; replayBuild(); }
}

// ---------------------------------------------------------------- drawing
static void btn(int x, int y, int w, int h, const char *t, bool hot) {
  FRR(x, y, w, h, RADI(5), hot ? C_SEG_HI : C_BG);
  DRR(x, y, w, h, RADI(5), C_SEG_HI);
  txt(u8g2_font_helvB08_tr, hot ? C_BG : C_SEG_HI, t, x + w / 2, y + h / 2 + 4, 0);
}
void pageTrips() {
  if (!tripsScanned) tripsScan();
  btn(4, 37, 84, 30, "< BACK", false);           // same size as UP / DOWN
  char b[40];
  snprintf(b, sizeof b, "TRIPS %d", tripCount);
  txt(u8g2_font_helvB10_tr, C_TITLE, b, SW / 2 + 44, 57, 0);
  if (!sdOk) { txt(u8g2_font_helvB10_tr, C_DIM, "NO SD CARD", SW / 2, 160, 0); return; }
  if (!tripCount) {
    txt(u8g2_font_helvB10_tr, C_DIM, "NO TRIPS YET", SW / 2, 150, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, "tap REC on the MAP tab to record", SW / 2, 168, 0);
    return;
  }
  for (int r = 0; r < TRIP_ROWS && tripTop + r < tripCount; r++) {
    int i = tripTop + r, y = TRIP_ROW_Y + r * TRIP_ROW_H;
    if (y + TRIP_ROW_H < OY || y > OY + BAND) continue;
    DRR(4, y, SW - 8, TRIP_ROW_H - 4, RADI(6), C_BORD);
    tripLabel(tripName[i], b, sizeof b);
    txt(u8g2_font_helvB08_tr, C_TITLE, b, 10, y + 13, -1);
    const TripSum &s = tripSum[i];
    bool rec = tripIsRecording(i);
    if (s.state == 1) {
      snprintf(b, sizeof b, "%.1f km", s.km);
      txt(u8g2_font_helvB08_tr, C_AMBER, b, SW - 62, y + 13, 1);
      char d[16]; durText(s.secs, d, sizeof d);
      snprintf(b, sizeof b, "%s   top %d km/h", d, (int)lroundf(s.vmax));
      txt(u8g2_font_helvB08_tr, C_DIM, b, 10, y + 27, -1);
    } else txt(u8g2_font_helvB08_tr, C_DIM, s.state < 0 ? "cannot read" : "...", 10, y + 27, -1);
    // right: DEL (tap twice), REC while it is being recorded (cannot be deleted)
    if (rec) txt(u8g2_font_helvB08_tr, C_RED, "REC", SW - 28, y + 20, 0);
    else btn(SW - 54, y + 3, 48, 26, "DEL", tripDelAsk == i);
  }
  // UP / DOWN: big, under the rows
  int pages = (tripCount + TRIP_ROWS - 1) / TRIP_ROWS, pg = tripTop / TRIP_ROWS + 1;
  btn(4, TRIP_NAV_Y, 84, TRIP_NAV_H, "UP", tripTop > 0);
  btn(SW - 88, TRIP_NAV_Y, 84, TRIP_NAV_H, "DOWN", tripTop + TRIP_ROWS < tripCount);
  snprintf(b, sizeof b, "%d / %d", pg, pages);
  txt(u8g2_font_helvB10_tr, C_TITLE, b, SW / 2, TRIP_NAV_Y + 20, 0);
  // DEL tapped: popup over the list
  if (tripDelAsk >= 0 && tripDelAsk < tripCount && POP_Y + POP_H >= OY && POP_Y <= OY + BAND) {
    FRR(POP_X - 2, POP_Y - 2, POP_W + 4, POP_H + 4, RADI(10), C_BG);
    FRR(POP_X, POP_Y, POP_W, POP_H, RADI(8), TH->pillOff);
    DRR(POP_X, POP_Y, POP_W, POP_H, RADI(8), C_RED);
    txt(u8g2_font_helvB12_tr, C_RED, "DELETE THIS TRIP?", SW / 2, POP_Y + 24, 0);
    tripLabel(tripName[tripDelAsk], b, sizeof b);
    txt(u8g2_font_helvB10_tr, C_TITLE, b, SW / 2, POP_Y + 44, 0);
    if (tripSum[tripDelAsk].state == 1) {
      snprintf(b, sizeof b, "%.1f km  -  cannot be undone", tripSum[tripDelAsk].km);
      txt(u8g2_font_helvB08_tr, C_DIM, b, SW / 2, POP_Y + 60, 0);
    } else txt(u8g2_font_helvB08_tr, C_DIM, "cannot be undone", SW / 2, POP_Y + 60, 0);
    FRR(POP_X + 10, POP_BY, POP_W / 2 - 16, POP_BH, RADI(6), C_RED);
    txt(u8g2_font_helvB10_tr, C_WHITE, "YES", POP_X + 10 + (POP_W / 2 - 16) / 2, POP_BY + 20, 0);
    btn(POP_X + POP_W / 2 + 6, POP_BY, POP_W / 2 - 16, POP_BH, "NO", false);
  }
}
// delete a ride: its GPX and ECU files (not the one being recorded)
static void tripDelete(int i) {
  if (i < 0 || i >= tripCount || tripIsRecording(i)) return;
  char p[40], e[40];
  snprintf(p, sizeof p, "/track/%s.gpx", tripName[i]);
  ecuPathOf(p, e, sizeof e);
  bool ok = SD.remove(p);
  if (SD.exists(e)) SD.remove(e);
  Serial.printf("trip delete %s: %s\n", p, ok ? "ok" : "FAILED");
  if (!ok) return;
  for (int k = i; k + 1 < tripCount; k++) { strcpy(tripName[k], tripName[k + 1]); tripSum[k] = tripSum[k + 1]; }
  tripCount--;
  if (tripTop >= tripCount && tripTop > 0) tripTop = max(0, tripTop - TRIP_ROWS);
}
// the route on the map, screen = zoom-mapZ pixel - (ox, oy): driven part red, the rest dim
void replayRoute(const MapView &v, double ox, double oy) {
  if (v.y + v.h < OY || v.y > OY + BAND) return;
  const double k = 1.0 / (1 << (TRAIL_Z - mapZ));
  double mx, my; latLonToPx(rpVal.lat, rpVal.lon, mx, my);
  float cx = mx - ox, cy = my - oy;
  for (int i = 0; i + 1 < rpN; i++) {
    float ax = rp[i].x * k - ox, ay = rp[i].y * k - oy, bx = rp[i + 1].x * k - ox, by = rp[i + 1].y * k - oy;
    if ((ax < -40 && bx < -40) || (ax > SW + 40 && bx > SW + 40) || (ay < OY - 40 && by < OY - 40) || (ay > OY + BAND + 40 && by > OY + BAND + 40)) continue;
    for (int t = 0; t < 2; t++) {
      if (i == rpSeg) {                             // the segment the bike is on: red up to it, dim after
        float x0 = ax + t, y0 = ay, x1 = cx + t, y1 = cy;
        if (clipLine(x0, y0, x1, y1, v)) G->drawLine(lroundf(x0), lroundf(y0) - OY, lroundf(x1), lroundf(y1) - OY, C_RED);
        x0 = cx + t; y0 = cy; x1 = bx + t; y1 = by;
        if (clipLine(x0, y0, x1, y1, v)) G->drawLine(lroundf(x0), lroundf(y0) - OY, lroundf(x1), lroundf(y1) - OY, C_DIM);
      } else {
        float x0 = ax + t, y0 = ay, x1 = bx + t, y1 = by;
        if (clipLine(x0, y0, x1, y1, v)) G->drawLine(lroundf(x0), lroundf(y0) - OY, lroundf(x1), lroundf(y1) - OY, i < rpSeg ? C_RED : C_DIM);
      }
    }
  }
}
// play / speed / seek strip over the bottom of the map (where it is depends on the layout)
int rsX0 = 4, rsX1 = SW - 4, rsY = TAB_Y - 26;
static void replayStripPos() {
  if (mapLayout == 1) { rsX0 = 4; rsX1 = SW - 4; rsY = HEAD_H + 134 - 24; }
  else if (mapLayout == 2) { rsX0 = 8; rsX1 = SW - 8; rsY = 102 + 116 - 24; }
  else { rsX0 = 4; rsX1 = SW - 4; rsY = TAB_Y - 26; }
}
static void replayStrip() {
  replayStripPos();
  if (rsY + 20 < OY || rsY > OY + BAND) return;
  char b[12];
  FRR(rsX0, rsY, rsX1 - rsX0, 20, RADI(5), C_BG);
  DRR(rsX0, rsY, rsX1 - rsX0, 20, RADI(5), C_BORD);
  bool end = !replayPlay && replayT >= rp[rpN - 1].t;
  btn(rsX0 + 2, rsY + 2, 42, 16, replayPlay ? "PAUSE" : end ? "AGAIN" : "PLAY", replayPlay);
  snprintf(b, sizeof b, "x%d", RP_SPEEDS[replaySpd]);
  btn(rsX0 + 47, rsY + 2, 34, 16, b, false);
  int sx0 = rsX0 + 90, sx1 = rsX1 - 8;
  float frac = rp[rpN - 1].t ? replayT / rp[rpN - 1].t : 0;
  FR(sx0, rsY + 8, sx1 - sx0, 4, C_OFF);
  FR(sx0, rsY + 8, (int)((sx1 - sx0) * frac), 4, C_SEG_HI);
  FC(sx0 + (int)((sx1 - sx0) * frac), rsY + 10, 5, C_WHITE);
}
// MAP tab while replaying: the same layout as live, fed with the ride's values, then the strip
void mapSplit(); void mapPanel(); void mapFull();
void replayDraw() {
  Values keep = val;
  double kLat = posLat, kLon = posLon;
  bool kHave = havePos;
  val = rpVal; posLat = rpVal.lat; posLon = rpVal.lon; havePos = true;
  if (mapLayout == 1) mapSplit(); else if (mapLayout == 2) mapPanel(); else mapFull();
  val = keep; posLat = kLat; posLon = kLon; havePos = kHave;
  replayStrip();
}
// "REPLAY 12-01 14:30" for the REC chip / box while replaying
void replayLabel(char *b, size_t n) {
  char l[24]; tripLabel(tripName[replayTrip], l, sizeof l);
  snprintf(b, n, "REPLAY %s", strlen(l) > 5 ? l + 5 : l);
}

// ---------------------------------------------------------------- touch
// TRIPS button on the MAP tab, where it is for each layout (taps read a few px higher than drawn)
static bool tripsButtonHit(int x, int y) {
  if (page != 3) return false;
  if (mapLayout == 1) return x >= 72 && x < 140 && y >= HEAD_H && y < HEAD_H + 28;
  if (mapLayout == 2) return x >= 168 && y >= 56 && y < 100;
  return x < 100 && y >= REC_Y + 16 && y < REC_Y + 48;
}
bool zoomHit(int x, int y);
bool tripsTap(int x, int y) {
  if (page == 3 && replayOn) {
    if (y >= TAB_Y - 6) return false;                // tab bar: openPage() ends the replay
    if (tripsButtonHit(x, y)) { replayStop(); page = PAGE_TRIPS; return true; }   // EXIT
    replayStripPos();
    if (y >= rsY - 8 && y < rsY + 26 && x >= rsX0 && x < rsX1) {
      if (x < rsX0 + 45) {
        if (!replayPlay && replayT >= rp[rpN - 1].t) replayT = 0;
        replayPlay = !replayPlay; replayAt = millis();
      } else if (x < rsX0 + 86) replaySpd = (replaySpd + 1) % (int)(sizeof RP_SPEEDS / sizeof RP_SPEEDS[0]);
      else {
        int sx0 = rsX0 + 90, sx1 = rsX1 - 8;
        replayT = constrain((x - sx0) / (float)(sx1 - sx0), 0.0f, 1.0f) * rp[rpN - 1].t;
      }
      rpBuiltAt = 0;
      return true;
    }
    if (zoomHit(x, y)) { mapZoomNext(); return true; }
    return true;                                     // REC does nothing while replaying
  }
  if (tripsButtonHit(x, y)) { tripsScanned = false; tripDelAsk = -1; page = PAGE_TRIPS; return true; }
  if (page == PAGE_TRIPS) {
    if (tripDelAsk >= 0) {                           // the popup takes every tap: YES deletes, anything else cancels
      int i = tripDelAsk;
      tripDelAsk = -1;
      if (y >= POP_BY - 8 && y < POP_BY + POP_BH + 8 && x >= POP_X && x < POP_X + POP_W / 2) tripDelete(i);
      return true;
    }
    if (y >= TAB_Y - 6) return false;                // tab bar
    if (y < 68) { if (x < 100) page = 3; return true; }   // BACK
    if (y >= TRIP_NAV_Y - 4) {                       // UP / DOWN
      if (x < SW / 2) tripTop = max(0, tripTop - TRIP_ROWS);
      else if (tripTop + TRIP_ROWS < tripCount) tripTop += TRIP_ROWS;
      return true;
    }
    int r = (y - TRIP_ROW_Y + 6) / TRIP_ROW_H, i = tripTop + r;
    if (r < 0 || r >= TRIP_ROWS || i >= tripCount) return true;
    if (x >= SW - 62) {                              // DEL: ask first (popup)
      if (!tripIsRecording(i)) tripDelAsk = i;
      return true;
    }
    if (replayLoad(i)) page = 3;
    return true;
  }
  return false;
}
// from loop(): work out the summaries of the rows on screen, one file per call
void tripsLoop() {
  if (page != PAGE_TRIPS || !tripsScanned) return;
  for (int r = 0; r < TRIP_ROWS && tripTop + r < tripCount; r++)
    if (tripSum[tripTop + r].state == 0) { tripSummarize(tripTop + r); return; }
}
