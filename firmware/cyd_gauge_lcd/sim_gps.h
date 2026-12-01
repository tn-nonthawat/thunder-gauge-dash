#pragma once
// Simulated GPS for SIMULATION mode (included from cyd_gauge_lcd.ino after map_track.h, called from demoValues()).
// The bike drives along the roads of the SD card map: it starts on the biggest road near the middle of the map,
// follows the road pixels ahead, sometimes turns off at a junction and turns round at a dead end. Speed comes from
// the engine simulation. It also makes up the rest of a GPS fix: satellites with signal, HDOP, altitude, time.
// Without a road map it drives a 250 m circle around the middle of the map (or Bangkok).

struct RoadWalker {
  bool ok = false, tried = false;
  int z = 14;
  double px = 0, py = 0;     // position in zoom-z map pixels
  float hd = 0;              // heading, degrees: 0 = north, 90 = east
  float course = 0;          // smoothed heading for the arrow
  float acc = 0;             // distance still to drive, pixels
  int hold = 0;              // steps to keep going straight after taking a turn
  float circ = 0;            // fallback circle: distance driven, m
} wk;

// one map byte at zoom wk.z, from the SD card (the tile file stays open while we are on it)
static File wkFile;
static long wkTx = LONG_MIN, wkTy = LONG_MIN;
static uint8_t wkPix(long x, long y) {
  long tx = x >> 8, ty = y >> 8;
  if (tx != wkTx || ty != wkTy) {
    if (wkFile) wkFile.close();
    char p[40]; snprintf(p, sizeof p, "/map/%d/%ld/%ld.bin", wk.z, tx, ty);
    wkFile = SD.open(p, FILE_READ);
    wkTx = tx; wkTy = ty;
  }
  if (!wkFile) return 0x08;
  wkFile.seek((uint32_t)(y & 255) * TILE + (x & 255));
  int v = wkFile.read();
  return v < 0 ? 0x08 : (uint8_t)v;
}
static int roadClass(uint8_t v) { return ((v >> 4) & 1) << 1 | ((v >> 2) & 1); }   // 0 none, 1 small .. 3 big
static bool roadAt(double x, double y) { return roadClass(wkPix(lround(x), lround(y))) > 0; }
static void aheadPt(float deg, float r, double &x, double &y) {
  x = wk.px + sinf(deg * DEG_TO_RAD) * r; y = wk.py - cosf(deg * DEG_TO_RAD) * r;
}

// start: the nearest big road (class 3, else 2, else any) to the middle of the map, read through mapBuf
static void walkerStart() {
  wk.tried = true;
  if (!mapOk || !mapBuf || mapFormat < 2) return;
  wk.z = mapZOk[14] ? 14 : mapZOk[15] ? 15 : 13;
  double cx, cy;
  latLonToPxZ(simLat0, simLon0, wk.z, cx, cy);
  int keepZ = mapZ;
  mapZ = wk.z;
  mapLoad(cx, cy);                                  // 240 x 256 bytes around the middle
  long best = LONG_MAX; int bx = -1, by = -1, bc = 0;
  for (int y = 0; y < mapBH; y++)
    for (int x = 0; x < mapBW; x++) {
      int c = roadClass(mapBuf[(size_t)y * mapBW + x]);
      if (!c) continue;
      long d = (long)(x - mapBW / 2) * (x - mapBW / 2) + (long)(y - mapBH / 2) * (y - mapBH / 2);
      if (c > bc || (c == bc && d < best)) { bc = c; best = d; bx = x; by = y; }
    }
  int32_t ox = mapOX, oy = mapOY;
  mapZ = keepZ;
  mapLoaded = false;                                // the map tab reloads around the bike
  if (bx < 0) return;
  wk.px = ox + bx; wk.py = oy + by;
  // first heading: the direction with the most road around
  int bestN = -1;
  for (int a = 0; a < 360; a += 15) {
    int n = 0;
    for (int r = 3; r <= 12; r += 3) { double x, y; wk.hd = a; aheadPt(a, r, x, y); n += roadAt(x, y); }
    if (n > bestN) { bestN = n; wk.course = a; }
  }
  wk.hd = wk.course;
  wk.ok = true;
  Serial.printf("sim road start z%d (%.0f, %.0f) class %d heading %.0f\n", wk.z, wk.px, wk.py, bc, wk.hd);
}

// one 2-pixel step along the road
static void walkerStep() {
  static const int DEV[] = {0, 12, -12, 25, -25, 40, -40, 55, -55, 70, -70, 85, -85};
  bool ok[13];
  int nOk = 0;
  for (int i = 0; i < 13; i++) {
    double x, y;
    aheadPt(wk.hd + DEV[i], 4, x, y);
    ok[i] = roadAt(x, y);
    if (ok[i]) { double x2, y2; aheadPt(wk.hd + DEV[i], 7, x2, y2); ok[i] = roadAt(x2, y2); }   // a road, not a speck
    nOk += ok[i];
  }
  int pick = -1;
  if (nOk) {
    bool straight = ok[0] || ok[1] || ok[2] || ok[3] || ok[4];
    int side[2] = {-1, -1};                        // a branch to the right (+) / left (-), 55..85 degrees
    for (int i = 7; i < 13; i++) if (ok[i]) { int s = DEV[i] > 0 ? 0 : 1; if (side[s] < 0) side[s] = i; }
    if (wk.hold > 0) wk.hold--;
    else if (straight && (side[0] >= 0 || side[1] >= 0) && random(100) < 35) {   // junction: turn off now and then
      int s = side[0] >= 0 && side[1] >= 0 ? random(2) : side[0] >= 0 ? 0 : 1;
      pick = side[s]; wk.hold = 12;
    }
    if (pick < 0) for (int i = 0; i < 13; i++) if (ok[i]) { pick = i; break; }   // closest to straight on
  }
  float dev;
  if (pick >= 0) dev = DEV[pick];
  else {                                           // nothing ahead: look further round, else turn back
    dev = 180;
    for (int a = 100; a <= 170; a += 14) {
      double x, y;
      aheadPt(wk.hd + a, 5, x, y); if (roadAt(x, y)) { dev = a; break; }
      aheadPt(wk.hd - a, 5, x, y); if (roadAt(x, y)) { dev = -a; break; }
    }
    wk.hold = 4;
  }
  float mv = wk.hd + dev * 0.6f;                   // move part way into the new direction: rounder curves
  wk.px += sinf(mv * DEG_TO_RAD) * 2; wk.py -= cosf(mv * DEG_TO_RAD) * 2;
  wk.hd = fmodf(wk.hd + dev * 0.7f + 360, 360);
}

// made-up satellites, HDOP, altitude, fix type: refreshed once a second as from the GPS on the gauge
static void simGpsInfo(uint32_t now) {
  static uint32_t at = 0;
  if (now - at < 1000) return;
  at = now;
  static const uint8_t PRN[12] = {2, 5, 7, 9, 13, 15, 18, 20, 27, 30, 71, 77};
  static const uint8_t SYS[12] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2};
  static const uint8_t EL[12] = {62, 38, 15, 71, 44, 22, 55, 9, 33, 48, 28, 66};
  static const uint16_t AZ[12] = {20, 155, 290, 75, 210, 330, 120, 250, 5, 180, 100, 300};
  TglGps &g = gpsInfo;
  g.fixQ = 1; g.fixType = 3;
  int n = min(12, (int)TGL_SATS), used = 0;
  float t = now / 60000.0f;                       // the sky turns slowly
  for (int i = 0; i < n; i++) {
    TglSat &s = g.sat[i];
    s.sys = SYS[i]; s.prn = PRN[i]; s.elev = EL[i];
    s.az2 = (uint8_t)(((int)(AZ[i] + t * 4) % 360) / 2);
    int snr = EL[i] < 12 ? 0 : 22 + EL[i] / 4 + (int)random(-3, 4);
    s.snr = snr; s.used = snr >= 26 && used < 9; used += s.used;
  }
  g.n = n; g.used = used; g.view = n;
  g.hdop100 = 80 + random(0, 25); g.pdop100 = g.hdop100 + 60;
  g.altCm = 2500 + (int32_t)(400 * sinf(t * 3));
  gpsInfoAt = now;
}

// GPS time: the build time (Thai time) plus the time since power-on, as UTC hhmmss / ddmmyy like NMEA
static void simGpsTime(uint32_t &utc, uint32_t &date) {
  static const char *MON = "JanFebMarAprMayJunJulAugSepOctNovDec";
  static long base = -1;
  if (base < 0) {
    char m[4] = {__DATE__[0], __DATE__[1], __DATE__[2], 0};
    int mo = (strstr(MON, m) - MON) / 3 + 1, d = atoi(__DATE__ + 4), y = atoi(__DATE__ + 7);
    int hh = atoi(__TIME__), mi = atoi(__TIME__ + 3), ss = atoi(__TIME__ + 6);
    base = daysFromCivil(y, mo, d) * 86400L + hh * 3600L + mi * 60 + ss - 7 * 3600L;   // to UTC
  }
  long t = base + millis() / 1000;
  int Y, M, D;
  civilFromDays(t / 86400, Y, M, D);
  long s = t % 86400;
  utc = (s / 3600) * 10000 + ((s / 60) % 60) * 100 + s % 60;
  date = D * 10000 + M * 100 + Y % 100;
}

void simGps(Values &v, float dt) {
  uint32_t now = millis();
  if (!wk.tried) walkerStart();
  float meters = v.speed / 3.6f * dt;
  if (wk.ok) {
    double mpp = 156543.03392 * cos(simLat0 * DEG_TO_RAD) / ldexp(1.0, wk.z);
    wk.acc += meters / mpp;
    int steps = 0;
    while (wk.acc >= 2 && steps++ < 20) { wk.acc -= 2; walkerStep(); }
    double n = ldexp((double)TILE, wk.z);
    v.lon = wk.px / n * 360 - 180;
    v.lat = atan(sinh(PI * (1 - 2 * wk.py / n))) * RAD_TO_DEG;
    float d = fmodf(wk.hd - wk.course + 540, 360) - 180;
    wk.course = fmodf(wk.course + d * min(1.0f, dt * 3) + 360, 360);
    v.course = wk.course;
  } else {                                         // no road map: a circle
    wk.circ += meters;
    const float RC = 250;
    float a = wk.circ / RC;
    v.lat = simLat0 + RC * sinf(a) / 110540.0;
    v.lon = simLon0 + RC * cosf(a) / (111320.0 * cos(simLat0 * DEG_TO_RAD));
    v.course = fmodf(360 - fmodf(a * RAD_TO_DEG, 360), 360);
  }
  v.fix = true;
  simGpsTime(v.utc, v.date);
  simGpsInfo(now);
  v.sats = gpsInfo.used;
}
