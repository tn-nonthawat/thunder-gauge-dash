#pragma once
// TRIPS: the rides saved in /track (REC on the MAP tab, also the Dragon Radar's files) as a list, and a replay of
// one on the map like a video: the marker drives the route at 10-120x, the part already driven in red.
// Included from cyd_gauge_lcd.ino after map_track.h.
//
// List: newest first, dragged with a finger. A row: date and time (from the file name), distance, time, top speed.
// Working those out means reading the whole GPX file, so it is done one row at a time while the list is open and
// kept in /track_sum.txt ("name km seconds topspeed" per line); the file being recorded is never kept there.
// Replay: the points are read into RAM (at most RP_MAX, thinned evenly when the ride is longer), map centred on
// the marker, panel under it with the clock at that moment, speed, distance, a seek bar and play / pause / speed.

const int PAGE_TRIPS = 8, PAGE_STATS = 10;            // STATS: trip_stats.h
void statsOpen();
const int TRIP_MAX = 64, TRIP_ROW_Y = 68, TRIP_ROW_H = 36;   // the list sits in a card like the RIDE tab
const int TRIP_CARD_Y = 40, TRIP_CARD_H = 208, TRIP_LIST_END = TRIP_CARD_Y + TRIP_CARD_H - 4;   // rows scroll inside it
const int TRIP_BACK_Y = 252, TRIP_BACK_H = 36;        // BACK under the card
int tripDelAsk = -1;                               // trip whose DEL was tapped: the YES / NO popup is up
int tripActAsk = -1;                               // trip row tapped: the REPLAY / ASK AI popup is up
bool tripActAi = false;                            // that trip has an ECU log the AI can read
char aiTripFile[24] = "";                          // trip picked for the AI (name without extension), "" = the newest
char aiTripWhen[24] = "";                          // its date and time, shown on the chat page (never sent out)
void aiOpenTrip(const char *name);                 // ai_dash.h
const int POP_X = 20, POP_Y = 104, POP_W = SW - 40, POP_H = 112;   // the popup box
const int POP_BY = POP_Y + POP_H - 40, POP_BH = 30;               // its YES / NO buttons
struct TripSum { float km = 0; uint32_t secs = 0; float vmax = 0; int8_t state = 0; };   // state: 0 not yet, 1 done, -1 unreadable
char tripName[TRIP_MAX][24];                       // file names without ".gpx", newest first
TripSum tripSum[TRIP_MAX];
int tripCount = 0, tripScroll = 0;                    // pixels the list is moved up
int tripScrollMax() { return max(0, tripCount * TRIP_ROW_H - (TRIP_LIST_END - TRIP_ROW_Y)); }
bool tripsScanned = false;

// ---------------------------------------------------------------- GPX reading
// reads the file 1 KB at a time (a byte at a time from the SD card is ~10x slower) and hands out whole lines
struct LineReader {
  File &f;
  char buf[1024];
  int len = 0, pos = 0;
  explicit LineReader(File &file) : f(file) {}
  uint32_t tell() { return f.position() - (len - pos); }   // file offset of the next line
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
  tripsScanned = true; tripCount = 0; tripScroll = 0;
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
struct RPoint { int32_t x, y; uint32_t t, m, off; };   // zoom-15 pixels, seconds / metres from the start, offset of its line in the file
const int RP_MAX = 1500;
RPoint *rp = nullptr;
int rpN = 0, replayTrip = -1;
// a long ride is kept thinned (rp: every 2nd, 4th ... point), which cuts across bends. Round the bike every point
// is read again from the card into dp (moved along as the replay goes on), so there the route and the heading
// follow the road. dp[j] is the ride's point dpN0 + j; rp[k] is its point k * rpStride. The window may be shorter
// than one thinned step: it is joined to the thinned route at both ends.
struct DPoint { int32_t x, y; uint32_t t; };
const int DP_MAX = 320;
DPoint *dp = nullptr;
int dpCap = 0, dpN = 0, rpStride = 1, rpDSeg = -1;
long dpN0 = 0;
char rpPath[40] = "";
bool replayPlay = true;
File rpEcuF;                                         // the ride's ECU log, open while replaying
File rpGpxF;                                         // the ride's GPX, kept open for the window of every point
                                                     // (opening it again during the replay failed: fopen ENOMEM)
int rpEcuN = 0, rpSeg = 0;
uint32_t rpT0 = 0, rpBuiltAt = 0;                    // UTC second of the first point (0 = the file has no times)
float rpKm = 0;
double replayT = 0;                                 // seconds into the ride
uint32_t replayAt = 0;
const int RP_SPEEDS[] = {1, 5, 10, 30, 60};         // tap to cycle (x1 = as ridden; x120 dropped: too fast to follow)
int replaySpd = 2;                                  // index in RP_SPEEDS: x10
double replayLat0 = 13.75;                          // for the scale bar

void replayStop() {
  if (rp) { free(rp); rp = nullptr; }
  if (dp) { free(dp); dp = nullptr; }
  dpCap = dpN = 0; rpDSeg = -1;
  if (rpEcuF) rpEcuF.close();
  if (rpGpxF) rpGpxF.close();
  rpN = 0; rpEcuN = 0; replayOn = false; mapLoaded = false;
  extern long ecuCI; ecuCI = -1;
}
// malloc that leaves the heap room to open files and draw (a failed `new` in the SD library aborts the board)
// (counted in 8-bit memory: ESP.getFreeHeap() also counts IRAM, which malloc cannot use, so it showed ~39 KB free
// while a file open could not get the ~100 bytes for its lock)
static void *mallocLeave(size_t n, uint32_t keep = 16000) {
  void *p = malloc(n);
  if (p && (heap_caps_get_free_size(MALLOC_CAP_8BIT) < keep || heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < 6000)) { free(p); p = nullptr; }
  return p;
}
// rp and dp hold only 32-bit fields, so they can live in IRAM, which ordinary malloc cannot use and which has
// ~30 KB spare: that leaves the 8-bit memory to the SD library (each file open needs a little of it). IRAM takes
// only 32-bit reads and writes, so they are filled field by field (rpSet, never a struct copy or memcpy).
static void *mallocWords(size_t n) {
  void *p = heap_caps_malloc(n, MALLOC_CAP_EXEC | MALLOC_CAP_32BIT);
  // IRAM-only memory is below 0x400A0000; from there up it is the same RAM as DRAM seen from the instruction side
  if (p && !((uint32_t)p >= 0x40070000 && (uint32_t)p < 0x400A0000)) { free(p); p = nullptr; }   // not IRAM-only after all
  return p ? p : mallocLeave(n, 12000);
}
static inline void rpSet(int k, int32_t x, int32_t y, uint32_t t, uint32_t m, uint32_t off) {
  RPoint &q = rp[k]; q.x = x; q.y = y; q.t = t; q.m = m; q.off = off;
}
// read the ride: every point while it fits, then every 2nd, 4th ... (thinned evenly over the whole ride)
static bool replayLoad(int i) {
  replayStop();
  int cap = RP_MAX;                                  // fewer points when the heap has no block that big
  Serial.printf("replay memory before: 8-bit %u (largest %u), exec %u (largest %u)\n",
                heap_caps_get_free_size(MALLOC_CAP_8BIT), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                heap_caps_get_free_size(MALLOC_CAP_EXEC), heap_caps_get_largest_free_block(MALLOC_CAP_EXEC));
  while (cap >= 150 && !(rp = (RPoint *)mallocWords(sizeof(RPoint) * cap))) cap /= 2;
  if (!rp) { Serial.printf("replay: no memory (largest %u)\n", ESP.getMaxAllocHeap()); return false; }
  Serial.printf("replay points at %p (%d)\n", rp, cap);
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
  for (;;) {
    uint32_t off = lr.tell();
    if (!lr.next(line, sizeof line)) break;
    if (!gpxPoint(line, lat, lon, t)) continue;
    if (n) { float d = gpxMeters(pLat, pLon, lat, lon); if (d < 2000) m += d; }
    else replayLat0 = lat;
    pLat = lat; pLon = lon;
    if (t && !t0) t0 = t;
    if (t) timed = true;
    if (n++ % stride) continue;
    if (rpN == cap) {                               // full: keep every 2nd point, take every 2nd from now on
      for (int k = 0; k < cap / 2; k++) rpSet(k, rp[2 * k].x, rp[2 * k].y, rp[2 * k].t, rp[2 * k].m, rp[2 * k].off);
      rpN = cap / 2; stride *= 2;
      if ((n - 1) % stride) continue;
    }
    double px, py;
    latLonToPxZ(lat, lon, TRAIL_Z, px, py);
    rpSet(rpN++, (int32_t)px, (int32_t)py, t && t0 ? t - t0 : 0, (uint32_t)m, off);
  }
  if (stride > 1) rpGpxF = f; else f.close();        // thinned: kept for the window of every point
  if (rpN < 2) { replayStop(); return false; }
  for (int k = 0; k < rpN; k++) {
    if (!timed) rp[k].t = rp[k].m / 11;               // no times in the file: as if at ~40 km/h
    if (k && rp[k].t < rp[k - 1].t) rp[k].t = rp[k - 1].t;
  }
  rpT0 = timed ? t0 : 0;
  rpStride = stride; strlcpy(rpPath, p, sizeof rpPath);
  if (stride > 1)                                    // thinned: room for the detail round the bike
    for (dpCap = DP_MAX; dpCap >= 40 && !(dp = (DPoint *)mallocWords(sizeof(DPoint) * dpCap)); dpCap /= 2) {}
  if (!dp) dpCap = 0;
  dpN = 0; dpN0 = 0;
  // the ECU log of the ride, if it was recorded with one (rides before it, and the Dragon Radar's, have none)
  char e[40]; ecuPathOf(p, e, sizeof e);
  if (rpT0 && SD.exists(e)) {
    rpEcuF = SD.open(e, FILE_READ);
    if (rpEcuF) rpEcuN = rpEcuF.size() / sizeof(EcuRec);
  }
  replayTrip = i; replayOn = true; replayPlay = true; replayT = 0; replayAt = millis(); rpBuiltAt = 0;
  mapLoaded = false;
  Serial.printf("replay %s: %d points (every %d), detail %d, %lu s, %.1f km, ECU records %d, free 8-bit %u largest %u\n", tripName[i], rpN, stride, dpCap,
                (unsigned long)rp[rpN - 1].t, rp[rpN - 1].m / 1000.0f, rpEcuN,
                heap_caps_get_free_size(MALLOC_CAP_8BIT), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  return true;
}
static int rpSegAt(double T) {                       // the rp segment that holds time T
  int lo = 0, hi = rpN - 1;
  while (hi - lo > 1) { int mid = (lo + hi) / 2; if (rp[mid].t <= T) lo = mid; else hi = mid; }
  return lo;
}
// read the ride's points n0, n0+1 ... into dp: from the thinned point at or before n0 (its line offset is known)
static void replayDetail(long n0) {
  uint32_t ms = millis();
  dpN = 0; dpN0 = max(0L, n0);
  int k0 = min((long)rpN - 1, dpN0 / rpStride);
  if (!rpGpxF) return;
  File &f = rpGpxF;
  f.seek(rp[k0].off);
  LineReader lr(f);
  char line[200];
  double lat, lon, pLat = 0, pLon = 0;
  uint32_t t;
  float m = rp[k0].m;
  long n = (long)k0 * rpStride;
  bool first = true;
  while (dpN < dpCap && lr.next(line, sizeof line)) {
    if (!gpxPoint(line, lat, lon, t)) continue;
    if (!first) { float d = gpxMeters(pLat, pLon, lat, lon); if (d < 2000) m += d; }
    first = false;
    pLat = lat; pLon = lon;
    if (n++ < dpN0) continue;                        // between the thinned point and the window's start
    uint32_t tt = rpT0 ? (t ? t - rpT0 : 0) : (uint32_t)(m / 11);   // as replayLoad() timed the thinned points
    if (n - 1 == (long)k0 * rpStride) tt = rp[k0].t;
    if (dpN && tt < dp[dpN - 1].t) tt = dp[dpN - 1].t;
    double px, py;
    latLonToPxZ(lat, lon, TRAIL_Z, px, py);
    DPoint &q = dp[dpN++];                           // field by field: 32-bit stores only (dp may be in IRAM)
    q.x = (int32_t)px; q.y = (int32_t)py; q.t = tt;
  }
  Serial.printf("replay detail %ld..%ld (%d points), %lu ms\n", dpN0, dpN0 + dpN - 1, dpN, (unsigned long)(millis() - ms));
}
static int dpAt(double T) {                          // the dp segment that holds time T
  int lo = 0, hi = dpN - 1;
  while (hi - lo > 1) { int mid = (lo + hi) / 2; if (dp[mid].t <= T) lo = mid; else hi = mid; }
  return lo;
}
// keep the window round the bike: slide on once the bike is 2/3 through a full window; when it is outside (a
// seek, a fast replay), guess where from the time within the thinned step and correct on the next tries
static void replayDetailKeep() {
  if (!dpCap) return;
  bool in = dpN >= 2 && replayT >= dp[0].t && replayT <= dp[dpN - 1].t;
  int jb = in ? dpAt(replayT) : 0;
  if (in && (dpN < dpCap || jb < dpN * 2 / 3)) return;
  static uint32_t triedAt = 0;
  if (!in && triedAt && millis() - triedAt < 300) return;   // not every frame while it is being found
  triedAt = millis();
  const long s = rpStride;
  int lo = rpSegAt(replayT);
  long n0;
  if (in) n0 = dpN0 + jb - dpCap / 4;
  else if (dpN >= 2 && dpN == dpCap && replayT > dp[dpN - 1].t && dpN0 + dpN - 1 < (long)(lo + 1) * s) n0 = dpN0 + dpN - 1 - dpCap / 4;
  else if (dpN >= 2 && replayT < dp[0].t && dpN0 > (long)lo * s) n0 = max((long)lo * s, dpN0 - dpCap * 3 / 4);
  else {
    float f = lo + 1 < rpN && rp[lo + 1].t > rp[lo].t ? constrain((float)((replayT - rp[lo].t) / (rp[lo + 1].t - rp[lo].t)), 0.0f, 1.0f) : 0;
    n0 = (long)lo * s + (long)(f * s) - dpCap / 4;
  }
  Serial.printf("replay detail at %.0f s: seg %d, in %d, n0 %ld\n", replayT, lo, in, n0);
  replayDetail(max(0L, n0));
}
// where the marker is at replayT: zoom-15 pixels, metres from the start, speed (km/h), heading (deg), segment
static void replayPos(double &x, double &y, float &m, float &kmh, float &hd, int &seg) {
  int lo = rpSegAt(replayT), hi = min(lo + 1, rpN - 1);
  const RPoint &a = rp[lo], &b = rp[hi];
  uint32_t dt = b.t - a.t;
  float f = dt ? constrain((float)((replayT - a.t) / dt), 0.0f, 1.0f) : (replayT >= b.t ? 1 : 0);
  x = a.x + (b.x - a.x) * f; y = a.y + (b.y - a.y) * f; m = a.m + (float)(b.m - a.m) * f;
  kmh = dt ? (b.m - a.m) / (float)dt * 3.6f : 0;
  hd = (b.x != a.x || b.y != a.y) ? atan2f(b.x - a.x, -(float)(b.y - a.y)) * RAD_TO_DEG : 0;
  if (hd < 0) hd += 360;
  seg = lo;
  // round the bike: every point (the thinned route cuts across bends)
  rpDSeg = -1;
  if (dpN >= 2 && replayT >= dp[0].t && replayT <= dp[dpN - 1].t) {
    int j0 = dpAt(replayT), j1 = j0 + 1;
    const DPoint &c = dp[j0], &d = dp[j1];
    uint32_t dt2 = d.t - c.t;
    float g = dt2 ? constrain((float)((replayT - c.t) / dt2), 0.0f, 1.0f) : (replayT >= d.t ? 1 : 0);
    x = c.x + (d.x - c.x) * g; y = c.y + (d.y - c.y) * g;
    const DPoint &e = dp[max(0, j0 - 1)], &h = dp[min(dpN - 1, j1 + 1)];   // heading over ~30 m: steadier
    if (h.x != e.x || h.y != e.y) { hd = atan2f(h.x - e.x, -(float)(h.y - e.y)) * RAD_TO_DEG; if (hd < 0) hd += 360; }
    rpDSeg = j0;
  }
}
// the ECU record in force at UTC second T (the last one at or before it). The record found is kept with the time
// of the one after it: most frames need no card read, and playing on reads the next few records in one go
// (a lookup per frame from scratch was ~13 card reads, which queued behind the map task's reads)
long ecuCI = -1;                                     // index of the kept record (-1: none)
static EcuRec ecuCR;
static uint32_t ecuCN = 0;                           // time of the record after it
static bool ecuRecAt(uint32_t T, EcuRec &r) {
  if (!rpEcuN) return false;
  if (!(ecuCI >= 0 && T >= ecuCR.t && T < ecuCN)) {
    long lo = -1;
    if (ecuCI >= 0 && T >= ecuCN) {                  // playing on
      EcuRec b[8];
      long n = min(8L, (long)rpEcuN - 1 - ecuCI);
      if (n > 0) {
        rpEcuF.seek((ecuCI + 1) * sizeof(EcuRec));
        if (rpEcuF.read((uint8_t *)b, n * sizeof(EcuRec)) == (size_t)(n * sizeof(EcuRec))) {
          int k = 0;
          while (k + 1 < n && b[k + 1].t <= T) k++;
          if (k + 1 < n) { lo = ecuCI + 1 + k; ecuCR = b[k]; ecuCN = b[k + 1].t; }
        }
      }
    }
    if (lo < 0) {                                    // a jump (seek, start): search the whole log
      long l = 0, h = rpEcuN - 1;
      EcuRec m;
      while (l < h) {
        long mid = (l + h + 1) / 2;
        rpEcuF.seek(mid * sizeof(EcuRec));
        if (rpEcuF.read((uint8_t *)&m, sizeof m) != sizeof m) return false;
        if (m.t <= T) l = mid; else h = mid - 1;
      }
      lo = l;
      EcuRec two[2];
      rpEcuF.seek(lo * sizeof(EcuRec));
      size_t got = rpEcuF.read((uint8_t *)two, sizeof two);
      if (got < sizeof(EcuRec)) return false;
      ecuCR = two[0]; ecuCN = got == sizeof two ? two[1].t : UINT32_MAX;
    }
    ecuCI = lo;
  }
  r = ecuCR;
  return r.t <= T + 2 && T <= r.t + 5;                // a gap in the log (power cut): show nothing
}
// the values the MAP tab shows at replayT, as if they came in live (built 10 times a second, not per band)
static void replayBuild() {
  replayDetailKeep();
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
bool frameDue = false;                              // loop(): a frame is drawn this loop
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
  // rebuilt for every frame (not on a 100 ms clock of its own, which beat against the 90 ms frames and made the
  // bike move in uneven steps)
  if (frameDue || !rpBuiltAt || now - rpBuiltAt >= 100) { rpBuiltAt = now ? now : 1; replayBuild(); }
}

// ---------------------------------------------------------------- drawing
static void btn(int x, int y, int w, int h, const char *t, bool hot) {
  FRR(x, y, w, h, RADI(5), hot ? C_SEG_HI : C_BG);
  DRR(x, y, w, h, RADI(5), C_SEG_HI);
  txt(u8g2_font_helvB08_tr, hot ? C_BG : C_SEG_HI, t, x + w / 2, y + h / 2 + 4, 0);
}
// the inside of the card between rows y0 and y1 (rows that scrolled past its top or bottom are painted over)
static void tripCardFill(int y0, int y1) {
  const int x = 4, y = TRIP_CARD_Y, w = SW - 8, h = TRIP_CARD_H;
  uint16_t f = C_BG;                                 // the list card is an outline on the background
  for (int r = max(y0, y + 1) - y; r < min(y1, y + h - 1) - y; r++) {
    int c = cardStyle == 3 ? 8 : 0;
    int l = r < c ? x + c - r + 1 : x + 1, rr = r > h - 1 - c ? x + w - 2 - (r - (h - 1 - c)) : x + w - 2;
    if (rr >= l) HL(l, y + r, rr - l + 1, f);
  }
}
static void tripRowBox(int x, int y, int w, int h) {
  if (cardStyle == 3) bevelBox(x, y, w, h, 6, C_BORD, TH->pillOff, true);   // each trip is a filled card on the dark list
  else { FRR(x, y, w, h, RADI(6), TH->pillOff); DRR(x, y, w, h, RADI(6), C_BORD); }
}
void pageTrips() {
  if (!tripsScanned) tripsScan();
  char b[40];
  if (cardStyle == 3) bevelBox(4, TRIP_CARD_Y, SW - 8, TRIP_CARD_H, 8, C_BORD, 0, false);   // outline only
  else DRR(4, TRIP_CARD_Y, SW - 8, TRIP_CARD_H, RADI(6), C_BORD);
  card(6, TRIP_BACK_Y, SW - 12, TRIP_BACK_H, nullptr);   // BACK under the card, like the AI pages
  txt(u8g2_font_helvB10_tr, C_TITLE, "BACK", SW / 2, TRIP_BACK_Y + TRIP_BACK_H / 2 + 5, 0);
  snprintf(b, sizeof b, "TRIPS %d", tripCount);
  txt(u8g2_font_helvB10_tr, C_TITLE, b, 14, 59, -1);
  if (!sdOk) { txt(u8g2_font_helvB10_tr, C_DIM, "NO SD CARD", SW / 2, 150, 0); return; }
  if (!tripCount) {
    txt(u8g2_font_helvB10_tr, C_DIM, "NO TRIPS YET", SW / 2, 140, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, "tap REC on the MAP tab to record", SW / 2, 158, 0);
    return;
  }
  tripScroll = constrain(tripScroll, 0, tripScrollMax());
  for (int i = tripScroll / TRIP_ROW_H; i < tripCount; i++) {
    int y = TRIP_ROW_Y + i * TRIP_ROW_H - tripScroll;
    if (y >= TRIP_LIST_END) break;
    if (y + TRIP_ROW_H < OY || y > OY + BAND) continue;
    tripRowBox(10, y, 214, TRIP_ROW_H - 4);
    tripLabel(tripName[i], b, sizeof b);
    txt(u8g2_font_helvB08_tr, C_WHITE, b, 16, y + 13, -1);
    const TripSum &s = tripSum[i];
    bool rec = tripIsRecording(i);
    if (s.state == 1) {
      snprintf(b, sizeof b, "%.1f km", s.km);
      txt(u8g2_font_helvB10_tr, C_AMBER, b, 166, y + 14, 1);
      char d[16]; durText(s.secs, d, sizeof d);
      snprintf(b, sizeof b, "%s   top %d km/h", d, (int)lroundf(s.vmax));
      txt(u8g2_font_helvB08_tr, C_SCALE, b, 16, y + 27, -1);
    } else txt(u8g2_font_helvB08_tr, C_SCALE, s.state < 0 ? "cannot read" : "...", 16, y + 27, -1);
    // right: DEL (asks first), REC while it is being recorded (cannot be deleted)
    if (rec) txt(u8g2_font_helvB08_tr, C_RED, "REC", 196, y + 20, 0);
    else btn(172, y + 3, 46, 26, "DEL", tripDelAsk == i);
  }
  // rows that went past the title row or the bottom: the card's inside again, its outline and title
  tripCardFill(TRIP_CARD_Y, TRIP_ROW_Y - 2); tripCardFill(TRIP_LIST_END, TRIP_CARD_Y + TRIP_CARD_H);
  FR(0, HEAD_H, SW, TRIP_CARD_Y - HEAD_H, C_BG); FR(0, TRIP_CARD_Y + TRIP_CARD_H, SW, TRIP_BACK_Y - TRIP_CARD_Y - TRIP_CARD_H, C_BG);
  if (cardStyle == 3) bevelBox(4, TRIP_CARD_Y, SW - 8, TRIP_CARD_H, 8, C_BORD, 0, false); else DRR(4, TRIP_CARD_Y, SW - 8, TRIP_CARD_H, RADI(6), C_BORD);
  snprintf(b, sizeof b, "TRIPS %d", tripCount);
  txt(u8g2_font_helvB10_tr, C_TITLE, b, 14, 59, -1);
  int mx = tripScrollMax();
  if (mx > 0) {
    int len = TRIP_LIST_END - TRIP_ROW_Y, th = max(16, len * len / (tripCount * TRIP_ROW_H));
    FR(229, TRIP_ROW_Y, 2, len, C_OFF);
    FR(228, TRIP_ROW_Y + (len - th) * tripScroll / mx, 4, th, C_AMBER);
  }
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
  // a row tapped: REPLAY on the map, or ASK AI about this ride
  if (tripActAsk >= 0 && tripActAsk < tripCount && POP_Y + POP_H >= OY && POP_Y <= OY + BAND) {
    FRR(POP_X - 2, POP_Y - 2, POP_W + 4, POP_H + 4, RADI(10), C_BG);
    FRR(POP_X, POP_Y, POP_W, POP_H, RADI(8), TH->pillOff);
    DRR(POP_X, POP_Y, POP_W, POP_H, RADI(8), C_AMBER);
    tripLabel(tripName[tripActAsk], b, sizeof b);
    txt(u8g2_font_helvB12_tr, C_TITLE, b, SW / 2, POP_Y + 26, 0);
    const TripSum &s = tripSum[tripActAsk];
    if (s.state == 1) {
      char d[16]; durText(s.secs, d, sizeof d);
      snprintf(b, sizeof b, "%.1f km   %s   top %d km/h", s.km, d, (int)lroundf(s.vmax));
      txt(u8g2_font_helvB08_tr, C_DIM, b, SW / 2, POP_Y + 46, 0);
    }
    if (!aiKeySaved()) btn(POP_X + 10, POP_BY, POP_W - 20, POP_BH, "REPLAY", true);   // no AI key: REPLAY alone
    else {
    if (!tripActAi) txt(u8g2_font_helvB08_tr, C_DIM, "no ECU log: AI cannot read it", SW / 2, POP_Y + 62, 0);
    btn(POP_X + 10, POP_BY, POP_W / 2 - 16, POP_BH, "REPLAY", true);
    int ax = POP_X + POP_W / 2 + 6, aw = POP_W / 2 - 16;
    if (tripActAi) btn(ax, POP_BY, aw, POP_BH, "ASK AI", true);
    else { DRR(ax, POP_BY, aw, POP_BH, RADI(5), C_OFF); txt(u8g2_font_helvB08_tr, C_OFF, "ASK AI", ax + aw / 2, POP_BY + POP_BH / 2 + 4, 0); }
    }
  }
}
// ---------------------------------------------------------------- ride numbers from the ECU log
// one pass over /track/<name>.ecu (one record a second): what the STATS page shows and the AI is told
struct TripStats {
  uint32_t n = 0, on = 0, run = 0, idle = 0, cut = 0, hot = 0, red = 0, trimN = 0, wideN = 0, moveN = 0, fixN = 0, o2n = 0, rhi = 0;
  float rpmS = 0, rpmM = 0, ectM = -99, ect0 = NAN, btS = 0, btMin = 99, btMax = 0, btI = 0, idS = 0, idS2 = 0, injI = 0,
        tpsS = 0, tpsM = 0, trimS = 0, kmS = 0, kmM = 0, o2lo = 9, o2hi = 0;
};
bool tripStatsRead(const char *ecuPath, TripStats &s) {
  s = TripStats();
  File f = SD.open(ecuPath);
  if (!f) return false;
  static EcuRec b[25];
  int got;
  while ((got = f.read((uint8_t *)b, sizeof b) / sizeof(EcuRec)) > 0) {
    for (int i = 0; i < got; i++) {
      EcuRec &r = b[i];
      s.n++;
      if (r.flags & EF_FIX) { s.fixN++; s.kmS += r.kmh; s.kmM = max(s.kmM, (float)r.kmh); if (r.kmh >= 5) s.moveN++; }
      if (!(r.flags & EF_ECU)) continue;
      s.on++;
      float ect = (float)r.ect - 40, bt = r.batt / 10.0f;
      if (isnan(s.ect0)) s.ect0 = ect;
      s.ectM = max(s.ectM, ect);
      if (r.rpm < 500) continue;                                 // key on, engine off: not counted as hot running
      s.run++;
      if (ect >= 110) s.hot++;
      if (ect >= 135) s.red++;                                   // the ECT number on the screen is red from here
      s.rpmS += r.rpm; s.rpmM = max(s.rpmM, (float)r.rpm); if (r.rpm > 7000) s.rhi++;
      s.tpsS += r.tps; s.tpsM = max(s.tpsM, (float)r.tps); if (r.tps > 70) s.wideN++;
      if (bt > 0) { s.btS += bt; s.btMin = min(s.btMin, bt); s.btMax = max(s.btMax, bt); }
      if (r.flags & EF_CUT) s.cut++;
      if (r.trim != -128) { s.trimS += r.trim; s.trimN++; }
      if (r.flags & EF_O2) { s.o2n++; s.o2lo = min(s.o2lo, r.o2 / 100.0f); s.o2hi = max(s.o2hi, r.o2 / 100.0f); }
      if (r.tps < 3 && ect >= 70 && r.rpm < 2500 && (!(r.flags & EF_FIX) || r.kmh < 3)) {
        s.idle++; s.idS += r.rpm; s.idS2 += (float)r.rpm * r.rpm; s.injI += r.inj / 100.0f; s.btI += bt;
      }
    }
  }
  f.close();
  return s.n > 0;
}
// the ride's ECU log is there and at least a minute long (what the AI summary needs)
static bool tripHasEcu(int i) {
  char p[40], e[40];
  snprintf(p, sizeof p, "/track/%s.gpx", tripName[i]);
  ecuPathOf(p, e, sizeof e);
  File f = SD.open(e);
  if (!f) return false;
  bool ok = f.size() >= 60 * sizeof(EcuRec);
  f.close();
  return ok;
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
  tripScroll = constrain(tripScroll, 0, tripScrollMax());
}
// the route on the map, screen = zoom-mapZ pixel - (ox, oy): driven part red, the rest dim
void replayRoute(const MapView &v, double ox, double oy) {
  if (v.y + v.h < OY || v.y > OY + BAND) return;
  const double k = 1.0 / (1 << (TRAIL_Z - mapZ));
  double mx, my; latLonToPx(rpVal.lat, rpVal.lon, mx, my);
  float cx = mx - ox, cy = my - oy;
  rotPt(cx, cy);                                     // heading up: turned round the bike (map_track.h)
  // one piece of the route (zoom-15 points, times ta..tb): red once ridden, dim ahead, split at the bike
  auto piece = [&](int32_t pax, int32_t pay, int32_t pbx, int32_t pby, double ta, double tb) {
    float ax = pax * k - ox, ay = pay * k - oy, bx = pbx * k - ox, by = pby * k - oy;
    rotPt(ax, ay); rotPt(bx, by);
    if ((ax < -40 && bx < -40) || (ax > SW + 40 && bx > SW + 40) || (ay < OY - 40 && by < OY - 40) || (ay > OY + BAND + 40 && by > OY + BAND + 40)) return;
    bool split = ta < replayT && replayT < tb;
    for (int t = 0; t < 2; t++) {
      if (split) {
        float x0 = ax + t, y0 = ay, x1 = cx + t, y1 = cy;
        if (clipLine(x0, y0, x1, y1, v)) G->drawLine(lroundf(x0), lroundf(y0) - OY, lroundf(x1), lroundf(y1) - OY, C_RED);
        x0 = cx + t; y0 = cy; x1 = bx + t; y1 = by;
        if (clipLine(x0, y0, x1, y1, v)) G->drawLine(lroundf(x0), lroundf(y0) - OY, lroundf(x1), lroundf(y1) - OY, C_DIM);
      } else {
        float x0 = ax + t, y0 = ay, x1 = bx + t, y1 = by;
        if (clipLine(x0, y0, x1, y1, v)) G->drawLine(lroundf(x0), lroundf(y0) - OY, lroundf(x1), lroundf(y1) - OY, tb <= replayT ? C_RED : C_DIM);
      }
    }
  };
  // the window of every point (dp) replaces the thinned steps it reaches into; its ends are joined to them
  const long s = rpStride;
  bool det = dpN >= 2;
  long A = dpN0, B = dpN0 + dpN - 1;                 // the ride's points the window holds
  int ia = det ? (int)(A / s) : rpN, ib = det ? (int)min((long)rpN - 1, (B + s - 1) / s) : rpN;   // thinned points just outside it
  for (int i = 0; i + 1 < rpN; i++) {
    if (det && i >= ia && i < ib) continue;
    piece(rp[i].x, rp[i].y, rp[i + 1].x, rp[i + 1].y, rp[i].t, rp[i + 1].t);
  }
  if (det) {
    if (A > (long)ia * s) piece(rp[ia].x, rp[ia].y, dp[0].x, dp[0].y, rp[ia].t, dp[0].t);
    for (int j = 0; j + 1 < dpN; j++) piece(dp[j].x, dp[j].y, dp[j + 1].x, dp[j + 1].y, dp[j].t, dp[j + 1].t);
    if (B < (long)ib * s) piece(dp[dpN - 1].x, dp[dpN - 1].y, rp[ib].x, rp[ib].y, dp[dpN - 1].t, rp[ib].t);
  }
}
// play / speed / seek strip over the bottom of the map (where it is depends on the layout)
int rsX0 = 4, rsX1 = SW - 4, rsY = TAB_Y - 26;
static void replayStripPos() {
  if (mapBig) { rsX0 = 4; rsX1 = SW - 4; rsY = SH - 26; }   // full-screen map: at the bottom of the screen
  else if (mapLayout == 1) { rsX0 = 4; rsX1 = SW - 4; rsY = HEAD_H + 134 - 24; }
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
  if (mapBig || mapLayout == 0) mapFull(); else if (mapLayout == 1) mapSplit(); else mapPanel();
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
    if (!mapBig && y >= TAB_Y - 6) return false;    // tab bar: openPage() ends the replay
    if (!mapBig && tripsButtonHit(x, y)) { replayStop(); page = PAGE_TRIPS; return true; }   // EXIT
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
    if (mapBig) { mapBig = false; mapLoaded = false; return true; }   // full-screen map: any other tap = back
    if (zoomHit(x, y)) { mapZoomNext(); return true; }
    // the REPLAY box (where REC is when live): the ride's STATS
    bool box = mapLayout == 1 ? x < 72 && y >= HEAD_H && y < HEAD_H + 28
             : mapLayout == 2 ? x >= 100 && x < 168 && y >= 56 && y < 100
             : x < 130 && y >= REC_Y - 16 && y < REC_Y + 16;
    if (box) { statsOpen(); return true; }
    // the map itself: full screen (the replay keeps playing)
    MapView v = mapView();
    if (mapLayout == 0 ? y >= MAP_Y0 + 40 && y < TAB_Y - 60 && x >= 100
                       : x >= v.x && x < v.x + v.w && y >= v.y && y < v.y + v.h - 26) { mapBig = true; mapLoaded = false; }
    return true;
  }
  if (tripsButtonHit(x, y)) { tripsScanned = false; tripDelAsk = tripActAsk = -1; page = PAGE_TRIPS; return true; }
  if (page == PAGE_TRIPS) {
    if (tripActAsk >= 0) {                           // the popup takes every tap: REPLAY, ASK AI, anything else closes it
      int i = tripActAsk;
      tripActAsk = -1;
      if (i < tripCount && y >= POP_BY - 8 && y < POP_BY + POP_BH + 8 && x >= POP_X && x < POP_X + POP_W) {
        if (!aiKeySaved() || x < POP_X + POP_W / 2) { if (replayLoad(i)) page = 3; }   // no AI key: the whole row is REPLAY
        else if (tripActAi) aiOpenTrip(tripName[i]);
      }
      return true;
    }
    if (tripDelAsk >= 0) {                           // the popup takes every tap: YES deletes, anything else cancels
      int i = tripDelAsk;
      tripDelAsk = -1;
      if (y >= POP_BY - 8 && y < POP_BY + POP_BH + 8 && x >= POP_X && x < POP_X + POP_W / 2) tripDelete(i);
      return true;
    }
    if (y >= TAB_Y - 6) return false;                // tab bar
    if (y >= TRIP_BACK_Y - 2 && y < TAB_Y - 6) { page = 3; return true; }   // BACK under the card
    if (y < TRIP_ROW_Y) return true;
    if (y < TRIP_ROW_Y || y >= TRIP_LIST_END) return true;
    int i = (y - TRIP_ROW_Y + tripScroll) / TRIP_ROW_H;
    if (i < 0 || i >= tripCount) return true;
    if (x >= 168) {                                  // DEL: ask first (popup)
      if (!tripIsRecording(i)) tripDelAsk = i;
      return true;
    }
    tripActAsk = i; tripActAi = tripHasEcu(i);       // REPLAY / ASK AI popup
    return true;
  }
  return false;
}
// from loop(): work out the summaries of the rows on screen, one file per call
void tripsLoop() {
  if (page != PAGE_TRIPS || !tripsScanned) return;
  for (int i = tripScroll / TRIP_ROW_H; i < tripCount && i <= (tripScroll + TRIP_LIST_END - TRIP_ROW_Y) / TRIP_ROW_H; i++)
    if (tripSum[i].state == 0) { tripSummarize(i); return; }
}
