#pragma once
// MAP tab and track log (included from cyd_gauge_lcd.ino after its drawing helpers).
// Map: road map (heading up or north up, SETTINGS > LOOK > MAP TURNS) at zoom 13, 14 or 15 (tap the scale bar to switch, remembered) from the Dragon Radar tiles on the SD card (/map/<z>/<x>/<y>.bin, 256 x 256
// bytes, format 2: bits 4+2 = road class, bits 7-5 = hill shade, bit 3 = no data), the GPS position from the
// gauge and the trail ridden since power-on. The bike stays in the middle: as it moves, the strips of map that
// come in are read from the card.
// Track log: switched on/off by tapping the REC chip on the map (remembered across power-offs). While on, with a
// GPS fix the ride is written to /track/<YYYY-MM-DD_HHMM>.gpx (Thai time) on the SD card, a new file per start,
// one point per 10 m moved, saved every 30 s (a sudden power cut loses at most that). The files are standard GPX,
// the same folder and format as the Dragon Radar's track list.
#include <SD.h>
#include <SPI.h>

#define PIN_SD_CS 5                              // CYD micro-SD slot on VSPI: SCK 18, MISO 19, MOSI 23, CS 5
const int TILE = 256, Z_MIN = 13, Z_MAX = 15, TRAIL_Z = 15;   // trail points are kept in zoom-15 pixels
int mapZ = 14;                                   // zoom shown now
bool mapZOk[Z_MAX + 1] = {};                      // which zoom folders the card has
bool mapOver15 = false;                            // no /map/15: zoom 15 = the zoom 14 map shown 2x (as Dragon Radar's "Z14 x2")
static bool zoomUsable(int z) { return z >= Z_MIN && z <= Z_MAX && (mapZOk[z] || (z == 15 && mapOver15)); }
const int MAP_Y0 = HEAD_H, MAP_W = SW, MAP_H = TAB_Y - HEAD_H;   // screen area of the map: 240 x 256 (ECU values float on it)
const size_t MAP_BYTES = (size_t)SW * SH;        // room for the full-screen map (240 x 320)
uint32_t mapReadMs = 0;                          // time spent reading the map from the card (frame timing log)
bool mapBig = false;                             // MAP: tapped to the whole screen
// the map turns with the bike (SETTINGS > LOOK > MAP TURNS), except full screen: north up there, so the whole
// screen is filled (a turned map only reaches a circle of it)
static inline bool mapTurns() { return mapHeadUp && !mapBig; }
uint8_t *mapBuf = nullptr;                       // mapBW x mapBH map bytes, top-left = (mapOX, mapOY) at zoom mapZ
// FULL draws the buffer 1:1 (240 x 256); SPLIT / PANEL keep the bike in the middle of a 240-wide view, so there the
// same 61 KB is laid out 320 x 192: 40 px spare at each side, no black edge while the bike moves before a re-read
int mapBW = MAP_W, mapBH = MAP_H;
bool replayOn = false;                            // TRIPS: a saved ride is being replayed on the MAP tab (trips.h)
Values rpVal;                                     // what the replay shows now (position, ECU values, clock)
void replayLoop(uint32_t now);
void replayDraw();
void replayLabel(char *b, size_t n);
struct MapView { int x, y, w, h; };            // a map area on screen (SPLIT / PANEL / replay)
void replayRoute(const MapView &v, double ox, double oy);
// HEADING UP (SETTINGS > LOOK > MAP TURNS): the map is kept as a square round the bike (276 x 276 fits in
// MAP_BYTES) and drawn turned so the way the bike goes points up; past the square's reach (the far corners of
// the bigger views) is background. North-up screen points are turned with rotPt() while rotOn.
const int ROT_B = 276;
float mapRot = 0;                                 // the angle the map is drawn at (deg from north), eased toward the course
bool rotOn = false;
float rotCx = 0, rotCy = 0, rotC = 1, rotS = 0;
static inline void rotPt(float &x, float &y) {
  if (!rotOn) return;
  float dx = x - rotCx, dy = y - rotCy;
  x = rotCx + dx * rotC + dy * rotS; y = rotCy - dx * rotS + dy * rotC;
}
// the buffer's size for the view shown now; the bike is kept in its middle (mapTrackLoop re-reads as it moves)
static void mapWant(int &W, int &H) {
  if (mapTurns()) { W = H = ROT_B; return; }
  if (mapBig) { W = SW; H = SH; return; }                     // full screen 240 x 320: the whole buffer
  if (mapLayout == 0) { W = 264; H = 280; return; }            // FULL 240 x 256 + 12 px each side
  W = 320; H = MAP_W * MAP_H / W;                              // SPLIT / PANEL: 320 x 192
}
static void rotBegin(float cx, float cy) {
  rotOn = mapTurns(); rotCx = cx; rotCy = cy;
  float a = mapRot * DEG_TO_RAD; rotC = cosf(a); rotS = sinf(a);
}
int32_t mapOX = 0, mapOY = 0;
bool mapLoaded = false, sdOk = false, mapOk = false;
uint32_t sdHz = 0;                                // SD clock in use
int mapFormat = 1;
uint16_t mapLut[256];

static void latLonToPxZ(double lat, double lon, int z, double &px, double &py) {
  double n = ldexp((double)TILE, z);
  lat = constrain(lat, -85.0511, 85.0511);
  double s = sin(lat * DEG_TO_RAD);
  px = (lon + 180.0) / 360.0 * n;
  py = (0.5 - log((1 + s) / (1 - s)) / (4 * PI)) * n;
}
static void latLonToPx(double lat, double lon, double &px, double &py) { latLonToPxZ(lat, lon, mapZ, px, py); }
static double metersPerPx(double lat) { return 156543.03392 * cos(lat * DEG_TO_RAD) / ldexp(1.0, mapZ); }

// road style in the screen's amber: big roads bright, small roads dim, hills a faint warm shade on black
void mapMakeLut() {
  for (int v = 0; v < 256; v++) {
    int road = mapFormat >= 2 ? (((v >> 4) & 1) << 1 | ((v >> 2) & 1)) : 0;
    int shade = mapFormat >= 2 ? (v >> 5) : (v >> 5);          // 0..7
    uint16_t c;
    if (road == 3) c = TH->road3;
    else if (road == 2) c = TH->road2;
    else if (road == 1) c = TH->road1;
    else if (v & 0x08) c = C_BG;
    else c = lerp565(C_BG, TH->off, shade / 7.0f * 0.7f);   // hills: a faint shade of the theme
    mapLut[v] = c;
  }
}

// middle of the area the card has (zoom 14, or the first zoom it has): where the simulation drives
bool mapBboxOk = false; double mapMidLat = 0, mapMidLon = 0;   // bbox= in /map/meta.txt
void mapFindCentre() {   // from setSim(): scanning the folders takes ~10 s on a big card, so only without a bbox
  if (!mapOk) return;
  if (mapBboxOk) { simLat0 = mapMidLat; simLon0 = mapMidLon; Serial.printf("map centre %.5f, %.5f (bbox)\n", simLat0, simLon0); return; }
  int z = mapZOk[14] ? 14 : mapZOk[13] ? 13 : mapZOk[15] ? 15 : 0;
  if (!z) return;
  char d[24]; snprintf(d, sizeof d, "/map/%d", z);
  File dir = SD.open(d);
  if (!dir) return;
  long x0 = LONG_MAX, x1 = LONG_MIN;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    if (f.isDirectory()) { long x = atol(f.name()); x0 = min(x0, x); x1 = max(x1, x); }
    f.close();
  }
  dir.close();
  if (x0 > x1) return;
  char dx[32]; snprintf(dx, sizeof dx, "/map/%d/%ld", z, (x0 + x1) / 2);
  dir = SD.open(dx);
  if (!dir) return;
  long y0 = LONG_MAX, y1 = LONG_MIN;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    if (!f.isDirectory()) { long y = atol(f.name()); y0 = min(y0, y); y1 = max(y1, y); }
    f.close();
  }
  dir.close();
  if (y0 > y1) return;
  double n = ldexp((double)TILE, z), px = (x0 + x1 + 1) / 2.0 * TILE, py = (y0 + y1 + 1) / 2.0 * TILE;
  simLon0 = px / n * 360 - 180;
  simLat0 = atan(sinh(PI * (1 - 2 * py / n))) * RAD_TO_DEG;
  Serial.printf("map centre %.5f, %.5f (zoom %d)\n", simLat0, simLon0, z);
}

void mapBgStart();
void trailAlloc();
bool mapBegin() {
  mapBuf = (uint8_t *)malloc(MAP_BYTES);
  mapBgStart();                                   // now, while the heap is in large blocks
  trailAlloc();
  SPI.begin(18, 19, 23, PIN_SD_CS);
  // SD clock: 40 MHz reads the map about twice as fast as 20; a card that does not start at 40 (or cannot read
  // its own map file there) gets 20 MHz
  sdHz = 40000000;
  sdOk = SD.begin(PIN_SD_CS, SPI, sdHz);
  if (sdOk) { File t = SD.open("/map/meta.txt", FILE_READ); if (t) { sdOk = t.read() >= 0; t.close(); } }
  if (!sdOk) { SD.end(); sdHz = 20000000; sdOk = SD.begin(PIN_SD_CS, SPI, sdHz); }
  if (sdOk) {
    File f = SD.open("/map/meta.txt", FILE_READ);
    if (f) {
      while (f.available()) {
        String l = f.readStringUntil('\n'); l.trim();
        if (l.startsWith("format=")) mapFormat = l.substring(7).toInt();
        else if (l.startsWith("bbox=")) {          // lon0,lat0,lon1,lat1: the middle is where the simulation drives
          double lo0, la0, lo1, la1;
          if (sscanf(l.c_str() + 5, "%lf,%lf,%lf,%lf", &lo0, &la0, &lo1, &la1) == 4 && lo1 > lo0 && la1 > la0) {
            mapBboxOk = true; mapMidLat = (la0 + la1) / 2; mapMidLon = (lo0 + lo1) / 2;
          }
        }
      }
      f.close();
      for (int z = Z_MIN; z <= Z_MAX; z++) {
        char d[12]; snprintf(d, sizeof d, "/map/%d", z);
        mapZOk[z] = SD.exists(d);
        mapOk |= mapZOk[z];
      }
      mapOver15 = !mapZOk[15] && mapZOk[14];
    }
  }
  mapMakeLut();
  Serial.printf("sd %d at %lu MHz\n", sdOk, (unsigned long)(sdHz / 1000000));
  Serial.printf("sd %d map %d (format %d, zoom 13:%d 14:%d 15:%d) buffer %s\n", sdOk, mapOk, mapFormat,
                mapZOk[13], mapZOk[14], mapZOk[15] + 2 * mapOver15, mapBuf ? "ok" : "FAILED");
  return mapOk && mapBuf;
}

// read the map around (px, py) from the card into mapBuf.
// Moving on: the bytes already in mapBuf are shifted and only the strips that came into view are read (one SD read
// of a 36 px strip instead of the whole 61 KB, so the map no longer stalls while moving or in a fast replay).
// Zoom 15 without /map/15: from the zoom 14 tiles, every zoom 14 pixel becomes 2 x 2 pixels.
static uint8_t mapChunk[16 * TILE];
// read map pixels [ax0, ax1) x [ay0, ay1) (zoom mapZ, inside the buffer) from the card; clears them first
static void mapClearRect(int32_t ax0, int32_t ay0, int32_t ax1, int32_t ay1) {
  for (int32_t y = ay0; y < ay1; y++) memset(mapBuf + (size_t)(y - mapOY) * mapBW + (ax0 - mapOX), 0x08, ax1 - ax0);
}
static void mapLoadRect(int32_t ax0, int32_t ay0, int32_t ax1, int32_t ay1, bool clear = true) {
  if (clear) for (int32_t y = ay0; y < ay1; y++) memset(mapBuf + (size_t)(y - mapOY) * mapBW + (ax0 - mapOX), 0x08, ax1 - ax0);
  const bool x2 = mapZ == 15 && !mapZOk[15] && mapOver15;
  const int z = x2 ? 14 : mapZ, sh = x2 ? 1 : 0;
  // the rectangle in the pixels of the tiles that are read (half size for x2)
  int32_t sx0 = ax0 >> sh, sy0 = ay0 >> sh, sx1 = (ax1 + sh) >> sh, sy1 = (ay1 + sh) >> sh;
  for (int32_t ty = sy0 / TILE; ty <= (sy1 - 1) / TILE; ty++)
    for (int32_t tx = sx0 / TILE; tx <= (sx1 - 1) / TILE; tx++) {
      int32_t x0 = tx * TILE, y0 = ty * TILE;
      int c0 = max(sx0, x0) - x0, c1 = min(sx1, x0 + TILE) - x0;
      int r0 = max(sy0, y0) - y0, r1 = min(sy1, y0 + TILE) - y0;
      char path[40];
      snprintf(path, sizeof path, "/map/%d/%ld/%ld.bin", z, (long)tx, (long)ty);
      File f = SD.open(path, FILE_READ);
      if (!f) continue;
      f.seek((uint32_t)r0 * TILE);
      for (int r = r0; r < r1; r += 16) {             // 16 whole rows at a time: faster than a seek per row
        int rows = min(16, r1 - r);
        if (f.read(mapChunk, rows * TILE) != (size_t)(rows * TILE)) break;
        for (int i = 0; i < rows; i++) {
          const uint8_t *src = mapChunk + i * TILE;
          if (!x2) {
            memcpy(mapBuf + (size_t)(y0 + r + i - mapOY) * mapBW + (x0 + c0 - mapOX), src + c0, c1 - c0);
            continue;
          }
          for (int d = 0; d < 2; d++) {
            int32_t my = 2 * (y0 + r + i) + d;
            if (my < ay0 || my >= ay1) continue;
            uint8_t *dst = mapBuf + (size_t)(my - mapOY) * mapBW - mapOX;
            for (int c = c0; c < c1; c++) {
              int32_t mx = 2 * (x0 + c);
              if (mx >= ax0 && mx < ax1) dst[mx] = src[c];
              if (mx + 1 >= ax0 && mx + 1 < ax1) dst[mx + 1] = src[c];
            }
          }
        }
      }
      f.close();
    }
}
static int mapLoadedZ = -1, mapLoadedW = 0, mapLoadedH = 0;        // zoom and layout of what is in mapBuf
// The strips that come in as the bike moves are read from the card on the other core (a task), so the screen
// keeps drawing meanwhile: the strips are at the buffer's edge, outside what is shown (most of all heading up).
// While it reads, nothing else may move the buffer, change the zoom or free it: mapBgWait() first.
static TaskHandle_t mapBgTask = nullptr;
volatile bool mapBgBusy = false;
static int32_t mapBgR[2][4];
static int mapBgN = 0;
static void mapBgLoop(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    uint32_t t0 = millis();
    for (int i = 0; i < mapBgN; i++) mapLoadRect(mapBgR[i][0], mapBgR[i][1], mapBgR[i][2], mapBgR[i][3], false);
    mapReadMs += millis() - t0;
    mapBgBusy = false;
  }
}
void mapBgWait() { while (mapBgBusy) vTaskDelay(1); }
void mapBgStart() {
  if (!mapBgTask) xTaskCreatePinnedToCore(mapBgLoop, "mapbg", 4096, nullptr, 1, &mapBgTask, 0);
  Serial.printf("map task %s\n", mapBgTask ? "ok" : "FAILED (strips read in the loop)");
}
void mapLoad(double px, double py) {
  mapBgWait();
  uint32_t t0 = millis();
  int W, H;
  mapWant(W, H);
  int32_t nOX = (int32_t)px - W / 2, nOY = (int32_t)py - H / 2;
  int32_t dx = nOX - mapOX, dy = nOY - mapOY;
  bool shift = mapLoaded && mapLoadedZ == mapZ && mapLoadedW == W && mapLoadedH == H && labs(dx) < W / 2 && labs(dy) < H / 2;
  mapBW = W; mapBH = H;
  if (!shift) {
    mapOX = nOX; mapOY = nOY;
    mapLoadRect(mapOX, mapOY, mapOX + W, mapOY + H);
  } else if (dx || dy) {
    // move what is there: row by row, in the order that does not overwrite rows still to be moved
    int n = W - labs(dx), srcX = dx > 0 ? dx : 0, dstX = dx > 0 ? 0 : -dx;
    if (dy >= 0) { for (int r = 0; r + dy < H; r++) memmove(mapBuf + (size_t)r * W + dstX, mapBuf + (size_t)(r + dy) * W + srcX, n); }
    else { for (int r = H - 1; r + dy >= 0; r--) memmove(mapBuf + (size_t)r * W + dstX, mapBuf + (size_t)(r + dy) * W + srcX, n); }
    mapOX = nOX; mapOY = nOY;
    // then the strips that came into view: cleared now, read on the other core (here if there is no task)
    int32_t r[2][4]; int k = 0;
    if (dx > 0) { int32_t a[4] = {nOX + W - dx, nOY, nOX + W, nOY + H}; memcpy(r[k++], a, sizeof a); }
    else if (dx < 0) { int32_t a[4] = {nOX, nOY, nOX - dx, nOY + H}; memcpy(r[k++], a, sizeof a); }
    if (dy > 0) { int32_t a[4] = {nOX, nOY + H - dy, nOX + W, nOY + H}; memcpy(r[k++], a, sizeof a); }
    else if (dy < 0) { int32_t a[4] = {nOX, nOY, nOX + W, nOY - dy}; memcpy(r[k++], a, sizeof a); }
    for (int i = 0; i < k; i++) mapClearRect(r[i][0], r[i][1], r[i][2], r[i][3]);
    if (mapBgTask && k) {
      memcpy(mapBgR, r, sizeof r); mapBgN = k; mapBgBusy = true;
      xTaskNotifyGive(mapBgTask);
    } else for (int i = 0; i < k; i++) mapLoadRect(r[i][0], r[i][1], r[i][2], r[i][3], false);
  }
  mapLoadedZ = mapZ; mapLoadedW = W; mapLoadedH = H; mapLoaded = true;
  uint32_t ms = millis() - t0;
  if (!shift) mapReadMs += ms;                       // strips: counted by the task
  static uint32_t logAt = 0;
  if (!shift || millis() - logAt > 5000) {          // timing, not on every strip
    logAt = millis();
    Serial.printf("map %s %ld,%ld: %lu ms\n", shift ? "strip" : "full", (long)dx, (long)dy, (unsigned long)ms);
  }
}

// ---------------------------------------------------------------- position, trail, GPX log
bool havePos = false;                            // a fix since power-on (the last position stays on the map)
double posLat = 0, posLon = 0;
const int TRAIL_N = 1500;                        // last ~15 km at one point per 10 m
// in IRAM (32-bit reads / writes only: element by element), which ordinary malloc cannot use: 12 KB less of the
// scarce 8-bit memory, which the SD library needs for every open file (mapBegin)
int32_t *trailX = nullptr, *trailY = nullptr;
// memory for 32-bit-only data: IRAM-only (below 0x400A0000; above it is DRAM seen from the instruction side), else
// ordinary memory
void *mallocIram(size_t n) {
  void *p = heap_caps_malloc(n, MALLOC_CAP_EXEC | MALLOC_CAP_32BIT);
  if (p && !((uint32_t)p >= 0x40070000 && (uint32_t)p < 0x400A0000)) { free(p); p = nullptr; }
  return p;
}
void trailAlloc() {
  trailX = (int32_t *)mallocIram(TRAIL_N * sizeof(int32_t));
  trailY = (int32_t *)mallocIram(TRAIL_N * sizeof(int32_t));
  if (!trailX || !trailY) {                         // no IRAM: ordinary memory
    free(trailX); free(trailY);
    trailX = (int32_t *)malloc(TRAIL_N * sizeof(int32_t)); trailY = (int32_t *)malloc(TRAIL_N * sizeof(int32_t));
    if (!trailX || !trailY) { free(trailX); free(trailY); trailX = trailY = nullptr; }
  }
  Serial.printf("trail at %p %p\n", trailX, trailY);
}
int trailHead = 0, trailCount = 0;
char trkPath[40] = "";
bool recOn = false;                             // REC switch (tap the chip)
bool trkErr = false;
uint32_t trkPoints = 0, trkFlushAt = 0;
float trkKm = 0;
double trkLat = 0, trkLon = 0;
String trkPend;
static const char GPX_TAIL[] = "</trkseg></trk></gpx>\n";
// ECU log next to the GPX file (/track/<name>.ecu): one 20-byte record a second while REC is on, for the replay
struct __attribute__((packed)) EcuRec {
  uint32_t t;                                    // UTC seconds since 1970
  uint16_t rpm, inj;                             // inj in 0.01 ms
  int16_t igt;                                   // 0.1 deg
  uint8_t ect, tps, batt, o2, kmh, sats, flags;  // ect + 40 C, tps %, batt 0.1 V, o2 0.01 V, GPS km/h
  int8_t trim;                                   // %, -128 = none
  uint8_t spare[2];
};
enum { EF_ECU = 1, EF_OPEN = 2, EF_CUT = 4, EF_O2 = 8, EF_FIX = 16, EF_NEUTRAL = 32, EF_PUMP = 64, EF_GPS = 128 };
EcuRec ecuBuf[40];
int ecuN = 0;
uint32_t ecuT0 = 0, ecuM0 = 0, ecuAt = 0;      // UTC seconds and millis() when the file was started
static void ecuPathOf(const char *gpx, char *out, size_t cap) {
  snprintf(out, cap, "%s", gpx);
  char *d = strrchr(out, '.');
  if (d) strcpy(d, ".ecu");
}
void ecuFlush() {
  if (ecuN && trkPath[0] && !trkErr) {
    char p[40]; ecuPathOf(trkPath, p, sizeof p);
    File f = SD.open(p, FILE_APPEND);
    if (f) { f.write((const uint8_t *)ecuBuf, ecuN * sizeof(EcuRec)); f.close(); }
  }
  ecuN = 0;
}
void ecuLog(uint32_t now) {
  if (!recOn || demo || !trkPath[0] || trkErr || now - ecuAt < 1000) return;
  ecuAt = now;
  EcuRec r = {};
  r.t = ecuT0 + (now - ecuM0) / 1000;
  bool on = val.ecu;
  if (on) {
    r.rpm = (uint16_t)constrain(lroundf(val.rpm), 0L, 65535L);
    r.inj = (uint16_t)constrain(lroundf(val.inj * 100), 0L, 65535L);
    r.igt = (int16_t)constrain(lroundf(val.igt * 10), -32768L, 32767L);
    r.ect = (uint8_t)constrain(lroundf(val.eot + 40), 0L, 255L);
    r.tps = (uint8_t)constrain(lroundf(val.tps), 0L, 255L);
    r.batt = (uint8_t)constrain(lroundf(val.batt * 10), 0L, 255L);
    r.o2 = (uint8_t)constrain(lroundf(val.o2 * 100), 0L, 255L);
  }
  r.kmh = val.fix && !isnan(val.speed) ? (uint8_t)constrain(lroundf(val.speed), 0L, 255L) : 0;
  r.sats = (uint8_t)constrain(val.sats, 0, 255);
  r.trim = isnan(val.trim) ? -128 : (int8_t)constrain(lroundf(val.trim), -127L, 127L);
  r.flags = (on ? EF_ECU : 0) | (val.openLoop ? EF_OPEN : 0) | (val.cut ? EF_CUT : 0) | (val.o2ok ? EF_O2 : 0) |
            (val.fix ? EF_FIX : 0) | (val.neutral ? EF_NEUTRAL : 0) | (val.pump ? EF_PUMP : 0) | (val.gpsSeen ? EF_GPS : 0);
  ecuBuf[ecuN++] = r;
  if (ecuN == (int)(sizeof ecuBuf / sizeof ecuBuf[0])) ecuFlush();
}

static void civilFromDays(long z, int &y, int &m, int &d) {   // days since 1970-01-01 -> date
  z += 719468;
  long era = (z >= 0 ? z : z - 146096) / 146097;
  long doe = z - era * 146097;
  long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = yoe + era * 400 + (m <= 2);
}
static long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
// GPS ddmmyy + hhmmss (UTC) shifted by `hours`
static void gpsStamp(uint32_t date, uint32_t utc, int hours, int &Y, int &M, int &D, int &h, int &mi, int &s) {
  long days = daysFromCivil(2000 + date % 100, (date / 100) % 100, date / 10000);
  long sec = (long)(utc / 10000) * 3600 + ((utc / 100) % 100) * 60 + utc % 100 + hours * 3600L;
  days += sec / 86400; sec %= 86400;
  civilFromDays(days, Y, M, D);
  h = sec / 3600; mi = (sec / 60) % 60; s = sec % 60;
}

void trackFlush() {
  ecuFlush();
  if (!trkPend.length() || !trkPath[0] || trkErr) return;
  File f = SD.open(trkPath, "r+");
  if (!f) { trkErr = true; Serial.println("track: cannot write the SD card"); return; }
  f.seek(f.size() - strlen(GPX_TAIL));           // write the new points over the closing tags, then close again
  f.print(trkPend);
  f.print(GPX_TAIL);
  f.close();
  trkPend = "";
}

void trackPoint(double lat, double lon, uint32_t utc, uint32_t date) {
  double px, py;
  latLonToPxZ(lat, lon, TRAIL_Z, px, py);
  if (trkPoints) {
    double dx = (lon - trkLon) * cos(lat * DEG_TO_RAD) * 111320, dy = (lat - trkLat) * 110540;
    float m = sqrt(dx * dx + dy * dy);
    if (m < 10) return;                          // standing still: GPS wander is not a ride
    if (m > 2000) { trkLat = lat; trkLon = lon; return; }   // a jump from a bad fix
    if (recOn && !demo) trkKm += m / 1000;
  }
  trkLat = lat; trkLon = lon;
  if (trailX) {
    trailX[trailHead] = (int32_t)px; trailY[trailHead] = (int32_t)py;
    trailHead = (trailHead + 1) % TRAIL_N;
    if (trailCount < TRAIL_N) trailCount++;
  }
  trkPoints++;
  if (!recOn || !sdOk || trkErr || !date) return;   // the trail on the map runs anyway, the file only with REC on
  int Y, M, D, h, mi, s;
  if (!trkPath[0]) {                             // first point: new file named by Thai time
    gpsStamp(date, utc, 7, Y, M, D, h, mi, s);
    SD.mkdir("/track");
    snprintf(trkPath, sizeof trkPath, "/track/%04d-%02d-%02d_%02d%02d.gpx", Y, M, D, h, mi);
    File f = SD.open(trkPath, FILE_WRITE);
    if (!f) { trkErr = true; return; }
    f.print("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<gpx version=\"1.1\" creator=\"Thunder Gauge CYD\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
            "<trk><name>Thunder Gauge</name><trkseg>\n");
    f.print(GPX_TAIL);
    f.close();
    trkFlushAt = millis();
    { int y2, m2, d2, h2, mi2, s2;                     // the ECU log's clock starts with the GPX file
      gpsStamp(date, utc, 0, y2, m2, d2, h2, mi2, s2);
      ecuT0 = (uint32_t)daysFromCivil(y2, m2, d2) * 86400UL + h2 * 3600UL + mi2 * 60UL + s2;
      ecuM0 = millis(); ecuN = 0; ecuAt = 0; }
    Serial.printf("track: %s\n", trkPath);
  }
  gpsStamp(date, utc, 0, Y, M, D, h, mi, s);
  char b[120];
  snprintf(b, sizeof b, "<trkpt lat=\"%.7f\" lon=\"%.7f\"><time>%04d-%02d-%02dT%02d:%02d:%02dZ</time></trkpt>\n", lat, lon, Y, M, D, h, mi, s);
  trkPend += b;
}

// REC chip tapped: stop = save and close the file; start = new file, distance and trail from zero
void recToggle() {
  if (recOn) { trackFlush(); trkPath[0] = 0; recOn = false; }
  else { recOn = true; trkErr = false; trkKm = 0; trailCount = 0; trkPath[0] = 0; trkPend = ""; }
  prefs.putBool("rec", recOn);
  Serial.printf("REC %s\n", recOn ? "on" : "off");
}
// generous zone: on this panel touches read ~5-10 px higher than the drawn chip (log: chip taps came in at y 29-36)
const int REC_Y = MAP_Y0 + 4 + 4 * 18;            // REC chip: left column, under ECT
bool mapRecHit(int x, int y);
bool recChipHit(int x, int y) { return mapRecHit(x, y); }   // where the REC button is depends on the MAP layout

// zoom: 13 -> 14 -> 15 -> 13, skipping zooms the card does not have; the map is re-read at the new zoom
void mapSetZoom(int z) {
  for (int i = 0; i < 3; i++, z = z >= Z_MAX ? Z_MIN : z + 1)
    if (zoomUsable(z)) break;
  if (!zoomUsable(z)) return;
  mapBgWait();
  mapZ = z; mapLoaded = false;
}
void mapZoomNext() {
  mapSetZoom(mapZ >= Z_MAX ? Z_MIN : mapZ + 1);
  prefs.putUChar("mapz", mapZ);
  Serial.printf("map zoom %d\n", mapZ);
}
// scale bar, bottom left (above the tab bar, which starts at TAB_Y - 6 for taps)
int zoomX0 = 0, zoomY0 = TAB_Y - 48, zoomX1 = 120, zoomY1 = TAB_Y - 6;   // the scale bar = zoom button (SPLIT / PANEL)
bool zoomHit(int x, int y) {
  if (page != 3 || !mapOk) return false;
  if (mapLayout == 0) { int up = replayOn ? 28 : 0; return x < 120 && y >= TAB_Y - 48 - up && y < TAB_Y - 6 - up; }
  return x >= zoomX0 && x < zoomX1 && y >= zoomY0 && y < zoomY1;
}

// from loop(): new fix -> trail + log; save every 30 s; re-read the map when the marker nears the edge
void mapTrackLoop(uint32_t now) {
  static uint32_t lastFixAt = 0;
  static bool demoPrev = false;
  if (demoPrev && !demo) { trailCount = 0; trkPoints = 0; havePos = false; }   // simulation off: drop its trail
  demoPrev = demo;
  if (val.fix && now - lastFixAt >= (demo ? 250u : 1000u)) {
    lastFixAt = now;
    havePos = true; posLat = val.lat; posLon = val.lon;
    trackPoint(val.lat, val.lon, val.utc, demo ? 0 : val.date);   // simulation: trail on the map, never the GPX file
  }
  ecuLog(now);
  if ((trkPend.length() || ecuN) && (now - trkFlushAt >= 30000 || trkPend.length() > 3000)) { trackFlush(); trkFlushAt = now; }
  if (replayOn) replayLoop(now);
  {                                              // heading up: ease the map's angle toward the course while moving
    static uint32_t rotAt = 0;
    float dt = min(1.0f, (now - rotAt) / 1000.0f); rotAt = now;
    const Values &vv = replayOn ? rpVal : val;
    if (vv.fix && !isnan(vv.speed) && vv.speed > 3) {
      float d = fmodf(vv.course - mapRot + 540, 360) - 180;
      mapRot = fmodf(mapRot + d * min(1.0f, dt * 3) + 360, 360);
    }
  }
  if (page == 3 && mapOk && mapBuf && (havePos || replayOn)) {
    double px, py;
    if (replayOn) latLonToPx(rpVal.lat, rpVal.lon, px, py); else latLonToPx(posLat, posLon, px, py);
    // the bike stays in the middle of every view: re-read (only the strips that came in) once it is a few px off
    int W, H; mapWant(W, H);
    double lim = mapTurns() ? (mapLayout ? 8 : 14) : mapBig ? 4 : mapLayout ? 26 : 12;   // heading up in SPLIT / PANEL: sooner, so the corners stay filled
    if (!mapLoaded || mapBW != W || mapBH != H) mapLoad(px, py);
    else if (!mapBgBusy && (fabs(px - (mapOX + W / 2)) > lim || fabs(py - (mapOY + H / 2)) > lim)) mapLoad(px, py);   // not while the last strips are read
  }
}

// ---------------------------------------------------------------- MAP tab
void chip(int x, int y, int w, const char *t, uint16_t fg, int align);
// REC button: red with the distance while recording, framed "REC OFF" when not (tap to switch)
void recChip() {
  char b[24];
  const int x = 4, y = REC_Y;
  if (replayOn) { replayLabel(b, sizeof b); chip(x, y, 0, b, C_SEG_HI, -1); chip(x, y + 28, 0, "   EXIT   ", C_SEG_HI, -1); return; }
  if (!recOn) { chip(x, y, 0, "REC OFF", C_TITLE, -1); chip(x, y + 28, 0, "  TRIPS  ", C_SEG_HI, -1); return; }
  chip(x, y + 28, 0, "  TRIPS  ", C_SEG_HI, -1);       // under REC: the list of saved rides
  if (!sdOk) { chip(x, y, 0, "REC: NO SD CARD", C_RED, -1); return; }
  if (trkErr) { chip(x, y, 0, "REC: SD ERROR", C_RED, -1); return; }
  snprintf(b, sizeof b, "REC %.1f km", trkKm);
  int w = txtW(u8g2_font_helvB08_tr, b) + 20;
  FRR(x, y, w, 15, 4, val.fix ? C_RED : C_RED_OFF);
  FC(x + 7, y + 7, 3, C_WHITE);
  txt(u8g2_font_helvB08_tr, C_WHITE, b, x + 13, y + 11, -1);
}
// ECU readings as small chips over the map, like the REC and speed chips: label in light amber, value coloured.
// Left column: RPM, GPS speed, TPS, ECT, REC; right column: injection mode, BATT, INJ, IGT, O2; clock bottom right.
void chip2(int x, int y, const char *label, const char *v, uint16_t vc, int align) {
  int lw = txtW(u8g2_font_helvB08_tr, label), vw = txtW(u8g2_font_helvB08_tr, v), w = lw + vw + 14;
  int lx = align < 0 ? x : x - w;
  FRR(lx, y, w, 15, 4, C_BG);
  DRR(lx, y, w, 15, 4, C_BORD);
  txt(u8g2_font_helvB08_tr, C_TITLE, label, lx + 5, y + 11, -1);
  txt(u8g2_font_helvB08_tr, vc, v, lx + w - 5, y + 11, 1);
}
void ecuChips() {
  bool on = val.ecu;
  char b[16];
  // left: RPM, speed, TPS, ECT, REC from the top; right: injection mode, then BATT, INJ, IGT, O2
  const int L = 4, R = SW - 4, yl = MAP_Y0 + 4, y0 = MAP_Y0 + 22, dy = 18;
  int r = on ? (int)lroundf(val.rpm) : -1;
  if (r >= 1000) snprintf(b, sizeof b, "%d,%03d", r / 1000, r % 1000); else if (r >= 0) snprintf(b, sizeof b, "%d", r); else strcpy(b, "-");
  chip2(L, yl, "RPM", b, !on ? C_DIM : r >= RPM_RED ? C_RED : C_AMBER, -1);
  if (val.fix && !isnan(val.speed)) snprintf(b, sizeof b, "%d km/h", (int)lroundf(val.speed)); else strcpy(b, "NO FIX");
  chip(L, yl + dy, 0, b, val.fix ? C_AMBER : C_DIM, -1);                 // GPS speed
  if (on) snprintf(b, sizeof b, "%d%%", (int)lroundf(val.tps)); else strcpy(b, "-");
  chip2(L, yl + 2 * dy, "TPS", b, on ? C_AMBER : C_DIM, -1);
  if (on) snprintf(b, sizeof b, "%d C", (int)lroundf(val.eot)); else strcpy(b, "-");
  chip2(L, yl + 3 * dy, "ECT", b, !on ? C_DIM : val.eot >= EOT_CRIT ? C_RED : C_AMBER, -1);
  recChip();                                     // REC button under ECT
  // injection mode, top right: coloured pill, framed "INJ -" while the ECU is silent
  int mode = !on ? -1 : val.cut ? 2 : val.openLoop ? 1 : 0;
  if (mode >= 0) {
    const char *mt = mode == 0 ? "CLOSED LOOP" : mode == 1 ? "OPEN LOOP" : "FUEL CUT";
    uint16_t mc = mode == 0 ? C_GREEN : mode == 1 ? C_SEG_HI : C_RED;
    int w = txtW(u8g2_font_helvB08_tr, mt) + 14;
    FRR(R - w, MAP_Y0 + 4, w, 15, 4, mc);
    txt(u8g2_font_helvB08_tr, mode == 2 ? C_WHITE : C_BG, mt, R - w / 2, MAP_Y0 + 15, 0);
  } else chip(R, MAP_Y0 + 4, 0, "INJ -", C_DIM, 1);
  if (on && val.batt > 0) snprintf(b, sizeof b, "%.1f V", val.batt); else strcpy(b, "-");
  chip2(R, y0, "BATT", b, !on ? C_DIM : (val.batt < BATT_LOW || val.batt > BATT_HIGH) ? C_RED : C_AMBER, 1);
  if (on) snprintf(b, sizeof b, "%.2f ms", val.inj); else strcpy(b, "-");
  chip2(R, y0 + dy, "INJ", b, on ? C_AMBER : C_DIM, 1);
  if (on) snprintf(b, sizeof b, "%.1f deg", val.igt); else strcpy(b, "-");
  chip2(R, y0 + 2 * dy, "IGT", b, on ? C_AMBER : C_DIM, 1);
  bool o2 = on && val.o2ok;
  if (o2) snprintf(b, sizeof b, "%.2f V", val.o2); else strcpy(b, "-");
  chip2(R, y0 + 3 * dy, "O2", b, !o2 ? C_DIM : val.o2 < .35f ? C_RED : val.o2 > .6f ? C_SEG_HI : C_GREEN, 1);
  // clock, bottom right (Thai time from the GPS; the scale bar is bottom left)
  if (val.date) {
    int Y, M, D, h, mi, sc;
    gpsStamp(val.date, val.utc, 7, Y, M, D, h, mi, sc);
    snprintf(b, sizeof b, "%02d:%02d:%02d", h, mi, sc);
    chip(R, TAB_Y - 20 - (replayOn ? 28 : 0), 0, b, C_AMBER, 1);
  } else chip(R, TAB_Y - 20 - (replayOn ? 28 : 0), 0, "--:--:--", C_DIM, 1);
}
// "(c) OpenStreetMap" on a dark patch, right end at xr, baseline yb (the map's road data is OSM, ODbL)
void osmCredit(int xr, int yb) {
  const char *t = "(c) OpenStreetMap";
  int w = txtW(u8g2_font_5x7_tr, t);
  FR(xr - w - 3, yb - 8, w + 5, 10, C_BG);
  txt(u8g2_font_5x7_tr, C_DIM, t, xr, yb, 1);
}
void chip(int x, int y, int w, const char *t, uint16_t fg, int align) {
  int tw = txtW(u8g2_font_helvB08_tr, t) + 10;
  w = max(w, tw);
  int lx = align < 0 ? x : x - w;
  FRR(lx, y, w, 15, 4, C_BG);
  DRR(lx, y, w, 15, 4, C_BORD);
  txt(u8g2_font_helvB08_tr, fg, t, lx + w / 2, y + 11, 0);
}
static bool clipLine(float &x0, float &y0, float &x1, float &y1, const MapView &v);
// the buffer drawn turned by mapRot (heading up) or straight (north up), map point (px, py) at screen (cx, cy); outside the square = background
static void blitRot(const MapView &v, double px, double py, int cx, int cy) {
  if (!mapLoaded) return;
  float a = mapTurns() ? mapRot * DEG_TO_RAD : 0;
  int32_t C = lroundf(cosf(a) * 65536), S = lroundf(sinf(a) * 65536);
  int32_t bx = (int32_t)lround((px - mapOX) * 65536), by = (int32_t)lround((py - mapOY) * 65536);
  uint16_t *fb = cv->getFramebuffer();
  int y0 = max(v.y, OY), y1 = min(v.y + v.h, OY + BAND);
  // the round cut is only for views whose corners the turning square cannot reach (FULL, full screen); SPLIT /
  // PANEL fit inside it, so they are filled to the corners (a sliver past the square's edge stays background)
  int fx = max(cx - v.x, v.x + v.w - cx), fy = max(cy - v.y, v.y + v.h - cy);
  bool round = mapTurns() && fx * fx + fy * fy > (ROT_B / 2) * (ROT_B / 2);
  for (int y = y0; y < y1; y++) {
    int u = v.x - cx, w = y - cy;
    int32_t col = bx + u * C - w * S + 32768, row = by + u * S + w * C + 32768;
    uint16_t *dst = fb + (size_t)(y - OY) * SW + v.x;
    // heading up: a round map (radius 120, inside the square however it is turned and with the bike up to 14 px
    // off its middle), so the turning square's corners never show
    int xa = 0, xb = v.w;
    if (round) {
      const int R = ROT_B / 2 - 18;           // re-read only every 14 px: fewer pauses for the card
      if (w * w >= R * R) { xb = 0; } else { int hw = (int)sqrtf((float)(R * R - w * w)); xa = max(0, cx - hw - v.x); xb = min(v.w, cx + hw + 1 - v.x); }
      for (int x = 0; x < xa; x++) dst[x] = C_BG;
      for (int x = max(xa, xb); x < v.w; x++) dst[x] = C_BG;
      col += xa * C; row += xa * S;
    }
    for (int x = xa; x < xb; x++, col += C, row += S) {
      int c = col >> 16, r = row >> 16;
      dst[x] = (unsigned)c < (unsigned)mapBW && (unsigned)r < (unsigned)mapBH ? mapLut[mapBuf[r * mapBW + c]] : C_BG;
    }
  }
}
// the time on the GPS clock (Thai time): now, or while replaying the time it was on that ride at that point
static void mapClock(int x, int y) {
  char b[12];
  if (val.date) {
    int Y, M, D, h, mi, sc;
    gpsStamp(val.date, val.utc, 7, Y, M, D, h, mi, sc);
    snprintf(b, sizeof b, "%02d:%02d:%02d", h, mi, sc);
    chip(x, y, 0, b, C_AMBER, -1);
  } else chip(x, y, 0, "--:--:--", C_DIM, -1);
}
// you are here, after the Dragon Radar's marker (smaller): a grey ring, a white dot with a black middle (blinking
// grey without a fix) and a red arrow outside the ring along the course while moving
static void posMarker(int cx, int cy) {
  const uint16_t GREY = 0x8410;
  bool fix = val.fix;
  G->drawCircle(cx, cy - OY, 10, GREY);
  G->drawCircle(cx, cy - OY, 9, GREY);               // 2 px: a 1 px ring is lost on the dark map
  if (fix || (millis() / 500) % 2) {
    FC(cx, cy, 5, C_WHITE);
    FC(cx, cy, 3, fix ? 0x0000 : GREY);              // black (not C_BG: that follows the theme)
  }
  if (fix && !isnan(val.speed) && val.speed > 3) {
    float a = (val.course - (rotOn ? mapRot : 0)) * DEG_TO_RAD, sx = sinf(a), sy = -cosf(a);
    float wx = -sy * 4.5f, wy = sx * 4.5f;
    tri(cx + sx * 18, cy + sy * 18, cx + sx * 11 + wx, cy + sy * 11 + wy, cx + sx * 11 - wx, cy + sy * 11 - wy, C_RED);
  }
}
// heading up: a small compass, red needle = north
static void northMark(int x, int y) {
  if (!rotOn) return;
  float nx = -rotS, ny = -rotC, qx = -ny * 4, qy = nx * 4;
  FC(x, y, 12, C_BORD); FC(x, y, 11, C_BG);
  tri(x + nx * 9, y + ny * 9, x + qx, y + qy, x - qx, y - qy, C_RED);
  tri(x - nx * 9, y - ny * 9, x + qx, y + qy, x - qx, y - qy, C_DIM);
}
void mapFull() {
  const bool big = mapBig;                         // full screen (also while replaying)
  const int Y0 = big ? 0 : MAP_Y0, MH = big ? SH : MAP_H, YB = big ? SH : TAB_Y;   // big: the whole screen
  const int cx = MAP_W / 2, cy = Y0 + MH / 2;
  if (!mapOk || !mapBuf) {
    txt(u8g2_font_helvB12_tr, C_TITLE, !sdOk ? "NO SD CARD" : "NO MAP ON SD", cx, cy - 4, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, "needs /map/13-15 (Dragon Radar tiles)", cx, cy + 14, 0);
  } else if (havePos) {
    double px, py; latLonToPx(posLat, posLon, px, py);
    blitRot({0, Y0, MAP_W, MH}, px, py, cx, cy);
  }
  if (!havePos) {
    if (!big) ecuChips();
    if (mapOk) {
      txt(u8g2_font_helvB12_tr, C_TITLE, "WAITING FOR GPS", cx, cy - 4, 0);
      char b[24]; snprintf(b, sizeof b, val.gpsSeen ? "SAT %d" : "NO GPS", val.sats);
      txt(u8g2_font_helvB08_tr, C_DIM, b, cx, cy + 14, 0);
    }
    return;
  }
  // map pixel -> screen: the bike is at (cx, cy)
  double px, py;
  latLonToPx(posLat, posLon, px, py);
  double ox = px - cx, oy = py - cy;
  rotBegin(cx, cy);
  // trail ridden since power-on (the ride's route while replaying)
  if (replayOn) replayRoute({0, Y0, SW, MH}, ox, oy);
  else for (int i = 1; i < trailCount; i++) {
    int a = (trailHead - trailCount + i - 1 + TRAIL_N) % TRAIL_N, b = (a + 1) % TRAIL_N;
    const int sh = TRAIL_Z - mapZ;
    float fx0 = (trailX[a] >> sh) - ox, fy0 = (trailY[a] >> sh) - oy, fx1 = (trailX[b] >> sh) - ox, fy1 = (trailY[b] >> sh) - oy;
    rotPt(fx0, fy0); rotPt(fx1, fy1);
    if (!clipLine(fx0, fy0, fx1, fy1, {0, Y0, SW, MH})) continue;   // lines must not reach the header   // turned lines must not reach the header
    int x0 = lroundf(fx0), y0 = lroundf(fy0), x1 = lroundf(fx1), y1 = lroundf(fy1);
    if ((x0 < -50 && x1 < -50) || (x0 > SW + 50 && x1 > SW + 50) || (y0 < -50 && y1 < -50) || (y0 > SH + 50 && y1 > SH + 50)) continue;
    G->drawLine(x0, y0 - OY, x1, y1 - OY, C_RED);
    G->drawLine(x0 + 1, y0 - OY, x1 + 1, y1 - OY, C_RED);
    G->drawLine(x0, y0 + 1 - OY, x1, y1 + 1 - OY, C_RED);
  }
  // you are here: white dot, arrow along the course while moving, grey once the fix is lost
  int mx = (int)(px - ox), my = (int)(py - oy);
  posMarker(mx, my);
  // chips: log state (left), speed (right), scale bar (bottom left)
  char b[24];
  // scale bar = zoom button: 1 km at zoom 13, 500 m at 14, 200 m at 15 (all ~45-55 px in Thailand)
  int meters = mapZ == 13 ? 1000 : mapZ == 14 ? 500 : 200;
  int bar = lroundf(meters / metersPerPx(posLat));
  int bx = 8, by = YB - 10 - (replayOn ? 28 : 0);
  strcpy(b, mapZ == 13 ? "1 km" : mapZ == 14 ? "500 m" : "200 m");
  int bw = max(bar, txtW(u8g2_font_helvB08_tr, b));
  FRR(bx - 4, by - 16, bw + 8, 22, 4, C_BG);
  DRR(bx - 4, by - 16, bw + 8, 22, 4, C_BORD);
  FR(bx, by, bar, 3, C_TITLE); FR(bx, by - 4, 2, 7, C_TITLE); FR(bx + bar - 2, by - 4, 2, 7, C_TITLE);
  txt(u8g2_font_helvB08_tr, C_TITLE, b, bx + bw / 2, by - 5, 0);
  osmCredit(SW / 2 + 44, YB - 4 - (replayOn ? 28 : 0));   // bottom middle, between the scale bar and the clock
  northMark(SW - 16, big ? 16 : MAP_Y0 + 22 + 4 * 18 + 14);   // top right (FULL: under the right column of chips)
  if (big) mapClock(4, 4);                                       // FULL has its clock bottom right
  rotOn = false;
  if (!big) ecuChips();
}

// ---- MAP tab layouts (SETTINGS > LOOK > MAP LAYOUT): FULL = the map over the whole tab with chips (above),
// SPLIT = map on top, speed / rpm and six cards under it, PANEL = speed / rpm box, mode and REC on top, the map
// in a frame in the middle, six cards at the bottom. SPLIT and PANEL keep the bike in the middle of their map.
static MapView mapView() {
  if (mapLayout == 1) return {0, HEAD_H, SW, 134};
  return {4, 102, SW - 8, 116};
}
// clip a line to the view (Liang-Barsky); false = nothing left
static bool clipLine(float &x0, float &y0, float &x1, float &y1, const MapView &v) {
  float t0 = 0, t1 = 1, dx = x1 - x0, dy = y1 - y0;
  float p[4] = {-dx, dx, -dy, dy}, q[4] = {x0 - v.x, v.x + v.w - 1 - x0, y0 - v.y, v.y + v.h - 1 - y0};
  for (int i = 0; i < 4; i++) {
    if (p[i] == 0) { if (q[i] < 0) return false; continue; }
    float r = q[i] / p[i];
    if (p[i] < 0) { if (r > t1) return false; if (r > t0) t0 = r; }
    else { if (r < t0) return false; if (r < t1) t1 = r; }
  }
  float ax = x0 + t0 * dx, ay = y0 + t0 * dy, bx = x0 + t1 * dx, by = y0 + t1 * dy;
  x0 = ax; y0 = ay; x1 = bx; y1 = by;
  return true;
}
static void drawMapView(const MapView &v) {
  const int cx = v.x + v.w / 2, cy = v.y + v.h / 2;
  if (!mapOk || !mapBuf) {
    txt(u8g2_font_helvB10_tr, C_TITLE, !sdOk ? "NO SD CARD" : "NO MAP ON SD", cx, cy + 4, 0);
    return;
  }
  double px = mapOX + mapBW / 2, py = mapOY + mapBH / 2;
  if (havePos) latLonToPx(posLat, posLon, px, py);
  blitRot(v, px, py, cx, cy);
  if (!havePos) {
    txt(u8g2_font_helvB10_tr, C_TITLE, "WAITING FOR GPS", cx, cy + 4, 0);
    return;
  }
  // trail, clipped to the view (the ride's route while replaying)
  const int sh = TRAIL_Z - mapZ;
  rotBegin(cx, cy);
  if (replayOn) replayRoute(v, px - cx, py - cy);
  else for (int i = 1; i < trailCount; i++) {
    int a = (trailHead - trailCount + i - 1 + TRAIL_N) % TRAIL_N, b = (a + 1) % TRAIL_N;
    float x0 = (trailX[a] >> sh) - (float)px + cx, y0 = (trailY[a] >> sh) - (float)py + cy;
    float x1 = (trailX[b] >> sh) - (float)px + cx, y1 = (trailY[b] >> sh) - (float)py + cy;
    rotPt(x0, y0); rotPt(x1, y1);
    for (int k = 0; k < 3; k++) {
      float ax = x0 + (k == 1), ay = y0 + (k == 2), bx = x1 + (k == 1), by = y1 + (k == 2);
      if (clipLine(ax, ay, bx, by, v)) G->drawLine(lroundf(ax), lroundf(ay) - OY, lroundf(bx), lroundf(by) - OY, C_RED);
    }
  }
  // you are here, in the middle
  posMarker(cx, cy);
  // scale bar = zoom button, bottom left of the view
  char b[12];
  int meters = mapZ == 13 ? 1000 : mapZ == 14 ? 500 : 200;
  int bar = lroundf(meters / metersPerPx(posLat));
  int bx = v.x + 8, by = v.y + v.h - 8 - (replayOn ? 26 : 0);
  strcpy(b, mapZ == 13 ? "1 km" : mapZ == 14 ? "500 m" : "200 m");
  int bw = max(bar, txtW(u8g2_font_helvB08_tr, b));
  FRR(bx - 4, by - 16, bw + 8, 21, RADI(4), C_BG);
  FR(bx, by, bar, 3, C_SEG_HI); FR(bx, by - 4, 2, 7, C_SEG_HI); FR(bx + bar - 2, by - 4, 2, 7, C_SEG_HI);
  txt(u8g2_font_helvB08_tr, C_SEG_HI, b, bx + bw / 2, by - 5, 0);
  zoomX0 = bx - 8; zoomY0 = by - 22; zoomX1 = bx + bw + 12; zoomY1 = by + 8;
  osmCredit(v.x + v.w - 3, v.y + v.h - 3 - (replayOn ? 26 : 0));   // bottom right of the view
  // top corners of the map: clock left, compass right (SPLIT: under REC and the mode pill)
  int top = v.y + 4 + (mapLayout == 1 ? 22 : 0);
  mapClock(v.x + 4, top);
  northMark(v.x + v.w - 16, top + 12);
  rotOn = false;
}
static void modePill(int x, int y, int w) {     // injection mode: coloured pill, framed "INJ -" while the ECU is silent
  bool on = val.ecu;
  int mode = !on ? -1 : val.cut ? 2 : val.openLoop ? 1 : 0;
  if (mode < 0) { DRR(x, y, w, 16, RADI(5), C_BORD); txt(u8g2_font_helvB08_tr, C_DIM, "INJ -", x + w / 2, y + 12, 0); return; }
  const char *mt = mode == 0 ? "CLOSED LOOP" : mode == 1 ? "OPEN LOOP" : "FUEL CUT";
  uint16_t mc = mode == 0 ? C_GREEN : mode == 1 ? C_SEG_HI : C_RED;
  FRR(x, y, w, 16, RADI(5), mc);
  txt(u8g2_font_helvB08_tr, mode == 2 ? C_WHITE : C_BG, mt, x + w / 2, y + 12, 0);
}
// a value card for the map layouts: label (and unit under it) on the left, number on the right
static void mapCard(int x, int y, int w, int h, const char *label, const char *v, uint16_t c, const char *unit, bool deg = false) {
  card(x, y, w, h, nullptr);
  uint16_t uc = c == C_OFF ? C_DIM : c;
  txt(u8g2_font_helvB08_tr, C_TITLE, label, x + 6, y + 13, -1);
  int ux = x + 6;
  if (deg) { degreeMark(ux + 3, y + h - 12, 2, uc); ux += 8; }
  txt(u8g2_font_5x7_tr, uc, unit, ux, y + h - 6, -1);
  int dh = h - 14;
  seg7(v, x + w - 6, y + (h - dh) / 2, dh, c, C_GHOST, 1);
}
static void sixCards(const int Y[2], int h) {
  bool on = val.ecu;
  char b[12];
  const int X[3] = {4, 82, 160}, W = 76;
  if (on) snprintf(b, sizeof b, "%d", (int)lroundf(val.tps)); else strcpy(b, "-");
  mapCard(X[0], Y[0], W, h, "TPS", b, on ? C_AMBER : C_OFF, "%");
  if (on) snprintf(b, sizeof b, "%d", (int)lroundf(val.eot)); else strcpy(b, "-");
  mapCard(X[1], Y[0], W, h, "ECT", b, !on ? C_OFF : val.eot >= EOT_CRIT ? C_RED : C_AMBER, "C", true);
  if (on && val.batt > 0) snprintf(b, sizeof b, "%.1f", val.batt); else strcpy(b, "-");
  mapCard(X[2], Y[0], W, h, "BATT", b, !on ? C_OFF : (val.batt < BATT_LOW || val.batt > BATT_HIGH) ? C_RED : C_AMBER, "V");
  if (on) snprintf(b, sizeof b, "%.2f", val.inj); else strcpy(b, "-");
  mapCard(X[0], Y[1], W, h, "INJ", b, on ? C_AMBER : C_OFF, "ms");
  if (on) snprintf(b, sizeof b, "%.1f", val.igt); else strcpy(b, "-");
  mapCard(X[1], Y[1], W, h, "IGT", b, on ? C_AMBER : C_OFF, "", true);
  bool o2 = on && val.o2ok;
  if (o2) snprintf(b, sizeof b, "%.2f", val.o2); else strcpy(b, "-");
  mapCard(X[2], Y[1], W, h, "O2", b, o2 ? C_AMBER : C_OFF, "V");
}
static void speedText(char *b, size_t n) {
  if (val.fix && !isnan(val.speed)) snprintf(b, n, "%d", (int)lroundf(val.speed)); else strcpy(b, "--");
}
static void rpmComma(char *b, size_t n) {
  int r = val.ecu ? (int)lroundf(val.rpm) : -1;
  if (r >= 1000) snprintf(b, n, "%d,%03d", r / 1000, r % 1000); else if (r >= 0) snprintf(b, n, "%d", r); else strcpy(b, "-");
}
// REC: framed "REC OFF", red with the distance while recording (tap to switch)
static void recBox(int x, int y, int w, int h, const uint8_t *font) {
  char b[24];
  if (replayOn) {                                // the ride's date and time instead
    replayLabel(b, sizeof b);
    char *sp = strchr(b, ' ');
    FRR(x, y, w, h, RADI(6), C_BG); DRR(x, y, w, h, RADI(6), C_SEG_HI);
    if (h >= 30 && sp) { *sp = 0; txt(font, C_SEG_HI, b, x + w / 2, y + h / 2 - 2, 0); txt(font, C_SEG_HI, sp + 1, x + w / 2, y + h / 2 + 11, 0); }
    else txt(font, C_SEG_HI, sp ? sp + 1 : b, x + w / 2, y + h / 2 + 5, 0);
    return;
  }
  if (recOn && sdOk && !trkErr) {
    snprintf(b, sizeof b, "REC %.1f km", trkKm);
    FRR(x, y, w, h, RADI(6), val.fix ? C_RED : C_RED_OFF);
    txt(font, C_WHITE, b, x + w / 2, y + h / 2 + 5, 0);
  } else {
    FRR(x, y, w, h, RADI(6), C_BG);
    DRR(x, y, w, h, RADI(6), recOn ? C_RED : C_SEG_HI);
    txt(font, recOn ? C_RED : C_SEG_HI, !recOn ? "REC OFF" : !sdOk ? "NO SD CARD" : "SD ERROR", x + w / 2, y + h / 2 + 5, 0);
  }
}

static void tripsBox(int x, int y, int w, int h, const uint8_t *font) {   // TRIPS: the list of saved rides
  FRR(x, y, w, h, RADI(6), C_BG);
  DRR(x, y, w, h, RADI(6), C_SEG_HI);
  txt(font, C_SEG_HI, replayOn ? "EXIT" : "TRIPS", x + w / 2, y + h / 2 + 5, 0);
}
void mapSplit() {
  MapView v = mapView();
  drawMapView(v);
  recBox(4, v.y + 4, 66, 18, u8g2_font_helvB08_tr);
  tripsBox(74, v.y + 4, 56, 18, u8g2_font_helvB08_tr);
  modePill(SW - 84, v.y + 5, 80);
  // speed and rpm under the map
  char b[12];
  bool sp = val.fix && !isnan(val.speed);
  speedText(b, sizeof b);
  seg7(b, 70, 176, 24, sp ? C_AMBER : C_OFF, C_GHOST, 1);
  txt(u8g2_font_helvB08_tr, C_TITLE, "km/h", 74, 199, -1);
  rpmComma(b, sizeof b);
  seg7(b, 204, 176, 24, !val.ecu ? C_OFF : val.rpm >= RPM_RED ? C_RED : C_AMBER, C_GHOST, 1);
  txt(u8g2_font_helvB08_tr, C_TITLE, "RPM", 208, 199, -1);
  rpmStrip(120, 236, 203, 3, 29, val.ecu);
  const int Y[2] = {208, 250};
  sixCards(Y, 40);
}
void mapPanel() {
  char b[12];
  // speed / rpm box
  card(4, 40, 92, 58, nullptr);                  // narrower: 3 digits of speed need ~55 px
  bool sp = val.fix && !isnan(val.speed);
  speedText(b, sizeof b);
  seg7(b, 60, 45, 28, sp ? C_AMBER : C_OFF, C_GHOST, 1);
  txt(u8g2_font_helvB08_tr, C_TITLE, "km/h", 64, 72, -1);
  rpmComma(b, sizeof b);
  seg7(b, 60, 79, 14, !val.ecu ? C_OFF : val.rpm >= RPM_RED ? C_RED : C_AMBER, C_GHOST, 1);
  txt(u8g2_font_helvB08_tr, C_TITLE, "RPM", 64, 92, -1);
  // mode, then REC and TRIPS side by side
  modePill(100, 40, 136);
  recBox(100, 60, 66, 38, u8g2_font_helvB08_tr);
  tripsBox(170, 60, 66, 38, u8g2_font_helvB08_tr);
  // the map in a frame
  MapView v = mapView();
  drawMapView(v);
  DRR(v.x - 1, v.y - 1, v.w + 2, v.h + 2, RADI(6), C_BORD);
  const int Y[2] = {222, 258};
  sixCards(Y, 32);
}
bool mapRecHit(int x, int y) {
  if (page != 3 || replayOn) return false;
  if (mapLayout == 1) return x < 72 && y >= HEAD_H && y < HEAD_H + 28;
  if (mapLayout == 2) return x >= 100 && x < 168 && y >= 56 && y < 100;
  return x < 130 && y >= REC_Y - 16 && y < REC_Y + 16;
}

// a tap on the map itself (not a chip, the scale bar or REC / TRIPS, which are checked before): whole screen
bool mapAreaHit(int x, int y) {
  if (page != 3 || replayOn || !mapOk) return false;
  if (mapLayout == 0) return y >= MAP_Y0 && y < TAB_Y - 6;
  MapView v = mapView();
  return x >= v.x && x < v.x + v.w && y >= v.y && y < v.y + v.h;
}
void pageMap() {
  if (replayOn) replayDraw();
  else if (mapBig) mapFull();
  else if (mapLayout == 1) mapSplit();
  else if (mapLayout == 2) mapPanel();
  else mapFull();
}
