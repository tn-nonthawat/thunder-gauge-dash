// CYD dash screen for Thunder Gauge, amber LCD style with five tabs: Ride / Sensors / Analysis / Map (map_track.h) / GPS (gps_page.h).
// Data: ESP-NOW from the gauge board (LINK_ESPNOW 1 in config.h, needs the gauge firmware with espnow_link.h):
// the gauge broadcasts the raw ECU table bytes after every reading and sends fault codes when asked, no Wi-Fi login.
// LINK_ESPNOW 0 = the older way: join the gauge's Wi-Fi and poll /api/live and /api/dtc.
// Either way the tables are decoded as the gauge page does (Thunder Gauge source/ecu_board.py).
// Touch: tap a tab at the bottom to open it (taps elsewhere don't change the page), hold 0.8 s = simulation on/off,
// tap the logo = SETTINGS page (theme, brightness, night mode, contrast, dim / off when idle).
// BOOT button (panel tuning against the milky TN black): short press = next VCOM setting, hold 1 s = next
// backlight level. Both are saved and shown in the header for a few seconds.
#include <WiFi.h>
#include <HTTPClient.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "tg_link_packet.h"
#include <Arduino_GFX_Library.h>
#include <U8g2lib.h>
#include <Preferences.h>
#include "config.h"

// ------------------------------------------------------------------ display
Arduino_DataBus *bus = new Arduino_ESP32SPI(PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_SCK, PIN_TFT_MOSI, PIN_TFT_MISO, HSPI, false);
Arduino_GFX *panel = new Arduino_ILI9341(bus, -1, SCREEN_ROTATION, false);

// The whole screen is drawn into one 240 x 80 canvas, four bands top to bottom (no flicker, 38 KB of RAM).
// Every drawing call goes through the helpers below, which move it up by the band's top (OY).
class MovableCanvas : public Arduino_Canvas {
public:
  using Arduino_Canvas::Arduino_Canvas;
  void moveTo(int16_t x, int16_t y) { _output_x = x; _output_y = y; }
};
const int SW = 240, SH = 320, BAND = 80;
const int HEAD_H = 36, TAB_Y = 292;
const int N_TABS = 5, TAB_W = SW / N_TABS;   // RIDE / SENSORS / ANALYSIS / MAP / GPS
MovableCanvas *cv;
Arduino_GFX *G;
int OY = 0;

#include "themes.h"   // colour themes: every C_* colour comes from the active theme (TH)

struct SegStyle { float h, w, t, sp, k; };   // seven-segment digit shape (here: Arduino makes prototypes up top)

// ------------------------------------------------------------------ live data
struct Live {
  bool awake = false;
  uint32_t age = 999999;
  uint8_t d[64]; int dn = 0;
  uint8_t o[16]; int on = 0;
  uint8_t s[16]; int sn = 0;
  int lt = 0x17;
  uint8_t gps = 0, sats = 0; uint16_t kmh10 = 0;   // ESP-NOW only: GPS on the gauge (bit 0 heard, bit 1 fix)
  int32_t latE7 = 0, lonE7 = 0; uint16_t course10 = 0; uint32_t utc = 0, date = 0;
};
struct Values {
  bool ecu = false;                         // ECU answering with fresh data
  float rpm = 0, tps = 0, eot = 0, inj = 0, igt = 0, batt = 0, o2 = 0;
  float tpsV = NAN, ectV = NAN;             // raw sensor volts
  float trim = NAN;                         // fuel trim %, only in closed loop with the engine running
  float speed = NAN;                        // km/h from the gauge's GPS (NAN = no fix); simulated in demo
  int sats = 0; bool gpsSeen = false;       // satellites in use, GPS module heard
  bool fix = false; double lat = 0, lon = 0; float course = 0; uint32_t utc = 0, date = 0;   // GPS fix (map, track log)
  int fastIdle = -1;                        // table 0x17 byte 14 (meaning not confirmed)
  bool o2ok = false, openLoop = false, cut = false, neutral = false, pump = false;
};
struct Dtc {
  int state = 0;                            // 0 not read, 1 reading, 2 ok, 3 failed
  int nCur = 0, nMem = 0;
  uint8_t cur[6][2];
  uint32_t at = 0;
};

Live live;
Values val;
Dtc dtc;
uint32_t lastGood = 0, lastPoll = 0;
bool demo = false;
int page = 0;

static int parseArray(const String &js, const char *key, uint8_t *out, int cap) {
  int p = js.indexOf(key);
  if (p < 0) return 0;
  p = js.indexOf('[', p);
  int e = js.indexOf(']', p);
  if (p < 0 || e < 0) return 0;
  int n = 0, v = -1;
  for (int i = p + 1; i <= e && n < cap; i++) {
    char c = js[i];
    if (c >= '0' && c <= '9') v = (v < 0 ? 0 : v * 10) + (c - '0');
    else if (v >= 0) { out[n++] = (uint8_t)v; v = -1; }
  }
  return n;
}
static long parseNum(const String &js, const char *key, long def) {
  int p = js.indexOf(key);
  if (p < 0) return def;
  p += strlen(key);
  return js.substring(p).toInt();
}

bool fetchLive() {
  static HTTPClient http;
  static WiFiClient client;
  http.setReuse(true);
  http.setTimeout(400);
  if (!http.begin(client, "http://" GAUGE_HOST "/api/live")) return false;
  int code = http.GET();
  if (code != 200) { http.end(); return false; }
  String js = http.getString();
  live.awake = js.indexOf("\"awake\":true") >= 0;
  live.age = parseNum(js, "\"age\":", 999999);
  live.dn = parseArray(js, "\"d\":", live.d, sizeof live.d);
  live.on = parseArray(js, "\"o\":", live.o, sizeof live.o);
  live.sn = parseArray(js, "\"s\":", live.s, sizeof live.s);
  live.lt = parseNum(js, "\"lt\":", 0x17);
  return true;
}

// ---- ESP-NOW: packets arrive on the Wi-Fi task, are copied here and taken over in loop()
portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;
TglLive rxLive; volatile bool rxLiveNew = false;
TglDtc rxDtc; volatile bool rxDtcNew = false;
TglGps rxGps; volatile bool rxGpsNew = false;
volatile uint32_t rxCount = 0; volatile int rxRssi = 0;   // LINK page: packets from our gauge, last signal
float rxRate = 0;                                         // packets per second
TglGps gpsInfo;                                  // last TGL_GPS packet (GPS tab, gps_page.h)
uint32_t gpsInfoAt = 0;                          // when it arrived (0 = never)
uint8_t gaugeMac[6]; volatile bool gaugeKnown = false; bool gaugePeer = false;
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
const uint32_t MY_GAUGE = tglName(GAUGE_SSID);           // only packets from the gauge with this Wi-Fi name
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len < (int)sizeof(TglHead)) return;
  const TglHead *h = (const TglHead *)data;
  if (h->magic != TGL_MAGIC || h->ver != TGL_VER || h->name != MY_GAUGE) return;
  portENTER_CRITICAL(&rxMux);
  rxCount++;
  if (info->rx_ctrl) rxRssi = info->rx_ctrl->rssi;
  if (h->type == TGL_LIVE && len >= (int)sizeof(TglLive)) { memcpy(&rxLive, data, sizeof rxLive); rxLiveNew = true; }
  else if (h->type == TGL_DTC && len >= (int)sizeof(TglDtc)) { memcpy(&rxDtc, data, sizeof rxDtc); rxDtcNew = true; }
  else if (h->type == TGL_GPS && len >= (int)sizeof(TglGps)) { memcpy(&rxGps, data, sizeof rxGps); rxGpsNew = true; }
  if (!gaugeKnown) { memcpy(gaugeMac, info->src_addr, 6); gaugeKnown = true; }
  portEXIT_CRITICAL(&rxMux);
}
void espnowBegin() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(TGL_CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) { Serial.println("ESP-NOW init failed"); return; }
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t p = {};
  memcpy(p.peer_addr, BCAST, 6); p.channel = 0; p.ifidx = WIFI_IF_STA; p.encrypt = false;
  esp_now_add_peer(&p);
}
// returns true when a new live packet was taken into `live` (fault codes go straight into `dtc`)
bool takeEspNow();

static float inRange(float v, float lo, float hi) { return v >= lo && v <= hi ? v : 0; }

// Same decode as the gauge page (ecu_board.py): table 0x17 on the Wave 110i, other Honda tables best effort.
void decode() {
  Values v;
  v.ecu = live.awake && live.dn >= 14 && live.age < 3000;
  if (v.ecu) {
    const uint8_t *d = live.d;
    auto u16 = [&](int i) { return (int)d[i] * 256 + d[i + 1]; };
    auto ff = [&](int i) { return i >= live.dn || d[i] == 255; };
    bool w17 = live.lt == 0x17 || live.lt == 0x67;
    int b = 12, in = 14, g = 16;
    if (w17 || live.lt == 0x13 || live.lt == 0x63) { b = 10; in = 11; g = 13; }
    float eot = (float)d[5] - 40;
    if (ff(5) && !ff(9) && w17) eot = (float)d[9] - 40;   // Air Blade 125 keeps it in byte 9
    v.rpm = inRange(u16(0), 0, 12000);
    v.tps = min(100.0f, inRange(d[3] / 1.6f, 0, 100.5f));
    v.eot = inRange(eot, -30, 150);
    if (in + 1 < live.dn) v.inj = inRange(u16(in) / 200.0f, 0, 25);
    if (g < live.dn) v.igt = inRange(d[g] / 2.0f - 64, -20, 60);
    if (b < live.dn) v.batt = inRange(d[b] / 10.0f, 6, 16.5f);
    if (!ff(2)) v.tpsV = d[2] / 51.0f;            // 5 V / 255
    if (!ff(4)) v.ectV = d[4] / 51.0f;
    if (w17 && live.dn > 14) v.fastIdle = d[14];
    // table 0x20: byte 0 = O2 (x/51 V, above 61 = sensor not ready), byte 1 = fuel trim, exactly 128 in open loop
    bool o = live.on >= 2;
    if (o && live.o[0] <= 61) { v.o2 = live.o[0] / 51.0f; v.o2ok = true; }
    v.cut = v.tps < 3 && v.rpm > 3000;
    v.openLoop = o ? live.o[1] == 128 : v.tps > 70;
    if (o && !v.cut && !v.openLoop && v.rpm > 500 && live.o[1] > 0) v.trim = (live.o[1] - 128) * 100.0f / 128;
    v.neutral = live.sn >= 1 && live.s[0] == 1;
    v.pump = live.sn >= 5 && live.s[4];
  }
  // GPS works without the ECU (key off, engine off)
  v.gpsSeen = live.gps & 1;
  v.sats = live.sats;
  if (live.gps & 2) {
    v.speed = live.kmh10 / 10.0f;
    v.fix = true; v.lat = live.latE7 / 1e7; v.lon = live.lonE7 / 1e7; v.course = live.course10 / 10.0f;
    v.utc = live.utc; v.date = live.date;
  }
  val = v;
}

// Simulation: the Wave 110i ride loop of firmware/cyd_gauge (key-on, cold fast idle, then a 22 s loop with
// pull-away, cruise in closed loop, full throttle, decel fuel cut and idle in neutral), plus speed and the raw values.
struct Sim { uint32_t t0 = 0, last = 0; float rpm = 0, eot = 34, batt = 12.3f, speed = 0, dist = 0; } sim;
// simulated GPS (sim_gps.h): starts near the middle of the SD card map (mapFindCentre sets it), else Bangkok
double simLat0 = 13.7563, simLon0 = 100.5018;
void simGps(Values &v, float dt);
void mapFindCentre();
void setSim(bool on) {
  static bool centreDone = false;      // where the simulated GPS drives: found on the card the first time only
  if (on && !centreDone) { centreDone = true; mapFindCentre(); }
  demo = on;
  if (on) { sim = Sim(); sim.t0 = sim.last = millis(); dtc = Dtc(); dtc.state = 2; dtc.at = millis(); }
  else dtc = Dtc();
}
void demoValues() {
  uint32_t now = millis();
  float t = (now - sim.t0) / 1000.0f, dt = constrain((now - sim.last) / 1000.0f, 0.0f, 0.2f);
  sim.last = now;
  Values v;
  v.ecu = true;
  float tps = 0, target = 0, kmh = 0;               // kmh: km/h per 1000 rpm of the gear in use, 0 = neutral
  bool running = t >= 2.5f;
  float idle = sim.eot < 60 ? 1850 : 1450;
  float lt = running ? fmodf(t - 2.5f, 22.0f) : -1;
  if (!running) { tps = 0; target = 0; }
  else if (t < 9 || lt < 3) { tps = 0; target = idle; }
  else if (lt < 6) { tps = 40 + (lt - 3) * 6; target = 2000 + (lt - 3) * 1700; kmh = 6.5f; }
  else if (lt < 8) { tps = 55; target = 4300 + (lt - 6) * 1500; kmh = 9.5f; }
  else if (lt < 14) { tps = 17 + 3 * sinf(lt); target = 5000; kmh = 12.5f; }
  else if (lt < 16) { tps = 96; target = 5000 + (lt - 14) * 1900; kmh = 12.5f; }
  else if (lt < 19) { tps = 0; target = 8800 - (lt - 16) * 1900; kmh = 12.5f; }
  else { tps = 0; target = idle; }
  sim.rpm += (target - sim.rpm) * min(1.0f, dt * (target > sim.rpm ? 4.0f : 2.5f));
  if (!running) sim.rpm = 0;
  float rpm = sim.rpm + (running ? 25 * sinf(t * 31) : 0);
  float hot = 95 + (tps > 70 ? 15 : 0);
  if (running) sim.eot += (hot - sim.eot) * dt * 0.035f;
  sim.batt += ((running && rpm > 1800 ? 13.4f : running ? 12.9f : 12.3f) - sim.batt) * dt * 2;
  float sp = kmh > 0 ? sim.rpm * kmh / 1000 : 0;
  sim.speed += (sp - sim.speed) * min(1.0f, dt * (kmh > 0 ? 6.0f : 0.8f));
  v.cut = tps < 3 && rpm > 3000;
  bool open = tps >= 30 || sim.eot < 65;
  v.rpm = max(0.0f, rpm);
  v.tps = tps;
  v.eot = sim.eot;
  v.batt = sim.batt;
  v.igt = !running ? 0 : constrain(tps < 5 && rpm < 2200 ? 10 : 13 + rpm / 1000 * 2.7f - tps * .09f, 8, 38);
  v.inj = !running || v.cut ? 0 : tps < 5 ? (rpm < 2200 ? 1.45f : 1.05f) : constrain(1.25f + tps * .022f + rpm / 1000 * .07f + (tps >= 30 ? .35f : 0), .9f, 4);
  v.o2ok = running && t > 6;
  v.o2 = v.cut ? 0.04f : open ? 0.82f + 0.04f * sinf(t * 7) : 0.45f + 0.38f * sinf(t * 2 * PI * 1.1f);
  v.openLoop = open && !v.cut;
  if (running && !v.openLoop && !v.cut) v.trim = 2.5f + 4 * sinf(t * 0.7f);
  v.tpsV = 0.45f + tps * 0.035f;
  v.ectV = 3.4f - sim.eot * 0.028f;
  v.fastIdle = sim.eot < 60 ? 1 : 0;
  v.speed = sim.speed;
  v.neutral = running && kmh == 0;
  v.pump = t < 2.5f || running;
  v.gpsSeen = true; v.sats = 9;
  simGps(v, dt);                                     // position along the map's roads, satellites, time (sim_gps.h)
  val = v;
}

// Fault codes (/api/dtc, read only): {"awake":true,"cur":[[7,1]],"mem":[[7,1],[12,1]],"ok":true,"pages":n}
static int parsePairs(const String &js, int from, int to, uint8_t (*out)[2], int cap) {
  int n = 0, k = 0, v = -1, count = 0;
  for (int i = from; i < to; i++) {
    char c = js[i];
    if (c >= '0' && c <= '9') v = (v < 0 ? 0 : v * 10) + (c - '0');
    else if (v >= 0) {
      if (out && n < cap) out[n][k] = (uint8_t)v;
      v = -1;
      if (++k == 2) { k = 0; n++; count++; }
    }
  }
  return count;
}
void drawAll();
bool takeEspNow() {
  TglLive m; TglDtc dd; bool nl, nd, ng;
  portENTER_CRITICAL(&rxMux);
  ng = rxGpsNew; if (ng) { gpsInfo = rxGps; gpsInfoAt = millis(); rxGpsNew = false; }
  nl = rxLiveNew; if (nl) { m = rxLive; rxLiveNew = false; }
  nd = rxDtcNew; if (nd) { dd = rxDtc; rxDtcNew = false; }
  portEXIT_CRITICAL(&rxMux);
  if (gaugeKnown && !gaugePeer) {                // answer the gauge directly from now on
    esp_now_peer_info_t p = {};
    memcpy(p.peer_addr, gaugeMac, 6); p.channel = 0; p.ifidx = WIFI_IF_STA; p.encrypt = false;
    gaugePeer = esp_now_add_peer(&p) == ESP_OK;
    Serial.printf("gauge %02X:%02X:%02X:%02X:%02X:%02X\n", gaugeMac[0], gaugeMac[1], gaugeMac[2], gaugeMac[3], gaugeMac[4], gaugeMac[5]);
  }
  if (nd && !demo) {
    dtc.state = dd.ok ? 2 : 3;
    dtc.nCur = dd.nCur; dtc.nMem = dd.nMem;
    for (int i = 0; i < min((int)dd.nCur, 6); i++) { dtc.cur[i][0] = dd.cur[i][0]; dtc.cur[i][1] = dd.cur[i][1]; }
    dtc.at = millis();
  }
  if (!nl) return false;
  live.awake = m.awake;
  live.age = m.age == 65535 ? 999999 : m.age;
  live.dn = min((int)m.dn, (int)sizeof m.d); memcpy(live.d, m.d, live.dn);
  live.on = min((int)m.on, (int)sizeof m.o); memcpy(live.o, m.o, live.on);
  live.sn = min((int)m.sn, (int)sizeof m.s); memcpy(live.s, m.s, live.sn);
  live.lt = m.lt;
  live.gps = m.gps; live.sats = m.sats; live.kmh10 = m.kmh10;
  live.latE7 = m.latE7; live.lonE7 = m.lonE7; live.course10 = m.course10; live.utc = m.utc; live.date = m.date;
  return true;
}
void fetchDtc() {
  dtc.at = millis();
  if (demo) { dtc.state = 2; dtc.nCur = dtc.nMem = 0; return; }
#if LINK_ESPNOW
  // ask the gauge; the answer (TglDtc) arrives in takeEspNow(), loop() gives up after 12 s
  TglHead h = {TGL_MAGIC, TGL_VER, TGL_DTC_REQ, MY_GAUGE};
  dtc.state = esp_now_send(gaugePeer ? gaugeMac : BCAST, (const uint8_t *)&h, sizeof h) == ESP_OK ? 1 : 3;
  return;
#endif
  if (WiFi.status() != WL_CONNECTED) { dtc.state = 3; return; }
  dtc.state = 1;
  drawAll();                                     // show "READING" while the gauge asks the ECU (a few seconds)
  HTTPClient http;
  WiFiClient client;
  http.setTimeout(8000);
  bool ok = false;
  if (http.begin(client, "http://" GAUGE_HOST "/api/dtc") && http.GET() == 200) {
    String js = http.getString();
    int c = js.indexOf("\"cur\":["), m = js.indexOf("\"mem\":["), e = js.indexOf("\"ok\":");
    if (js.indexOf("\"ok\":true") >= 0 && c >= 0 && m > c && e > m) {
      dtc.nCur = parsePairs(js, c + 7, m, dtc.cur, 6);
      dtc.nMem = parsePairs(js, m + 7, e, nullptr, 0);
      ok = true;
    }
  }
  http.end();
  dtc.state = ok ? 2 : 3;
  dtc.at = millis();
}

// ------------------------------------------------------------------ drawing helpers (all shifted by OY)
static uint16_t lerp565(uint16_t a, uint16_t b, float t) {
  t = constrain(t, 0.0f, 1.0f);
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31, br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  return (uint16_t)(lroundf(ar + (br - ar) * t) << 11 | lroundf(ag + (bg - ag) * t) << 5 | lroundf(ab + (bb - ab) * t));
}
static inline void FR(int x, int y, int w, int h, uint16_t c) { G->fillRect(x, y - OY, w, h, c); }
static inline void HL(int x, int y, int w, uint16_t c) { G->drawFastHLine(x, y - OY, w, c); }
static inline void VL(int x, int y, int h, uint16_t c) { G->drawFastVLine(x, y - OY, h, c); }
static inline void FRR(int x, int y, int w, int h, int r, uint16_t c) { G->fillRoundRect(x, y - OY, w, h, r, c); }
static inline void DRR(int x, int y, int w, int h, int r, uint16_t c) { G->drawRoundRect(x, y - OY, w, h, r, c); }
static inline void FC(int x, int y, int r, uint16_t c) { G->fillCircle(x, y - OY, r, c); }
static inline void DC(int x, int y, int r, uint16_t c) { G->drawCircle(x, y - OY, r, c); }
static void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
  G->fillTriangle(lroundf(x0), lroundf(y0) - OY, lroundf(x1), lroundf(y1) - OY, lroundf(x2), lroundf(y2) - OY, c);
}
static void quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, uint16_t c) {
  tri(x0, y0, x1, y1, x2, y2, c);
  tri(x0, y0, x2, y2, x3, y3, c);
}
int txtW(const uint8_t *font, const char *s) {
  G->setFont(font);
  int16_t x1, y1; uint16_t w, h;
  G->getTextBounds(s, 0, 100, &x1, &y1, &w, &h);
  return w;
}
// text with its baseline at y; align -1 left, 0 centre, 1 right
void txt(const uint8_t *font, uint16_t col, const char *s, int x, int y, int align) {
  G->setFont(font);
  G->setTextColor(col);
  int16_t x1, y1; uint16_t w, h;
  G->getTextBounds(s, 0, 100, &x1, &y1, &w, &h);
  int lx = align < 0 ? x : align == 0 ? x - (int)w / 2 : x - (int)w;
  G->setCursor(lx - x1, y - OY);
  G->print(s);
}
static const char *T_(char *buf, size_t n, const char *fmt, float v) { snprintf(buf, n, fmt, v); return buf; }

// ---- seven-segment digits, slanted, with the unlit segments faintly visible like a real LCD
// segment bits: a top, b top right, c bottom right, d bottom, e bottom left, f top left, g middle
static uint8_t segBits(char c) {
  static const uint8_t DIG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
  static const uint8_t HEXS[6] = {0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};
  if (c >= '0' && c <= '9') return DIG[c - '0'];
  if (c >= 'A' && c <= 'F') return HEXS[c - 'A'];
  if (c >= 'a' && c <= 'f') return HEXS[c - 'a'];
  if (c == '-') return 0x40;
  return 0;
}
static SegStyle segStyle(float h) {
  if (digitStyle == 2) return {h, h * 0.52f, max(2.0f, h * 0.18f), h * 0.18f, 0.2f};   // SPORT: thick, more slant
  return {h, h * 0.5f, max(2.0f, h * 0.13f), h * 0.17f, 0.09f};
}
// SMOOTH digits: a Logisoso font about h tall instead of segments (text with letters stays on segments)
static const uint8_t *numFont(float h) {
  static const struct { int px; const uint8_t *f; } F[] = {
    {16, u8g2_font_logisoso16_tn}, {20, u8g2_font_logisoso20_tn}, {24, u8g2_font_logisoso24_tn}, {28, u8g2_font_logisoso28_tn},
    {32, u8g2_font_logisoso32_tn}, {38, u8g2_font_logisoso38_tn}, {46, u8g2_font_logisoso46_tn}, {54, u8g2_font_logisoso54_tn},
    {62, u8g2_font_logisoso62_tn}, {78, u8g2_font_logisoso78_tn}, {92, u8g2_font_logisoso92_tn}};
  const uint8_t *best = F[0].f;
  for (auto &e : F) if (e.px <= h * 1.08f) best = e.f;
  return best;
}
static bool smoothDigits(const char *s, char *o, size_t n) {
  if (digitStyle != 3) return false;
  size_t k = 0;
  for (; *s && k + 1 < n; s++) { if (isalpha((unsigned char)*s)) return false; if (*s != '_') o[k++] = *s; }
  o[k] = 0;
  return true;
}
int txtW(const uint8_t *font, const char *s);
void txt(const uint8_t *font, uint16_t col, const char *s, int x, int y, int align);
float segWidth(const char *s, float h) {
  char sm[24];
  if (smoothDigits(s, sm, sizeof sm)) return txtW(numFont(h), sm);
  SegStyle st = segStyle(h);
  float W = 0; int nd = 0;
  for (; *s; s++) {
    if (*s == '.' || *s == ',' || *s == '_') W += st.t + 1;
    else { W += st.w + st.sp; nd++; }
  }
  return nd ? W - st.sp : W;
}
static void segPoly(float *px, float *py, int n, float yb, float k, uint16_t c) {
  for (int i = 0; i < n; i++) px[i] += (yb - py[i]) * k;
  for (int i = 1; i + 1 < n; i++) tri(px[0], py[0], px[i], py[i], px[i + 1], py[i + 1], c);
}
static void segDigit(float x, float y, const SegStyle &s, uint8_t bits, uint16_t c) {
  float w = s.w, h = s.h, t = s.t, g = max(0.8f, t * 0.18f), yb = y + h;
  for (int i = 0; i < 7; i++) {
    if (!((bits >> i) & 1)) continue;
    float px[6], py[6];
    if (i == 0 || i == 3 || i == 6) {
      float yc = i == 0 ? y + t / 2 : i == 3 ? y + h - t / 2 : y + h / 2;
      float x0 = x + t / 2 + g, x1 = x + w - t / 2 - g;
      float ax[6] = {x0, x0 + t / 2, x1 - t / 2, x1, x1 - t / 2, x0 + t / 2};
      float ay[6] = {yc, yc - t / 2, yc - t / 2, yc, yc + t / 2, yc + t / 2};
      memcpy(px, ax, sizeof px); memcpy(py, ay, sizeof py);
    } else {
      float xc = (i == 1 || i == 2) ? x + w - t / 2 : x + t / 2;
      bool up = i == 1 || i == 5;
      float y0 = (up ? y + t / 2 : y + h / 2) + g, y1 = (up ? y + h / 2 : y + h - t / 2) - g;
      float ax[6] = {xc, xc + t / 2, xc + t / 2, xc, xc - t / 2, xc - t / 2};
      float ay[6] = {y0, y0 + t / 2, y1 - t / 2, y1, y1 - t / 2, y0 + t / 2};
      memcpy(px, ax, sizeof px); memcpy(py, ay, sizeof py);
    }
    segPoly(px, py, 6, yb, s.k, c);
  }
}
// draws s with its top at y; align 1 = x is the right edge, 0 = centre, -1 = left edge. Returns the left edge.
float seg7(const char *s, float x, float y, float h, uint16_t on, uint16_t ghost, int align) {
  char sm[24];
  if (smoothDigits(s, sm, sizeof sm)) {
    const uint8_t *f = numFont(h);
    float W = txtW(f, sm), lx = align > 0 ? x - W : align == 0 ? x - W / 2 : x;
    txt(f, on, sm, lx, y + h, -1);
    return lx;
  }
  if (digitStyle == 1) ghost = on;                 // CLEAN: no unlit segments
  SegStyle st = segStyle(h);
  float W = segWidth(s, h);
  float cx = align > 0 ? x - W : align == 0 ? x - W / 2 : x, left = cx, yb = y + h;
  for (; *s; s++) {
    char c = *s;
    if (c == '_') { cx += st.t + 1; continue; }
    if (c == '.' || c == ',') {
      float xl = cx - st.sp + 1, t = st.t;
      float px[4] = {xl, xl + t, xl + t, xl}, py[4] = {yb - t, yb - t, yb, yb};
      segPoly(px, py, 4, yb, st.k, on);
      if (c == ',') tri(xl + t, yb, xl + t * 0.1f, yb + t * 1.1f, xl, yb, on);
      cx += t + 1;
      continue;
    }
    if (ghost != on) segDigit(cx, y, st, 0x7F, ghost);
    segDigit(cx, y, st, segBits(c), on);
    cx += st.w + st.sp;
  }
  return left;
}

// row of bar segments x0..x1, lit up to frac with a gradient cA -> cB, baseline with three ticks under it
void segBar(int x0, int x1, int y, int h, int n, float frac, uint16_t cA, uint16_t cB, uint16_t off, bool base) {
  float pitch = (float)(x1 - x0) / n;
  int lit = (int)lroundf(constrain(frac, 0.0f, 1.0f) * n);
  for (int i = 0; i < n; i++) {
    int a = x0 + (int)lroundf(i * pitch), b = x0 + (int)lroundf((i + 1) * pitch) - 2;
    FR(a, y, max(1, b - a), h, i < lit ? lerp565(cA, cB, (float)i / max(1, n - 1)) : off);
  }
  if (base) {
    HL(x0, y + h + 3, x1 - x0 - 1, C_BORD);
    int m = (x0 + x1) / 2;
    VL(x0, y + h + 1, 4, C_BORD); VL(m, y + h + 1, 3, C_BORD); VL(x1 - 2, y + h + 1, 4, C_BORD);
  }
}
void degreeMark(int x, int y, int r, uint16_t c) { DC(x, y, r, c); DC(x, y, r - 1, c); }
// box with cut corners (top left and bottom right), outline and / or fill
static void bevelBox(int x, int y, int w, int h, int c, uint16_t line, uint16_t fill, bool doFill, int cbl = 0) {
  // corners cut: top left and bottom right by c, bottom left by cbl (0 = square)
  if (doFill)
    for (int r = 0; r < h; r++) {
      int l = r < c ? x + c - r : r > h - 1 - cbl ? x + (r - (h - 1 - cbl)) : x;
      int rr = r > h - 1 - c ? x + w - 1 - (r - (h - 1 - c)) : x + w - 1;
      HL(l, y + r, rr - l + 1, fill);
    }
  int X[7] = {x + c, x + w - 1, x + w - 1, x + w - 1 - c, x + cbl, x, x}, Y[7] = {y, y, y + h - 1 - c, y + h - 1, y + h - 1, y + h - 1 - cbl, y + c};
  for (int i = 0; i < 7; i++) G->drawLine(X[i], Y[i] - OY, X[(i + 1) % 7], Y[(i + 1) % 7] - OY, line);
}
void card(int x, int y, int w, int h, const char *title, int align = -1) {
  if (cardStyle == 3) { bevelBox(x, y, w, h, 8, C_BORD, TH->pillOff, true); if (title) txt(u8g2_font_helvB10_tr, C_TITLE, title, align < 0 ? x + 10 : x + w / 2, y + 17, align); return; }
  if (cardStyle == 1) FRR(x, y, w, h, RADI(6), TH->pillOff);     // FILLED
  if (cardStyle == 2) HL(x + 4, y + 22, w - 8, C_BORD);           // OPEN: a line under the title
  else DRR(x, y, w, h, RADI(6), C_BORD);
  if (title) txt(u8g2_font_helvB10_tr, C_TITLE, title, align < 0 ? x + 8 : x + w / 2, y + 17, align);
}

// ------------------------------------------------------------------ panel tuning (VCOM, backlight)
// The TN panel lets backlight through where it should be black. The ILI9341 VCOM voltages (0xC5 VCOMH/VCOML,
// 0xC7 offset) set how dark "black" gets; Arduino_GFX starts with C5 3E 28, C7 86. The BOOT button walks through
// these settings so the darkest one can be picked by eye on the bike.
struct Vcom { uint8_t h, l, off; };
const Vcom VCOMS[] = {
  {0x3E, 0x28, 0x86},   // 1 library default
  {0x3E, 0x28, 0x8E}, {0x3E, 0x28, 0x96}, {0x3E, 0x28, 0xA0}, {0x3E, 0x28, 0xB0}, {0x3E, 0x28, 0xC0},   // 2-6 offset up
  {0x3E, 0x28, 0x80},   // 7 offset at its lowest
  {0x35, 0x28, 0x86} /* 8: darkest black on the user's CYD */, {0x45, 0x28, 0x86}, {0x3E, 0x20, 0x86}, {0x3E, 0x30, 0x86},   // 8-11 VCOMH / VCOML
};
const int N_VCOM = sizeof VCOMS / sizeof VCOMS[0];
int vcomIdx = 7;                             // default: VCOM 8 (C5 35 28, picked by eye on this CYD)
uint32_t tuneShownAt = 0;
// SETTINGS page values (settings_page.h), saved in Preferences "panel"
int themeIdx = 0, nightThemeIdx = THEME_NIGHT;
int brightPct = 60;                          // backlight in %, 10..100
int autoBright = 0;                          // 1 = from the light sensor (LDR on IO34)
int nightMode = 0;                           // 0 off, 1 clock 18:30-06:00 (GPS time), 2 light sensor, 3 always
int nightPct = 20;                           // backlight at night
int dimIdx = 0, offIdx = 0;                  // DIM_MIN / OFF_MIN index: dim / switch off the screen when idle
bool screenOff = false, nightNow = false;
uint32_t lastActive = 0;
void backlightUpdate(bool force = false);
Preferences prefs;
void applyTune() {
  const Vcom &v = VCOMS[vcomIdx];
  bus->beginWrite();
  bus->writeCommand(0xC5); bus->write(v.h); bus->write(v.l);
  bus->writeCommand(0xC7); bus->write(v.off);
  bus->endWrite();
  backlightUpdate(true);
}
void saveTune() {
  prefs.putUChar("vcom", vcomIdx); prefs.putUChar("bright", brightPct);
  tuneShownAt = millis();
  Serial.printf("panel: VCOM %d (C5 %02X %02X, C7 %02X), backlight %d\n", vcomIdx + 1, VCOMS[vcomIdx].h, VCOMS[vcomIdx].l, VCOMS[vcomIdx].off, brightPct);
}

// ------------------------------------------------------------------ header and tabs
void drawHeader() {
  FRR(6, 4, 28, 28, 7, TH->logo);
  tri(24, 8, 14, 21, 21, 21, C_WHITE);                 // lightning bolt
  tri(18, 30, 28, 17, 21, 17, C_WHITE);
  // "THUNDER GAUGE" with the app's orange -> amber gradient, letter by letter
  const char *name = "THUNDER GAUGE";
  G->setFont(u8g2_font_helvB12_tr);
  int x = 41, W = txtW(u8g2_font_helvB12_tr, name);
  for (const char *p = name; *p; p++) {
    char ch[2] = {*p, 0};
    G->setTextColor(lerp565(TH->logoA, TH->logoB, (float)(x - 41) / W));
    G->setCursor(x, 26 - OY);
    G->print(ch);
    x = G->getCursorX();
  }
  // after a BOOT press: the panel setting just chosen, in place of the link state
  if (tuneShownAt && millis() - tuneShownAt < 3000) {   // 0 = never pressed (not at power-on)
    char t[28]; snprintf(t, sizeof t, "CONTRAST %d  %d%%", vcomIdx + 1, brightPct);
    txt(u8g2_font_helvB08_tr, C_SEG_LO, t, SW - 4, 23, 1);
    return;
  }
  // link state, right side: dot + word
  bool link = millis() - lastGood < STALE_MS;
  const char *st; uint16_t dot;
  if (demo) { st = "SIM"; dot = C_SEG_LO; }
  else if (!LINK_ESPNOW && WiFi.status() != WL_CONNECTED) { st = "WIFI"; dot = C_DIM; }
  else if (!link) { st = "LINK"; dot = C_RED; }
  else if (!val.ecu) { st = "ECU"; dot = C_DIM; }
  else { st = "ECU"; dot = C_GREEN; }
  int tw = txtW(u8g2_font_helvB08_tr, st);
  txt(u8g2_font_helvB08_tr, dot, st, SW - 6, 23, 1);
  FC(SW - 6 - tw - 7, 19, 3, dot);
}
void drawTabs() {
  // amber like the rest of the screen: open tab filled, the others framed
  const char *T[N_TABS] = {"RIDE", "SENSORS", "ANALYSIS", "MAP", "GPS"};
  // one font for every label: the biggest that fits the longest word (five tabs are narrow)
  static const uint8_t *tabFont = nullptr;
  if (!tabFont) {
    static const uint8_t *const FONTS[] = {u8g2_font_helvB08_tr, u8g2_font_helvR08_tr, u8g2_font_5x7_tr};
    for (const uint8_t *f : FONTS) {
      bool fits = true;
      for (int i = 0; i < N_TABS; i++) if (txtW(f, T[i]) > TAB_W - 6) fits = false;
      tabFont = f;
      if (fits) break;
    }
  }
  for (int i = 0; i < N_TABS; i++) {
    int x = i * TAB_W + 1, y = TAB_Y + 1, w = TAB_W - 2, h = SH - TAB_Y - 3;
    bool on = i == page;
    if (on) FRR(x, y, w, h, RADI(4), C_AMBER);
    else DRR(x, y, w, h, RADI(4), C_BORD);
    txt(tabFont, on ? C_BG : C_TITLE, T[i], x + w / 2, y + h / 2 + 4, 0);
  }
}

// ------------------------------------------------------------------ tab 1: ride
// rpm: segments along a quarter arc (bottom left, up) that runs on as a straight band to the right edge
const float AC_X = 122, AC_Y = 170, R_OUT = 108, R_IN = 86, ARC_A0 = 168, ARC_A1 = 270;
const float L_ARC = (R_OUT + R_IN) / 2 * (ARC_A1 - ARC_A0) * DEG_TO_RAD, L_ST = 110, L_TOT = L_ARC + L_ST;
static void pathPt(float s, float r, float &x, float &y) {
  if (s <= L_ARC) {
    float a = (ARC_A0 + s / L_ARC * (ARC_A1 - ARC_A0)) * DEG_TO_RAD;
    x = AC_X + r * cosf(a); y = AC_Y + r * sinf(a);
  } else { x = AC_X + (s - L_ARC); y = AC_Y - r; }
}
void rpmArc(float rpm, bool on) {
  const int N = 44;
  float pitch = L_TOT / N;
  for (int i = 0; i < N; i++) {
    float s0 = i * pitch + 0.6f, s1 = (i + 1) * pitch - 1.4f;
    float segRpm = (i + 0.5f) * RPM_SCALE / N;
    bool red = segRpm >= RPM_RED, lit = on && segRpm <= rpm + RPM_SCALE / N / 2;
    uint16_t c = red ? (lit ? C_RED : C_RED_OFF) : lit ? lerp565(C_SEG_LO, C_SEG_HI, segRpm / RPM_RED) : C_OFF;
    float x0, y0, x1, y1, x2, y2, x3, y3;
    pathPt(s0, R_IN, x0, y0); pathPt(s0, R_OUT, x1, y1); pathPt(s1, R_OUT, x2, y2); pathPt(s1, R_IN, x3, y3);
    quad(x0, y0, x1, y1, x2, y2, x3, y3, c);
  }
  // thin rails along the straight part, red over the red zone
  float xr = AC_X + (RPM_RED / (float)RPM_SCALE * L_TOT - L_ARC);
  for (int k = 0; k < 2; k++) {
    int y = k ? AC_Y - R_IN + 3 : AC_Y - R_OUT - 3;
    HL(AC_X, y, xr - AC_X, C_BORD);
    HL(xr, y, AC_X + L_ST - xr, C_RED);
  }
  // scale in thousands: inside the arc, under the straight band
  for (int v = 0; v <= RPM_SCALE / 1000; v += 2) {
    float s = v * 1000.0f / RPM_SCALE * L_TOT, x, y;
    char b[4]; snprintf(b, sizeof b, "%d", v);
    if (s <= L_ARC) { pathPt(s, R_IN - 12, x, y); txt(u8g2_font_helvB10_tr, C_SCALE, b, x, y + 5, 0); }
    else { pathPt(s, R_IN - 14, x, y); txt(u8g2_font_helvB10_tr, C_SCALE, b, min(x, (float)SW - 10), y + 4, 0); }
  }
}
void rideClassic() {
  bool on = val.ecu;
  char b[16];
  rpmArc(val.rpm, on);
  // rpm, big in the middle, with a thousands comma ('_' keeps the comma's room below 1,000)
  int r = on ? (int)lroundf(val.rpm) : -1;
  char d5[8];
  if (r >= 0) snprintf(d5, sizeof d5, "%5d", min(r, 99999)); else strcpy(d5, "    -");
  snprintf(b, sizeof b, "%c%c%c%c%c%c", d5[0], d5[1], r >= 1000 ? ',' : '_', d5[2], d5[3], d5[4]);
  seg7(b, 232, 126, 46, on ? C_AMBER : C_OFF, C_GHOST, 1);
  txt(u8g2_font_helvB08_tr, C_TITLE, "rpm", 232, 187, 1);
  // engine temperature and battery
  txt(u8g2_font_helvB10_tr, C_TITLE, "ECT", 8, 219, -1);
  if (on) snprintf(b, sizeof b, "%3d", (int)lroundf(val.eot)); else strcpy(b, "  -");
  uint16_t ec = !on ? C_OFF : val.eot >= EOT_CRIT ? C_RED : C_AMBER;
  seg7(b, 90, 198, 21, ec, C_GHOST, 1);
  degreeMark(97, 202, 3, ec);
  txt(u8g2_font_helvB10_tr, ec, "C", 101, 219, -1);
  txt(u8g2_font_helvB10_tr, C_TITLE, "BATT", 8, 247, -1);
  if (on && val.batt > 0) snprintf(b, sizeof b, "%4.1f", val.batt); else strcpy(b, "  -");
  uint16_t bc = !on ? C_OFF : (val.batt < BATT_LOW || val.batt > BATT_HIGH) ? C_RED : C_AMBER;
  seg7(b, 92, 226, 21, bc, C_GHOST, 1);
  txt(u8g2_font_helvB10_tr, bc, "V", 96, 247, -1);
  // speed: from GPS later; for now only in simulation, "--" otherwise
  bool sp = !isnan(val.speed);              // GPS speed shows even with the ECU off
  if (sp) snprintf(b, sizeof b, "%3d", (int)lroundf(val.speed)); else strcpy(b, " --");
  seg7(b, 198, 200, 32, sp ? C_AMBER : C_OFF, C_GHOST, 1);
  txt(u8g2_font_helvB10_tr, sp ? C_AMBER : C_TITLE, "km/h", 234, 232, 1);
  // satellites under it: green with a fix, dim while searching, "NO GPS" when the gauge hears no GPS module
  if (val.gpsSeen) snprintf(b, sizeof b, "SAT %d", val.sats); else strcpy(b, "NO GPS");
  txt(u8g2_font_helvB08_tr, sp ? C_GREEN : val.gpsSeen ? C_DIM : C_OFF, b, 234, 246, 1);
  // throttle and injection bars
  txt(u8g2_font_helvB08_tr, C_TITLE, "TPS", 8, 262, -1);
  txt(u8g2_font_helvB08_tr, C_TITLE, "INJ", 126, 262, -1);
  segBar(8, 116, 266, 14, 18, on ? val.tps / 100 : 0, C_SEG_LO, C_SEG_HI, C_OFF, true);
  segBar(126, 234, 266, 14, 18, on ? val.inj / INJ_SCALE : 0, C_SEG_LO, C_SEG_HI, C_OFF, true);
}

#include "ride_layouts.h"   // ANALOG / MINIMAL / RACE / BARS and pageRide()

// ------------------------------------------------------------------ tab 2: sensors (2 x 4 cards)
const int N_CARDS = 8;
const int CX2[2] = {4, 122}, CY2[4] = {38, 101, 164, 227}, CW2 = 114, CH2 = 59;
// number with the unit (or degree mark) to its right; the raw sensor volts / extra text sit in the title row
void valueCard(int col, int row, const char *title, const char *v, uint16_t c, const char *sub, const char *unit, bool deg) {
  int x = CX2[col], y = CY2[row];
  card(x, y, CW2, CH2, title);
  seg7(v, x + CW2 - 26, y + 23, 30, c, C_GHOST, 1);
  if (sub) txt(u8g2_font_helvB08_tr, c, sub, x + CW2 - 7, y + 17, 1);
  if (deg) degreeMark(x + CW2 - 16, y + 27, 3, c);
  else if (unit) txt(u8g2_font_helvB10_tr, c, unit, x + CW2 - 6, y + 53, 1);
}
void bigCard(int col, int row, const char *title, const char *v, uint16_t c, const char *sub, const char *unit, bool deg) {
  valueCard(col, row, title, v, c, sub, unit, deg);
}
// (the bar under the number was taken out; the arguments stay so the callers read the same)
void barCard(int col, int row, const char *title, const char *v, uint16_t c, const char *unit, bool deg, float, uint16_t, uint16_t) {
  valueCard(col, row, title, v, c, nullptr, unit, deg);
}
void fastIdleValue(int cx, int top, int h, bool on) {
  // "0x" in text, then two hex digits
  char b[4];
  if (on && val.fastIdle >= 0) snprintf(b, sizeof b, "%02X", val.fastIdle); else strcpy(b, "--");
  uint16_t c = on && val.fastIdle >= 0 ? C_AMBER : C_OFF;
  float w = segWidth(b, h), xw = txtW(u8g2_font_helvB14_tr, "0x") + 4, x0 = cx - (w + xw) / 2;
  txt(u8g2_font_helvB14_tr, c, "0x", x0, top + h, -1);
  seg7(b, x0 + xw, top, h, c, C_GHOST, -1);
}
// Each card shows one sensor picked from this list. Tap a card = the next sensor not already on another card.
// The choice is saved (Preferences "panel" / "sens").
enum { S_TPS, S_ECT, S_INJ, S_IGT, S_O2, S_FIDLE, S_RPM, S_BATT, S_TRIM, S_SPEED, N_SENS };
uint8_t sensSlot[N_CARDS] = {S_TPS, S_ECT, S_INJ, S_IGT, S_O2, S_FIDLE, S_RPM, S_BATT};
void drawSensor(int id, int col, int row) {
  bool on = val.ecu;
  char b[12], s[12];
  switch (id) {
    case S_TPS:   // % + volts
      if (on) snprintf(b, sizeof b, "%3d", (int)lroundf(val.tps)); else strcpy(b, "  -");
      bigCard(col, row, "TPS", b, on ? C_AMBER : C_OFF, on && !isnan(val.tpsV) ? T_(s, sizeof s, "%.2fV", val.tpsV) : nullptr, "%", false);
      break;
    case S_ECT: {  // engine temperature + sensor volts
      if (on) snprintf(b, sizeof b, "%3d", (int)lroundf(val.eot)); else strcpy(b, "  -");
      uint16_t ec = !on ? C_OFF : val.eot >= EOT_CRIT ? C_RED : C_AMBER;
      bigCard(col, row, "ECT", b, ec, on && !isnan(val.ectV) ? T_(s, sizeof s, "%.2fV", val.ectV) : nullptr, " C", true);
      break;
    }
    case S_INJ:
      if (on) snprintf(b, sizeof b, "%4.2f", val.inj); else strcpy(b, " -");
      barCard(col, row, "INJ", b, on ? C_AMBER : C_OFF, "ms", false, on ? val.inj / INJ_SCALE : 0, C_SEG_LO, C_SEG_HI);
      break;
    case S_IGT:
      if (on) snprintf(b, sizeof b, "%4.1f", val.igt); else strcpy(b, " -");
      barCard(col, row, "IGT", b, on ? C_AMBER : C_OFF, "", true, on ? val.igt / IGT_SCALE : 0, C_SEG_LO, C_SEG_HI);
      break;
    case S_O2: {  // bar coloured by the zone (lean red, stoich green, rich amber)
      bool o2 = on && val.o2ok;
      uint16_t oc = !o2 ? C_OFF : val.o2 < .35f ? C_RED : val.o2 > .6f ? C_SEG_HI : C_GREEN;
      if (o2) snprintf(b, sizeof b, "%4.2f", val.o2); else strcpy(b, " -");
      barCard(col, row, "O2", b, o2 ? C_AMBER : C_OFF, "V", false, o2 ? val.o2 : 0, oc, oc);
      break;
    }
    case S_FIDLE:
      card(CX2[col], CY2[row], CW2, CH2, "FAST-IDLE");
      fastIdleValue(CX2[col] + CW2 / 2, CY2[row] + 23, 30, on);
      break;
    case S_RPM: {
      int r = min(9999, (int)lroundf(val.rpm));
      if (on) snprintf(b, sizeof b, "%4d", r); else strcpy(b, "   -");
      uint16_t rc = !on ? C_OFF : val.rpm >= RPM_RED ? C_RED : C_AMBER;
      barCard(col, row, "RPM", b, rc, "", false, on ? val.rpm / RPM_SCALE : 0, C_SEG_LO, C_SEG_HI);
      break;
    }
    case S_BATT: {
      bool bo = on && val.batt > 0;
      if (bo) snprintf(b, sizeof b, "%4.1f", val.batt); else strcpy(b, "  -");
      uint16_t bc = !bo ? C_OFF : (val.batt < BATT_LOW || val.batt > BATT_HIGH) ? C_RED : C_AMBER;
      bigCard(col, row, "BATT", b, bc, nullptr, "V", false);
      break;
    }
    case S_TRIM: {  // fuel trim, only in closed loop; bar centre = 0 %
      bool tr = on && !isnan(val.trim);
      if (tr) snprintf(b, sizeof b, "%4.1f", val.trim); else strcpy(b, " -");
      barCard(col, row, "TRIM", b, tr ? C_AMBER : C_OFF, "%", false, tr ? (val.trim + TRIM_SCALE) / (2 * TRIM_SCALE) : 0, C_SEG_LO, C_SEG_HI);
      break;
    }
    case S_SPEED: {  // from the gauge's GPS, works without the ECU
      bool sp = !isnan(val.speed);
      if (sp) snprintf(b, sizeof b, "%3d", (int)lroundf(val.speed)); else strcpy(b, "  -");
      bigCard(col, row, "SPEED", b, sp ? C_AMBER : C_OFF, "km/h", "", false);
      break;
    }
  }
}
void pageSensors() {
  for (int i = 0; i < N_CARDS; i++) drawSensor(sensSlot[i], i % 2, i / 2);
}
// tap on the Sensors page: which card (0-7), or -1
int sensorCardHit(int x, int y) {
  for (int i = 0; i < N_CARDS; i++) {
    int cx = CX2[i % 2], cy = CY2[i / 2];
    if (x >= cx && x < cx + CW2 && y >= cy && y < cy + CH2) return i;
  }
  return -1;
}
void sensorNext(int slot) {
  int id = sensSlot[slot];
  for (int n = 0; n < N_SENS; n++) {
    id = (id + 1) % N_SENS;
    bool used = false;
    for (int i = 0; i < N_CARDS; i++) if (i != slot && sensSlot[i] == id) used = true;
    if (!used) break;
  }
  sensSlot[slot] = id;
  prefs.putBytes("sens", sensSlot, sizeof sensSlot);
}
void sensorLoad() {
  uint8_t t[N_CARDS];
  if (prefs.getBytes("sens", t, sizeof t) != sizeof t) return;   // an older 6-card save -> defaults
  for (int i = 0; i < N_CARDS; i++) if (t[i] >= N_SENS) return;
  memcpy(sensSlot, t, sizeof t);
}

// ------------------------------------------------------------------ tab 3: analysis
void pill(int x, int y, int w, const char *t, bool on, uint16_t c, uint16_t tc) {
  FRR(x, y, w, 20, 10, on ? c : TH->pillOff);
  txt(u8g2_font_helvB08_tr, on ? tc : TH->pillTxt, t, x + w / 2, y + 14, 0);
}
void pageAnalysis() {
  bool on = val.ecu;
  char b[16];
  // injection mode
  DRR(4, 38, 232, 36, 6, C_BORD);
  txt(u8g2_font_helvB10_tr, C_TITLE, "INJ MODE", 11, 61, -1);
  int mode = !on ? -1 : val.cut ? 2 : val.openLoop ? 1 : 0;
  pill(90, 46, 54, "CLOSED", mode == 0, C_GREEN, C_BG);
  pill(148, 46, 42, "OPEN", mode == 1, C_SEG_HI, C_BG);
  pill(194, 46, 36, "CUT", mode == 2, C_RED, C_WHITE);
  // fuel trim with a centre-zero bar
  DRR(4, 78, 232, 80, 6, C_BORD);
  txt(u8g2_font_helvB10_tr, C_TITLE, "FUEL TRIM", 11, 96, -1);
  bool tr = on && !isnan(val.trim);
  uint16_t tc = tr ? C_AMBER : C_OFF;
  if (tr) snprintf(b, sizeof b, "%4.1f", fabsf(val.trim)); else strcpy(b, "  --");
  txt(u8g2_font_helvB18_tr, tc, "%", 229, 120, 1);
  float left = seg7(b, 208, 86, 34, tc, C_GHOST, 1);
  if (tr) {                                  // sign as segment bars
    float cx = left - 12, cy = 103, t = 4.5f;
    FR(cx - 7, cy - t / 2, 14, t, tc);
    if (val.trim >= 0) FR(cx - t / 2, cy - 7, t, 14, tc);
  }
  {
    const int x0 = 12, x1 = 228, y = 130, h = 13, n = 35, mid = n / 2;
    float pitch = (float)(x1 - x0) / n;
    int k = tr ? (int)lroundf(constrain(val.trim / TRIM_SCALE, -1.0f, 1.0f) * mid) : 0;
    for (int i = 0; i < n; i++) {
      int a = x0 + (int)lroundf(i * pitch), e = x0 + (int)lroundf((i + 1) * pitch) - 2;
      int d = i - mid;
      bool lit = tr && (d == 0 || (k > 0 && d > 0 && d <= k) || (k < 0 && d < 0 && d >= k));
      FR(a, y, max(1, e - a), h, d == 0 ? (tr ? C_SEG_LO : C_OFF) : lit ? C_AMBER : C_OFF);
    }
    int cx = x0 + (int)lroundf((mid + 0.5f) * pitch) - 1;
    HL(x0, y + h + 4, x1 - x0, C_BORD);
    VL(x0, y + h + 2, 4, C_BORD); VL(cx, y + h + 1, 6, C_TITLE); VL(x1 - 1, y + h + 2, 4, C_BORD);
  }
  // fuel pump, neutral
  card(4, 162, 114, 60, "FUEL PUMP", 0);
  txt(u8g2_font_helvB18_tr, !on ? C_OFF : val.pump ? C_GREEN : C_DIM, !on ? "-" : val.pump ? "ON" : "OFF", 61, 210, 0);
  card(122, 162, 114, 60, "NEUTRAL", 0);
  if (on && val.neutral) txt(u8g2_font_helvB18_tr, C_GREEN, "N", 179, 210, 0);
  else txt(u8g2_font_helvB12_tr, on ? C_DIM : C_OFF, on ? "IN GEAR" : "-", 179, 206, 0);
  // fault codes
  DRR(4, 226, 232, 62, 6, C_BORD);
  txt(u8g2_font_helvB10_tr, C_TITLE, "DTC CODE", 11, 244, -1);
  if (dtc.state == 2) {
    snprintf(b, sizeof b, "MEM %d", dtc.nMem);
    txt(u8g2_font_helvB08_tr, dtc.nMem ? C_SEG_HI : C_DIM, b, 229, 243, 1);
    if (!dtc.nCur) txt(u8g2_font_helvB18_tr, C_GREEN, "NONE", 120, 277, 0);
    else {
      char line[40] = "";
      int shown = min(dtc.nCur, 3);
      for (int i = 0; i < shown; i++) {
        char one[10]; snprintf(one, sizeof one, "%s%d-%d", i ? " " : "", dtc.cur[i][0], dtc.cur[i][1]);
        strncat(line, one, sizeof line - strlen(line) - 1);
      }
      if (dtc.nCur > shown) { char more[8]; snprintf(more, sizeof more, " +%d", dtc.nCur - shown); strncat(line, more, sizeof line - strlen(line) - 1); }
      txt(u8g2_font_helvB18_tr, C_RED, line, 120, 277, 0);
    }
  } else {
    const char *w = dtc.state == 1 ? "READING..." : dtc.state == 3 ? "NO ANSWER" : on ? "TAP TAB" : "-";
    txt(u8g2_font_helvB12_tr, C_DIM, w, 120, 274, 0);
  }
}

// ------------------------------------------------------------------ tab 4: map (+ track log)
#include "map_track.h"
#include "trips.h"        // TRIPS: saved rides as a list, replay on the map (button on the MAP tab)
#include "gps_page.h"     // tab 5: GPS details
#include "sim_gps.h"      // SIMULATION: drive along the map's roads, made-up satellites
#include "link_page.h"    // LINK page: tap the link state in the header
#include "settings_page.h"  // SETTINGS page: tap the logo

// ------------------------------------------------------------------ frame
void drawAll() {
  for (int b = 0; b < SH / BAND; b++) {
    OY = b * BAND;
    cv->moveTo(0, OY);
    cv->fillScreen(C_BG);
    if (page == 0) pageRide(); else if (page == 1) pageSensors(); else if (page == 2) pageAnalysis(); else if (page == 3) pageMap(); else if (page == 4) pageGps(); else if (page == PAGE_LINK) pageLink(); else if (page == PAGE_CAL) pageCal(); else if (page == PAGE_TRIPS) pageTrips(); else pageSettings();
    if (OY < HEAD_H) { FR(0, 0, SW, HEAD_H, C_BG); drawHeader(); }   // map trail lines may reach under the header
    if (OY + BAND > TAB_Y) { FR(0, TAB_Y, SW, SH - TAB_Y, C_BG); drawTabs(); }
    cv->flush();
  }
}

// ------------------------------------------------------------------ power-on logo
// big lightning-bolt badge, THUNDER / GAUGE in the header gradient, a loading bar; shown while the SD card
// and the radio start (at least SPLASH_MS in all)
const uint32_t SPLASH_MS = 1800;
static void splashName(const char *t, int y) {
  const uint8_t *f = u8g2_font_helvB18_tr;
  int W = txtW(f, t), x = SW / 2 - W / 2, x0 = x;
  G->setFont(f);
  for (const char *p = t; *p; p++) {
    char ch[2] = {*p, 0};
    G->setTextColor(lerp565(TH->logoA, TH->logoB, (float)(x - x0) / W));
    G->setCursor(x, y - OY);
    G->print(ch);
    x = G->getCursorX();
  }
}
void splash(float prog) {
  for (int b = 0; b < SH / BAND; b++) {
    OY = b * BAND;
    cv->moveTo(0, OY);
    cv->fillScreen(C_BG);
    // badge: rounded square with the bolt of the header logo, scaled up
    const int S = 96, bx = SW / 2 - S / 2, by = 56;
    const float k = S / 28.0f;
    FRR(bx - 3, by - 3, S + 6, S + 6, RADI(24), lerp565(TH->logo, C_BG, 0.6f));
    FRR(bx, by, S, S, RADI(22), TH->logo);
    tri(bx + 18 * k, by + 4 * k, bx + 8 * k, by + 17 * k, bx + 15 * k, by + 17 * k, C_WHITE);
    tri(bx + 12 * k, by + 26 * k, bx + 22 * k, by + 13 * k, bx + 15 * k, by + 13 * k, C_WHITE);
    splashName("THUNDER", 194);
    splashName("GAUGE", 222);
    txt(u8g2_font_helvB08_tr, C_DIM, "ECU DASH  -  CYD", SW / 2, 244, 0);
    // loading bar
    const int lx = 50, lw = SW - 100, ly = 276;
    DRR(lx, ly, lw, 8, RADI(4), C_BORD);
    int fw = (int)((lw - 4) * constrain(prog, 0.0f, 1.0f));
    if (fw > 0) FRR(lx + 2, ly + 2, fw, 4, RADI(2), C_AMBER);
    cv->flush();
  }
}

// ------------------------------------------------------------------ touch (XPT2046, bit-banged on the CYD touch pins)
#define PIN_TP_CLK 25
#define PIN_TP_MOSI 32
#define PIN_TP_MISO 39
#define PIN_TP_CS 33
static uint16_t xptRead(uint8_t cmd) {
  for (int i = 7; i >= 0; i--) {
    digitalWrite(PIN_TP_MOSI, (cmd >> i) & 1);
    digitalWrite(PIN_TP_CLK, HIGH); delayMicroseconds(1);
    digitalWrite(PIN_TP_CLK, LOW); delayMicroseconds(1);
  }
  digitalWrite(PIN_TP_MOSI, LOW);
  uint16_t v = 0;
  for (int i = 0; i < 16; i++) {
    digitalWrite(PIN_TP_CLK, HIGH); delayMicroseconds(1);
    v = v << 1 | digitalRead(PIN_TP_MISO);
    digitalWrite(PIN_TP_CLK, LOW); delayMicroseconds(1);
  }
  return (v >> 3) & 0x0FFF;
}
// pressed? and where, in screen pixels. The Dragon Radar port (landscape, rotation 1) maps raw 0x91 to its x and
// 0xD1 to its y; in portrait (rotation 0) that landscape x is our y and our x is 239 minus its y.
bool touchAt(int &x, int &y) {
  digitalWrite(PIN_TP_CS, LOW);
  int z = xptRead(0xB1) + 4095 - xptRead(0xC1);
  bool down = z >= 400;
  int rx = 0, ry = 0;
  if (down) {
    xptRead(0x91);
    for (int i = 0; i < 3; i++) { rx += xptRead(0x91); ry += xptRead(0xD1); }
    rx /= 3; ry /= 3;
  }
  xptRead(0xD0);
  digitalWrite(PIN_TP_CS, HIGH);
  if (!down) return false;
  touchRawX = rx; touchRawY = ry;
  if (touchCal) {        // two-point calibration from SETTINGS > TOUCH CAL (already in this rotation)
    y = constrain((int)lroundf(calAy * rx + calBy), 0, SH - 1);
    x = constrain((int)lroundf(calAx * ry + calBx), 0, SW - 1);
  } else {
    y = constrain(map(rx, TOUCH_RAW_LO, TOUCH_RAW_HI, 0, SH - 1), 0, SH - 1);
    x = SW - 1 - constrain(map(ry, TOUCH_RAW_LO, TOUCH_RAW_HI, 0, SW - 1), 0, SW - 1);
    if (SCREEN_ROTATION == 2) { x = SW - 1 - x; y = SH - 1 - y; }
  }
  static uint32_t lastLog = 0;
  if (millis() - lastLog > 300) { lastLog = millis(); Serial.printf("touch raw %d,%d -> %d,%d\n", rx, ry, x, y); }
  return true;
}

void openPage(int p) {
  if (replayOn) replayStop();                    // a tab ends the replay
  page = p;
  if (page == 2 && val.ecu && (dtc.state != 2 || millis() - dtc.at > 30000)) fetchDtc();
}

// ------------------------------------------------------------------ main
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOOT, INPUT_PULLUP);
  ledcAttach(PIN_TFT_BL, 25000, 8);   // 25 kHz: เหนือช่วงที่หูได้ยิน (5 kHz มีเสียงหวีดตอนใช้แบต)
  ledcWrite(PIN_TFT_BL, 0);
  panel->begin(40000000);
  panel->fillScreen(C_BG);
  cv = new MovableCanvas(SW, BAND, panel, 0, 0);       // before Wi-Fi, while the heap is in large blocks
  bool ok = cv->begin(GFX_SKIP_OUTPUT_BEGIN);
  G = cv;
  pinMode(PIN_TP_CLK, OUTPUT); pinMode(PIN_TP_MOSI, OUTPUT); pinMode(PIN_TP_CS, OUTPUT); pinMode(PIN_TP_MISO, INPUT);
  digitalWrite(PIN_TP_CS, HIGH); digitalWrite(PIN_TP_CLK, LOW);
  // settings first, then the first frame and the backlight, so the screen is up before the SD card is read
  prefs.begin("panel", false);
  vcomIdx = min((int)prefs.getUChar("vcom", 7), N_VCOM - 1);
  settingsLoad();                                      // theme, brightness, night mode, dim / off timers
  calLoad();                                           // touch calibration, if it was done
  chartLoad();                                         // which two values the Ride charts show
  lastActive = millis();
  recOn = prefs.getBool("rec", false);                 // REC switch as it was at power-off
  sensorLoad();                                        // which sensor each card on the Sensors tab shows
  gpsPosShown = prefs.getBool("gpspos", true);         // GPS tab: LAT / LON shown or hidden
  splash(0.15);                                        // power-on logo
  applyTune();                                         // backlight on
  mapBegin();                                          // SD card + map buffer (61 KB), before Wi-Fi
  splash(0.6);
  mapSetZoom(prefs.getUChar("mapz", 14));               // map zoom as it was (or the nearest the card has)
  Serial.printf("canvas %s, heap %u, largest %u\n", ok ? "ok" : "FAILED", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
#if LINK_ESPNOW
  espnowBegin();
#else
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(GAUGE_SSID, GAUGE_PASS);
#endif
  // keep the logo up for SPLASH_MS in all, the bar filling to the end
  while (millis() < SPLASH_MS) { splash(0.6f + 0.4f * millis() / SPLASH_MS); delay(60); }
  splash(1.0f);
  delay(150);
  lastActive = millis();
}

void loop() {
  uint32_t now = millis();
  // BOOT: short press = next VCOM (contrast), hold 1 s = brightness +20 %
  static bool btnPrev = true, btnHeld = false;
  static uint32_t btnAt = 0;
  bool btn = digitalRead(PIN_BOOT);
  if (!btn && btnPrev) { btnAt = now; btnHeld = false; }
  if (!btn && !btnHeld && now - btnAt >= 1000) { btnHeld = true; brightPct = brightPct >= 100 ? 20 : min(100, brightPct + 20); autoBright = 0; applyTune(); saveTune(); }
  if (btn && !btnPrev && !btnHeld && now - btnAt >= 30) { vcomIdx = (vcomIdx + 1) % N_VCOM; applyTune(); saveTune(); }
  btnPrev = btn;

  static bool ecuPrev = false;
  if (demo) { demoValues(); takeEspNow(); }
#if LINK_ESPNOW
  else if (takeEspNow()) { lastGood = now; decode(); }
  else if (now - lastGood > STALE_MS) { live = Live(); decode(); }
  if (!demo && dtc.state == 1 && now - dtc.at > 12000) dtc.state = 3;   // the gauge never answered
#else
  else if (demo) {}
  else if (now - lastPoll >= POLL_MS) {
    lastPoll = now;
    if (WiFi.status() == WL_CONNECTED && fetchLive()) { lastGood = now; decode(); }
    else if (now - lastGood > STALE_MS) { live = Live(); decode(); }
  }
#endif
  // fault codes: once when the ECU starts answering (as the gauge page), then every DTC_EVERY_MS on the Analysis tab
  if (!demo && val.ecu && !ecuPrev) fetchDtc();
  else if (!demo && val.ecu && page == 2 && now - dtc.at > DTC_EVERY_MS) fetchDtc();
  if (!val.ecu && !demo && dtc.state == 2 && now - lastGood > 10000) dtc = Dtc();
  ecuPrev = val.ecu;

  // touch: tap a tab = open it, a Sensors card = next sensor, REC chip on the map = recording on/off, hold 0.8 s = simulation on/off
  static bool wasDown = false, held = false;
  static uint32_t tTouch = 0, downAt = 0;
  static int tx = 0, ty = 0, tRawX = 0, tRawY = 0;
  if (now - tTouch >= 30) {
    tTouch = now;
    int x, y;
    bool down = touchAt(x, y);
    static bool wakeTap = false;
    if (down) lastActive = now;
    if (down && !wasDown) { downAt = now; held = false; wakeTap = screenOff; if (screenOff) backlightUpdate(true); }   // a touch on a dark screen only wakes it
    // the tap is where the touch last was before lifting: a stylus' first sample, while the pressure builds, is off
    if (down) { tx = x; ty = y; tRawX = touchRawX; tRawY = touchRawY; }
    if (down && !held && !wakeTap && page != PAGE_SET && page != PAGE_CAL && page != PAGE_TRIPS && !replayOn && now - downAt >= 800) { held = true; setSim(!demo); }
    if (!down && wasDown && !held && !wakeTap && now - downAt < 600) {
      if (page == PAGE_CAL) calTap(tRawX, tRawY);     // touch calibration: the two crosses
      else if (logoTapHit(tx, ty)) openPage(PAGE_SET);     // logo: SETTINGS page
      else if (settingsTap(tx, ty)) {}                // a row on the SETTINGS page
      else if (linkTapHit(tx, ty)) openPage(PAGE_LINK);   // link state in the header: connection details
      else if (tripsTap(tx, ty)) {}                  // TRIPS button, the trip list, the replay controls
      else if (recChipHit(tx, ty)) recToggle();  // REC chip on the map
      else if (zoomHit(tx, ty)) mapZoomNext();   // scale bar on the map: zoom 13 / 14 / 15
      else if (gpsPosHit(tx, ty)) { gpsPosShown = !gpsPosShown; prefs.putBool("gpspos", gpsPosShown); }   // GPS: LAT / LON
      else if (chartTap(tx, ty)) {}                  // Ride chart: left half = line A, right half = line B
      else if (page == 1 && sensorCardHit(tx, ty) >= 0) sensorNext(sensorCardHit(tx, ty));   // card: next sensor
      else if (ty >= TAB_Y - 6) openPage(constrain(tx / TAB_W, 0, N_TABS - 1));   // only the tab bar changes the page
    }
    wasDown = down;
  }
  mapTrackLoop(now);
  tripsLoop();                                   // trip list: distance / time of the rows on screen
  gpsPageLoop();
  static uint32_t rateAt = 0, rateCount = 0;     // packets per second for the LINK page
  if (now - rateAt >= 1000) { rxRate = (rxCount - rateCount) * 1000.0f / (now - rateAt); rateCount = rxCount; rateAt = now; }
  histSample(now);                               // Ride charts: history of every chart value
  backlightUpdate();                             // theme for day / night, brightness, dim and off when idle
  static uint32_t tDraw = 0;
  if (now - tDraw >= 90 && !screenOff) { tDraw = now; drawAll(); }

  static uint32_t lastLog = 0;
  if (now - lastLog > 10000) {
    lastLog = now;
    Serial.printf("wifi %d link %d ecu %d rpm %.0f page %d heap %u\n", WiFi.status(), now - lastGood < STALE_MS, val.ecu, val.rpm, page, ESP.getFreeHeap());
  }
}
