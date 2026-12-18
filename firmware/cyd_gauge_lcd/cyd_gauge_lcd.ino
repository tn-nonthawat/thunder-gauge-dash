// CYD dash screen for Thunder Gauge, amber LCD style with five tabs: Ride / Sensors / Analysis / Map (map_track.h) / GPS (gps_page.h).
// Data: ESP-NOW from the gauge board (LINK_ESPNOW 1 in config.h, needs the gauge firmware with espnow_link.h):
// the gauge broadcasts the raw ECU table bytes after every reading and sends fault codes when asked, no Wi-Fi login.
// LINK_ESPNOW 0 = the older way: join the gauge's Wi-Fi and poll /api/live and /api/dtc.
// Either way the tables are decoded as the gauge page does (Thunder Gauge source/ecu_board.py).
// Touch: tap a tab at the bottom to open it (taps elsewhere don't change the page),
// the SETTINGS tab = a phone-style menu (screen, look, map, GPS, link, Wi-Fi, AI, system).
// BOOT button (panel tuning against the milky TN black): short press = next VCOM setting, hold 1 s = next
// backlight level. Both are saved and shown in the header for a few seconds.
#include <WiFi.h>
#include <HTTPClient.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "tg_link_packet.h"
#include "gauge_pair.h"     // GaugeCand: a gauge heard (pairing)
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
const int N_TABS = 5, TAB_W = SW / N_TABS;   // RIDE / SENSORS / ANALYSIS / MAP / SETTINGS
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
  float map = NAN, iat = NAN;               // intake pressure kPa / air temp C: bikes whose table has them (not the Wave 110i)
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
TglPow rxPow; volatile bool rxPowNew = false;
TglClr rxClr; volatile bool rxClrNew = false;    // the gauge's answer to "clear fault codes"
int clrState = 0;                                // clear pop-up: 0 closed, 1 asking, 2 waiting for the gauge, 3 answer shown
uint8_t clrRes = 0, clrMem = 0; uint32_t clrAt = 0;
const uint8_t CLR_NO_LINK = 9;                   // clrRes: the gauge never answered (screen side only)
TglPow gaugePow; uint32_t gaugePowAt = 0;        // the gauge's power settings and chip temperature (SETTINGS > GAUGE)
volatile uint32_t rxCount = 0; volatile int rxRssi = 0;   // LINK page: packets from our gauge, last signal
float rxRate = 0;                                         // packets per second
TglGps gpsInfo;                                  // last TGL_GPS packet (GPS tab, gps_page.h)
uint32_t gpsInfoAt = 0;                          // when it arrived (0 = never)
uint8_t gaugeMac[6]; volatile bool gaugeKnown = false; bool gaugePeer = false;
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
// PAIRING: the screen takes packets only from its own gauge, known by the hash of the gauge's Wi-Fi name (in every
// packet). Not paired yet: it listens to every Thunder gauge around; one alone for 2 s is paired with at once,
// two or more open the PAIR page to pick from. A gauge still on the factory name calls itself ThunderGauge-<the
// end of its MAC>, so two gauges never share a name. SETTINGS > GAUGE > PAIRED GAUGE: the PAIR page again.
const int PAGE_PAIR = 11;
uint32_t myGauge = 0;                            // the paired gauge's name hash, 0 = not paired (prefs "gname")
char myGaugeName[33] = "";                       // its Wi-Fi name as worked out from its MAC (prefs "gtxt")
GaugeCand gCand[4]; int gCandN = 0;
volatile uint32_t rxAll = 0;                    // link test (USB key P)              // gauges heard lately (onRecv adds, pairLoop drops old ones)
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  rxAll++;                                       // link test: every ESP-NOW frame heard
  if (len < (int)sizeof(TglHead)) return;
  const TglHead *h = (const TglHead *)data;
  if (h->magic != TGL_MAGIC || h->ver != TGL_VER) return;
  {                                              // every gauge around, for pairing
    uint32_t t = millis();
    portENTER_CRITICAL(&rxMux);
    int i = 0;
    while (i < gCandN && gCand[i].name != h->name) i++;
    if (i == gCandN && gCandN < 4) { gCandN++; gCand[i].first = t; }
    if (i < gCandN) { gCand[i].name = h->name; memcpy(gCand[i].mac, info->src_addr, 6); gCand[i].at = t; gCand[i].rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0; }
    portEXIT_CRITICAL(&rxMux);
  }
  if (!myGauge || h->name != myGauge) return;
  portENTER_CRITICAL(&rxMux);
  rxCount++;
  if (info->rx_ctrl) rxRssi = info->rx_ctrl->rssi;
  if (h->type == TGL_LIVE && len >= (int)sizeof(TglLive)) { memcpy(&rxLive, data, sizeof rxLive); rxLiveNew = true; }
  else if (h->type == TGL_DTC && len >= (int)sizeof(TglDtc)) { memcpy(&rxDtc, data, sizeof rxDtc); rxDtcNew = true; }
  else if (h->type == TGL_GPS && len >= (int)sizeof(TglGps)) { memcpy(&rxGps, data, sizeof rxGps); rxGpsNew = true; }
  else if (h->type == TGL_POW && len >= (int)sizeof(TglPow)) { memcpy(&rxPow, data, sizeof rxPow); rxPowNew = true; }
  else if (h->type == TGL_DTC_CLR_RES && len >= (int)sizeof(TglClr)) { memcpy(&rxClr, data, sizeof rxClr); rxClrNew = true; }
  if (!gaugeKnown || memcmp(gaugeMac, info->src_addr, 6)) { memcpy(gaugeMac, info->src_addr, 6); gaugeKnown = true; }   // it changes when the gauge's Wi-Fi goes on / off
  portEXIT_CRITICAL(&rxMux);
}
void espnowBegin() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  // the radio listens all the time: station mode's default modem sleep (WIFI_PS_MIN_MODEM) let only 0-4 of the
  // gauge's ~35 packets per 10 s through after the first minute or two (tested 2026-12-10)
  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);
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
    // tables 0x10/0x11/0x60/0x61: byte 7 = IAT (C + 40), byte 9 = MAP kPa (as the phone page; FF = no sensor)
    if (!ff(7) && d[7] >= 10 && d[7] <= 160) v.iat = (float)d[7] - 40;
    if (!w17 && !ff(9) && d[9] > 0 && d[9] <= 110) v.map = d[9];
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
  bool np = rxPowNew; if (np) { gaugePow = rxPow; gaugePowAt = millis(); rxPowNew = false; }
  nl = rxLiveNew; if (nl) { m = rxLive; rxLiveNew = false; }
  nd = rxDtcNew; if (nd) { dd = rxDtc; rxDtcNew = false; }
  TglClr cc; bool nc = rxClrNew; if (nc) { cc = rxClr; rxClrNew = false; }
  portEXIT_CRITICAL(&rxMux);
  if (nc && clrState == 2) { clrRes = cc.res; clrMem = cc.mem; clrState = 3; Serial.printf("clear codes: result %d\n", clrRes); }
  if (np) { static uint32_t lastLog = 0; if (millis() - lastLog > 10000) { lastLog = millis(); Serial.printf("gauge power: eco %d, bt auto %d, wifi %d min, %d C, %d MHz\n", gaugePow.eco, gaugePow.btAuto, gaugePow.apMin, gaugePow.tempC, gaugePow.cpuMhz); } }
  static uint8_t peerMac[6];
  uint8_t gm[6]; bool gk;
  portENTER_CRITICAL(&rxMux); gk = gaugeKnown; memcpy(gm, gaugeMac, 6); portEXIT_CRITICAL(&rxMux);
  if (gk && (!gaugePeer || memcmp(peerMac, gm, 6))) {   // answer the gauge directly (again, at its new address)
    if (gaugePeer) esp_now_del_peer(peerMac);
    esp_now_peer_info_t p = {};
    memcpy(p.peer_addr, gm, 6); p.channel = 0; p.ifidx = WIFI_IF_STA; p.encrypt = false;
    gaugePeer = esp_now_add_peer(&p) == ESP_OK;
    memcpy(peerMac, gm, 6);
    Serial.printf("gauge %02X:%02X:%02X:%02X:%02X:%02X\n", gm[0], gm[1], gm[2], gm[3], gm[4], gm[5]);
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
// SETTINGS > GAUGE: new power settings for the gauge (it answers with TGL_POW at once). Gauge settings only, never the ECU.
bool gaugePowKnown() { return gaugePowAt && millis() - gaugePowAt < 15000; }   // sent every 2 s; long enough for a USB screen dump (~13 s)
void gaugePowSend(uint8_t eco, uint8_t btAuto, uint8_t apMin) {
#if LINK_ESPNOW
  TglPow m = {};
  m.h = {TGL_MAGIC, TGL_VER, TGL_POW_SET, myGauge};
  m.eco = eco; m.btAuto = btAuto; m.apMin = apMin;
  esp_now_send(gaugePeer ? gaugeMac : BCAST, (const uint8_t *)&m, sizeof m);
  gaugePow.eco = eco; gaugePow.btAuto = btAuto; gaugePow.apMin = apMin;   // shown at once, the gauge's answer confirms
#endif
}
// ---- pairing (see onRecv)
#include <Preferences.h>
extern Preferences prefs;
// the gauge's Wi-Fi name from what it sends: ThunderGauge-<MAC end> (its station address, or the access point's,
// which is one more), the old factory name, else "GAUGE <MAC end>" (a name its owner chose)
void gaugeNameOf(const GaugeCand &c, char *out, size_t n) {
  const uint8_t *m = c.mac;
  for (int d = 0; d <= 1; d++) {
    snprintf(out, n, "ThunderGauge-%02X%02X%02X", m[3], m[4], (uint8_t)(m[5] - d));
    if (tglName(out) == c.name) return;
  }
  snprintf(out, n, "%s", GAUGE_SSID);
  if (tglName(out) == c.name) return;
  snprintf(out, n, "GAUGE %02X%02X%02X", m[3], m[4], m[5]);
}
void gaugePair(const GaugeCand &c) {
  myGauge = c.name;
  gaugeNameOf(c, myGaugeName, sizeof myGaugeName);
  prefs.putUInt("gname", myGauge); prefs.putString("gtxt", myGaugeName);
  portENTER_CRITICAL(&rxMux); gaugeKnown = false; portEXIT_CRITICAL(&rxMux);
  gaugePowAt = 0; lastGood = 0;
  Serial.printf("paired with %s (%08lX)\n", myGaugeName, (unsigned long)myGauge);
}
void pairLoad() {
  myGauge = prefs.getUInt("gname", 0);
  snprintf(myGaugeName, sizeof myGaugeName, "%s", prefs.getString("gtxt", "").c_str());
  Serial.printf("gauge: %s\n", myGauge ? myGaugeName : "not paired yet");
}
// the gauges heard in the last 5 s (a copy), newest list for the PAIR page
int gaugesNear(GaugeCand *out) {
  uint32_t t = millis();
  int n = 0;
  portENTER_CRITICAL(&rxMux);
  for (int i = 0; i < gCandN;) {
    // signed: a packet that came in just after t is not 49 days old
    if ((int32_t)(t - gCand[i].at) > 5000) { gCand[i] = gCand[--gCandN]; continue; }
    out[n++] = gCand[i++];
  }
  portEXIT_CRITICAL(&rxMux);
  return n;
}
void openPage(int p);
void pairLoop() {                                // from loop(): pair on its own when one gauge alone is around
  if (myGauge || demo) return;
  static uint32_t lastAt = 0, askedAt = 0;
  if (millis() - lastAt < 500) return;
  lastAt = millis();
  GaugeCand c[4];
  int n = gaugesNear(c);
  static uint32_t logAt = 0;
  if (millis() - logAt > 5000) {
    logAt = millis();
    Serial.printf("pairing: %d gauge(s) heard", n);
    for (int i = 0; i < n; i++) { char b[33]; gaugeNameOf(c[i], b, sizeof b); Serial.printf(", %s %d dBm", b, c[i].rssi); }
    Serial.println();
  }
  if (n == 1 && millis() - c[0].first >= 2000) gaugePair(c[0]);
  else if (n >= 2 && page != PAGE_PAIR && (!askedAt || millis() - askedAt > 60000)) { askedAt = millis(); openPage(PAGE_PAIR); }   // asks again a minute after being left
}
void fetchDtc() {
  dtc.at = millis();
  if (demo) { dtc.state = 2; dtc.nCur = dtc.nMem = 0; return; }
#if LINK_ESPNOW
  // ask the gauge; the answer (TglDtc) arrives in takeEspNow(), loop() gives up after 12 s
  TglHead h = {TGL_MAGIC, TGL_VER, TGL_DTC_REQ, myGauge};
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

// ------------------------------------------------------------------ CYD battery (IO35 divider)
float battV = 0;                                 // smoothed battery voltage, 0 = not read yet
int battPct = -1;                                // -1 = no battery seen (divider not wired / out of range)
// curve from Dragon Radar (dragon_radar_cyd.ino BAT_CURVE): measured on a real run, 9.1 h from 4.10 V to 3.43 V;
// 3.43 V taken as 5 %, 0 % at 3.35 V is a guess. TP4056 stops charging with the cell resting at ~4.10-4.15 V,
// so 4.10 V and up counts as 100 %.
static const float BAT_CURVE[][2] = {
  {4.10f, 100}, {4.05f, 95}, {3.99f, 90}, {3.89f, 80}, {3.79f, 70},
  {3.70f, 60},  {3.62f, 50}, {3.565f, 40}, {3.54f, 30}, {3.50f, 20},
  {3.45f, 10},  {3.43f, 5},  {3.35f, 0},
};
int battPctOf(float v) {
  const int n = sizeof(BAT_CURVE) / sizeof(BAT_CURVE[0]);
  if (v >= BAT_CURVE[0][0]) return 100;
  for (int i = 1; i < n; i++) {
    if (v >= BAT_CURVE[i][0]) {
      float t = (v - BAT_CURVE[i][0]) / (BAT_CURVE[i - 1][0] - BAT_CURVE[i][0]);
      return (int)(BAT_CURVE[i][1] + t * (BAT_CURVE[i - 1][1] - BAT_CURVE[i][1]) + 0.5f);
    }
  }
  return 0;
}
int battTest = -1;                               // USB tests (B): a made-up % to see the icon, -1 = off
// The sense pin follows the battery slowly: after power-on it climbs for a minute or more (seen on 2026-12-13; 1M / 1M
// with 100 nF should need 0.05 s, so the capacitor in this unit acts much larger). The climb is y(t) = Vf - A e^(-t/tau):
// tau is learned once at a cold start and kept, then Vf is worked out from two readings a few seconds apart.
float battRaw = 0, battTau = 0;                  // voltage at the divider now x 2; tau in s, 0 = not learned yet
extern Preferences prefs;
void battLoop(uint32_t now) {
  if (battTest >= 0) { battPct = battTest; battV = 3.3f + 0.9f * battTest / 100; return; }
#if BATT_SENSE
  const int N = 12;                              // 6 s of readings, one every 0.5 s
  static float y[N]; static uint32_t ts[N]; static uint32_t cnt = 0, at = 0, t0 = 0, stepAt = 0, saveAt = 0;
  static bool cold = false, ready = false;
  static float m[4] = {}, tauTry = 0; static int mk = 0, saved = -1;
  if (cnt && now - at < 500) return;
  at = now;
  uint32_t mv = 0;
  for (int i = 0; i < 32; i++) mv += analogReadMilliVolts(PIN_BATT);
  battRaw = mv / 32.0f / 1000.0f * BATT_DIV * BATT_CAL;
  if (!cnt) {                                    // first reading: low = the capacitor is empty, the power was really off
    t0 = now; cold = battRaw < 2.6f;
    battTau = prefs.getFloat("batTau", 0);
    if (!(battTau >= 0 && battTau <= 150)) battTau = 0;
    saved = prefs.getChar("batPct", -1);
    if (saved >= 0 && saved <= 100) battPct = saved; else saved = -1;   // shown until the first good value
    Serial.printf("batt start: %s, raw %.2fV, saved %d%%, tau %.1fs\n", cold ? "cold" : "warm", battRaw, saved, battTau);
  }
  y[cnt % N] = battRaw; ts[cnt % N] = now; cnt++;
  float t = (now - t0) / 1000.0f;
  if (cnt < N) return;
  float yn = 0, yo = 0, tn = 0, to = 0;          // mean of the newest 4 and of the oldest 4 readings
  for (int i = 0; i < 4; i++) {
    int a = (cnt - 1 - i) % N, b = (cnt - N + i) % N;
    yn += y[a] / 4; yo += y[b] / 4; tn += (ts[a] - t0) / 4000.0f; to += (ts[b] - t0) / 4000.0f;
  }
  // learn tau at a cold start: means at 10 s steps; the 4th one must land where the first 3 say
  if (cold && mk < 4 && t >= 8 + mk * 10) {
    m[mk++] = yn;
    float d1 = m[1] - m[0], d2 = m[2] - m[1];
    if (mk == 3 && d1 > 0.03f && d2 > 0.005f && d2 < d1 * 0.95f) {
      tauTry = 10.0f / logf(d1 / d2);
      if (battTau <= 0) battTau = tauTry;
    }
    if (mk == 4 && tauTry > 0) {
      bool ok = fabsf(m[2] + d2 * d2 / d1 - m[3]) < 0.04f && tauTry <= 150;
      Serial.printf("batt tau %.1fs (%.2f %.2f %.2f %.2f) %s\n", tauTry, m[0], m[1], m[2], m[3], ok ? "kept" : "not kept");
      if (ok) { battTau = tauTry; prefs.putFloat("batTau", battTau); }
    }
  }
  float rise = yn - yo, v = yn;
  if (battTau > 0.5f && fabsf(rise) > 0.004f) v += rise / (expf((tn - to) / battTau) - 1);
  v = constrain(v, yn - 0.6f, max(yn, 4.30f));
  bool good = !cold || battTau > 0 || rise < 0.01f || t > 90;        // still climbing and tau unknown: wait
  if (t < 60 && cold && cnt % 2 == 0) Serial.printf("batt t %.1f raw %.3f est %.3f tau %.1f\n", t, battRaw, v, battTau);
  if (!good) return;
  battV = battV <= 0 ? v : battV * 0.85f + v * 0.15f;
  // nothing wired: the pin floats near 0 V (reads ~0.6 V); above 4.5 V the divider is not what BATT_DIV says.
  // a flat cell (1.5 .. 3.35 V) still shows, as an empty red icon
  if (battV < 1.5f || battV > 4.5f) { battPct = -1; ready = false; return; }
  int p = battPctOf(battV);
  // the charger lifts the voltage at once, the charge comes slowly: up at most 1 % per 40 s (1 A into ~1000 mAh),
  // down 1 % per s. The first value after a real power-on is taken as it is (and follows freely for 30 s).
  static uint32_t readyAt = 0; static bool follow = false;
  if (!ready) { ready = true; readyAt = now; stepAt = now; follow = cold || battPct < 0; }
  if (battPct < 0 || (follow && now - readyAt < 30000)) { battPct = p; stepAt = now; }
  else if (p > battPct + 1) { if (now - stepAt >= 40000) { battPct++; stepAt = now; } }
  else if (p < battPct - 1) { if (now - stepAt >= 1000) { battPct--; stepAt = now; } }
  if (battPct != saved && now - saveAt >= 30000 && now - readyAt > 30000) { saved = battPct; saveAt = now; prefs.putChar("batPct", saved); }
#endif
}
// battery runtime test (BATT_RUNTEST): every minute the time since power-on and the battery volts are saved
// (Preferences "brun"), so the value from just before the battery ran flat survives. At the next power-on that
// run moves into a list of the last 3 runs (runs under 1 min are not kept), shown in the header for a while and
// printed on USB.
#if BATT_RUNTEST
Preferences runPrefs;
struct RunRec { uint32_t sec; uint16_t v0, v1; };    // seconds on, volts x 1000 at the start / at the last save
RunRec runLast[3] = {};
uint16_t runV0 = 0;
const uint32_t RUN_SHOW_MS = 15000;                  // the last run shown in the header after power-on
void runPrint() {
  for (int i = 0; i < 3; i++) if (runLast[i].sec)
    Serial.printf("batt run %d: %lu:%02lu:%02lu  %.2fV -> %.2fV\n", i + 1, (unsigned long)(runLast[i].sec / 3600),
                  (unsigned long)(runLast[i].sec / 60 % 60), (unsigned long)(runLast[i].sec % 60), runLast[i].v0 / 1000.0f, runLast[i].v1 / 1000.0f);
}
void runBegin() {
  runPrefs.begin("brun", false);
  runPrefs.getBytes("hist", runLast, sizeof runLast);
  RunRec cur = {};
  if (runPrefs.getBytes("cur", &cur, sizeof cur) == sizeof cur && cur.sec >= 60) {
    memmove(&runLast[1], &runLast[0], 2 * sizeof(RunRec));
    runLast[0] = cur;
    runPrefs.putBytes("hist", runLast, sizeof runLast);
  }
  runPrefs.remove("cur");
  runPrint();
}
void runLoop(uint32_t now) {
  static uint32_t at = 0;
  if (battPct < 0 || battTest >= 0) return;          // no battery seen, or the made-up test values
  uint16_t mv = (uint16_t)(battV * 1000);
  if (!runV0 && now > 6000) runV0 = mv;               // the start, once the first readings have settled
  if (now - at < 60000) return;
  at = now;
  RunRec r = {now / 1000, runV0 ? runV0 : mv, mv};
  runPrefs.putBytes("cur", &r, sizeof r);
}
// header, in place of the name: the last run for RUN_SHOW_MS after power-on, then this run's time and volts
void runHeader() {
  char a[24], b[24];
  uint32_t ms = millis();
  if (ms < RUN_SHOW_MS && runLast[0].sec) {
    uint32_t t = runLast[0].sec;
    snprintf(a, sizeof a, "LAST RUN %lu:%02lu:%02lu", (unsigned long)(t / 3600), (unsigned long)(t / 60 % 60), (unsigned long)(t % 60));
    snprintf(b, sizeof b, "%.2fV > %.2fV", runLast[0].v0 / 1000.0f, runLast[0].v1 / 1000.0f);
    txt(u8g2_font_helvB08_tr, TH->logoA, a, 41, 16, -1);
    txt(u8g2_font_helvB08_tr, TH->logoB, b, 41, 28, -1);
    return;
  }
  uint32_t t = ms / 1000;
  snprintf(a, sizeof a, "%lu:%02lu:%02lu", (unsigned long)(t / 3600), (unsigned long)(t / 60 % 60), (unsigned long)(t % 60));
  if (battPct >= 0) snprintf(b, sizeof b, "%.2fV", battV); else strcpy(b, "--V");
  txt(u8g2_font_helvB12_tr, TH->logoA, a, 41, 24, -1);
  txt(u8g2_font_helvB12_tr, TH->logoB, b, 41 + txtW(u8g2_font_helvB12_tr, "0:00:00") + 10, 24, -1);
}
#endif
// battery icon (no number): an outline filled to the level; theme colour, amber below 30 %, red at BATT_WARN_PCT
// and below; ends at x = right (nub included), skipped when it would reach left of minLeft
void drawBatt(int right, int minLeft) {
  int bx = right - 18;                           // body 16 x 10 (y 13..22, centre 17.5 = the logo's), nub 2 x 6
  if (battPct < 0 || bx < minLeft) return;
  uint16_t c = battPct <= BATT_WARN_PCT ? C_RED : battPct < 30 ? C_AMBER : C_SEG_LO;
  DRR(bx, 13, 16, 10, 2, c);
  FR(bx + 16, 15, 2, 6, c);
  if (battPct > 0) FR(bx + 2, 15, max(1, 12 * battPct / 100), 6, c);   // 0 % = empty outline
}

// ------------------------------------------------------------------ header and tabs
// state icons, 13 x 13, bit 12 = left column (drawn from the user's CONNECTED / DISCONNECTED sheet)
const uint16_t ICON_NO_GAUGE[13] = {0x001C, 0x083E, 0x0463, 0x0243, 0x0106, 0x008C, 0x0248, 0x0620, 0x0C10, 0x1848, 0x18C4, 0x0F82, 0x0700};   // broken link
const uint16_t ICON_NO_ECU[13]   = {0x1150, 0x0950, 0x05FC, 0x02FC, 0x1D7F, 0x06BC, 0x1F5F, 0x07AC, 0x1FD7, 0x07E8, 0x07F4, 0x0152, 0x0151};   // chip, struck out
const uint16_t ICON_ECU_OK[13]   = {0x0150, 0x0150, 0x07FC, 0x07FC, 0x1FFF, 0x07F4, 0x1EE7, 0x064C, 0x1F1F, 0x07BC, 0x07FC, 0x0150, 0x0150};   // chip with a tick
void drawIcon13(int x, int y, const uint16_t *rows, uint16_t c) {
  for (int r = 0; r < 13; r++)
    for (int b = 0; b < 13; b++)
      if (rows[r] >> (12 - b) & 1) G->drawPixel(x + b, y + r - OY, c);
}
const uint32_t BREATH_MS = 2000;                 // state icon "breathing": dim -> bright -> dim
void drawHeader() {
  FRR(6, 4, 28, 28, 7, TH->logo);
  tri(24, 8, 14, 21, 21, 21, C_WHITE);                 // lightning bolt
  tri(18, 30, 28, 17, 21, 17, C_WHITE);
  // "THUNDER GAUGE" with the app's orange -> amber gradient, letter by letter
#if BATT_RUNTEST
  runHeader();
  int x = SW - 60;                                      // the run text stops before the link icon
#else
  const char *name = "THUNDER GAUGE";
  G->setFont(u8g2_font_helvB12_tr);
  int x = 41, W = txtW(u8g2_font_helvB12_tr, name);
  for (const char *p = name; *p; p++) {
    char ch[2] = {*p, 0};
    G->setTextColor(lerp565(TH->logoA, TH->logoB, (float)(x - 41) / W));
    G->setCursor(x, 24 - OY);                          // caps y 13..24: centred on the logo (y 4..31)
    G->print(ch);
    x = G->getCursorX();
  }
#endif
  int nameEnd = x + 4;                                  // the battery icon stays right of the name
  // after a BOOT press: the panel setting just chosen, in place of the link state
  if (tuneShownAt && millis() - tuneShownAt < 3000) {   // 0 = never pressed (not at power-on)
    char t[28]; snprintf(t, sizeof t, "CONTRAST %d  %d%%", vcomIdx + 1, brightPct);
    txt(u8g2_font_helvB08_tr, C_SEG_LO, t, SW - 4, 22, 1);
    return;
  }
  // fault codes: a red badge in place of the link state (there are codes only while the ECU answers); tap = ANALYSIS
  if (dtc.state == 2 && dtc.nCur > 0) {
    char t[20];
    snprintf(t, sizeof t, dtc.nCur > 1 ? "! %d-%d +%d" : "! %d-%d", dtc.cur[0][0], dtc.cur[0][1], dtc.nCur - 1);
    int w = txtW(u8g2_font_helvB08_tr, t) + 12;
    FRR(SW - 6 - w, 8, w, 20, RADI(4), C_RED);
    txt(u8g2_font_helvB08_tr, C_WHITE, t, SW - 6 - w / 2, 22, 0);
    return;
  }
  // link state, right side: a 13 px icon (breathing) in front of the battery; SIM in demo mode
  bool link = millis() - lastGood < STALE_MS;
  const uint16_t *ic = nullptr; uint16_t col;
  if (demo) col = C_SEG_LO;
  else if (!LINK_ESPNOW && WiFi.status() != WL_CONNECTED) { ic = ICON_NO_GAUGE; col = C_DIM; }
  else if (!link) { ic = ICON_NO_GAUGE; col = C_RED; }      // the gauge is not heard
  else if (!val.ecu) { ic = ICON_NO_ECU; col = C_DIM; }      // gauge heard, the ECU does not answer
  else { ic = ICON_ECU_OK; col = C_GREEN; }
  int right = SW - 18;                             // no battery: a little in from the edge
  if (battPct >= 0) { drawBatt(SW - 6, nameEnd); right = SW - 24 - 6; }   // battery body starts at SW - 24
  float k = 0.5f - 0.5f * cosf(2 * PI * (millis() % BREATH_MS) / BREATH_MS);   // 0 .. 1 .. 0
  uint16_t c = lerp565(C_BG, col, 0.55f + 0.45f * k);
  if (ic) drawIcon13(right - 13, 11, ic, c);                // rows 11..23: centre 17, the logo's
  else txt(u8g2_font_helvB08_tr, c, "SIM", right, 22, 1);
}
int tabOf(int p);                                // settings_page.h
void drawTabs() {
  // amber like the rest of the screen: open tab filled, the others framed
  const char *T[N_TABS] = {"RIDE", "SENSORS", "ANALYSIS", "MAP", "SETTINGS"};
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
    bool on = i == tabOf(page);                  // pages opened from SETTINGS or MAP keep their tab lit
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
// 14 cards (page 1 = 8, page 2 = 6: swipe sideways, or tap the SENSORS tab again), at first one per sensor in order
// of importance. Tap a card = the next sensor no other card shows, then empty, then round again; with every sensor
// shown, a tap empties the card and the next tap brings its sensor back. Saved as Preferences "panel" / "sens2".
enum { S_TPS, S_ECT, S_INJ, S_IGT, S_O2, S_FIDLE, S_RPM, S_BATT, S_TRIM, S_SPEED, S_MAP, S_IAT, S_LOOP, S_PUMP, N_SENS };   // saved numbers: add new ones at the end
const uint8_t S_EMPTY = 255;                     // an empty card
const int N_SLOTS = N_SENS;
uint8_t sensSlot[N_SLOTS] = {S_RPM, S_SPEED, S_ECT, S_BATT, S_TPS, S_O2, S_LOOP, S_PUMP,     // by importance
                             S_TRIM, S_INJ, S_IGT, S_MAP, S_IAT, S_FIDLE};
int sensPage = 0;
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
    case S_MAP: {  // "-" on the Wave 110i: its ECU sends no MAP
      bool m = on && !isnan(val.map);
      if (m) snprintf(b, sizeof b, "%3d", (int)lroundf(val.map)); else strcpy(b, "  -");
      bigCard(col, row, "MAP", b, m ? C_AMBER : C_OFF, nullptr, "kPa", false);
      break;
    }
    case S_IAT: {
      bool a = on && !isnan(val.iat);
      if (a) snprintf(b, sizeof b, "%3d", (int)lroundf(val.iat)); else strcpy(b, "  -");
      bigCard(col, row, "IAT", b, a ? C_AMBER : C_OFF, nullptr, "", true);
      break;
    }
    case S_LOOP: {  // injection mode, as on ANALYSIS
      card(CX2[col], CY2[row], CW2, CH2, "INJ MODE");
      const char *w = !on ? "-" : val.cut ? "CUT" : val.openLoop ? "OPEN" : "CLOSED";
      uint16_t c = !on ? C_OFF : val.cut ? C_RED : val.openLoop ? C_SEG_HI : C_GREEN;
      txt(u8g2_font_helvB18_tr, c, w, CX2[col] + CW2 / 2, CY2[row] + 50, 0);
      break;
    }
    case S_PUMP:
      card(CX2[col], CY2[row], CW2, CH2, "FUEL PUMP");
      txt(u8g2_font_helvB18_tr, !on ? C_OFF : val.pump ? C_GREEN : C_DIM, !on ? "-" : val.pump ? "ON" : "OFF", CX2[col] + CW2 / 2, CY2[row] + 50, 0);
      break;
  }
}
void pageSensors() {
  for (int i = 0; i < N_CARDS && sensPage * N_CARDS + i < N_SLOTS; i++) {
    int id = sensSlot[sensPage * N_CARDS + i];
    if (id < N_SENS) { drawSensor(id, i % 2, i / 2); continue; }
    DRR(CX2[i % 2], CY2[i / 2], CW2, CH2, RADI(6), TH->pillOff);   // empty: a faint outline, tap to fill it
  }
  for (int k = 0; k < 2; k++) FR(SW / 2 - 13 + k * 14, 288, 12, 3, k == sensPage ? C_AMBER : C_BORD);   // page marks
}
// tap on the Sensors page: which card (0-7), or -1
int sensorCardHit(int x, int y) {
  for (int i = 0; i < N_CARDS && sensPage * N_CARDS + i < N_SLOTS; i++) {
    int cx = CX2[i % 2], cy = CY2[i / 2];
    if (x >= cx && x < cx + CW2 && y >= cy && y < cy + CH2) return i;
  }
  return -1;
}
const uint8_t S_ORDER[N_SENS + 1] = {S_RPM, S_SPEED, S_ECT, S_BATT, S_TPS, S_O2, S_LOOP, S_PUMP, S_TRIM, S_INJ, S_IGT,
                                     S_MAP, S_IAT, S_FIDLE, S_EMPTY};   // the order a tap goes through
void sensorTap(int slot) {
  int at = 0;
  while (at < N_SENS && S_ORDER[at] != sensSlot[slot]) at++;   // an empty card sits at the end of the list
  for (int n = 1; n <= N_SENS + 1; n++) {
    uint8_t id = S_ORDER[(at + n) % (N_SENS + 1)];
    bool used = false;
    for (int i = 0; i < N_SLOTS; i++) if (i != slot && sensSlot[i] == id && id != S_EMPTY) used = true;
    if (!used) { sensSlot[slot] = id; break; }
  }
  prefs.putBytes("sens2", sensSlot, sizeof sensSlot);
}
void sensorLoad() {
  uint8_t t[N_SLOTS];
  if (prefs.getBytes("sens2", t, sizeof t) != sizeof t) return;   // none yet: one card per sensor by importance
  bool seen[N_SENS] = {};
  for (int i = 0; i < N_SLOTS; i++) {
    if (t[i] != S_EMPTY && (t[i] >= N_SENS || seen[t[i]])) return;
    if (t[i] != S_EMPTY) seen[t[i]] = true;
  }
  memcpy(sensSlot, t, sizeof t);
}

// ------------------------------------------------------------------ tab 3: analysis
void pill(int x, int y, int w, const char *t, bool on, uint16_t c, uint16_t tc) {
  FRR(x, y, w, 20, 10, on ? c : TH->pillOff);
  txt(u8g2_font_helvB08_tr, on ? tc : TH->pillTxt, t, x + w / 2, y + 14, 0);
}
const int AI_BX = 122, AI_BY = 226, AI_BW = 114, AI_BH = 62;   // ASK AI: the right half of the DTC row (ai_dash.h)
bool aiMoving();
bool aiKeySaved();                                // a Gemini key is saved: only then the ASK AI buttons show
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
  // fault codes (left half) and the AI mechanic (right half); with no AI key the codes take the whole row
  const bool wide = !aiKeySaved();
  const int DW = wide ? 232 : 114, DC = 4 + DW / 2;     // box width, its centre
  DRR(4, 226, DW, 62, 6, C_BORD);
  txt(u8g2_font_helvB10_tr, C_TITLE, "DTC CODE", 11, 244, -1);
  if (on && dtc.state == 2 && dtc.nCur + dtc.nMem > 0) txt(u8g2_font_helvB08_tr, C_AMBER, wide ? "TAP TO CLEAR" : "CLEAR", 4 + DW - 6, 243, 1);   // tap the box to clear
  if (aiKeySaved()) {                        // no key: no ASK AI box
    bool can = !aiMoving();                    // the chat is for when the bike stands
    DRR(AI_BX, AI_BY, AI_BW, AI_BH, 6, can ? C_AMBER : C_BORD);
    txt(u8g2_font_helvB10_tr, C_TITLE, "AI MECHANIC", AI_BX + 8, AI_BY + 18, -1);
    txt(u8g2_font_helvB18_tr, can ? C_AMBER : C_OFF, "ASK AI", AI_BX + AI_BW / 2, AI_BY + 51, 0);
  }
  if (dtc.state == 2) {
    snprintf(b, sizeof b, "MEM %d", dtc.nMem);
    txt(u8g2_font_helvB08_tr, dtc.nMem ? C_SEG_HI : C_DIM, b, DC, 283, 0);   // stored codes under the current ones (the title row is full)
    if (!dtc.nCur) txt(u8g2_font_helvB18_tr, C_GREEN, "NONE", DC, 268, 0);
    else {
      char line[48] = "";
      int shown = min(dtc.nCur, wide ? 5 : 2);
      for (int i = 0; i < shown; i++) {
        char one[10]; snprintf(one, sizeof one, "%s%d-%d", i ? " " : "", dtc.cur[i][0], dtc.cur[i][1]);
        strncat(line, one, sizeof line - strlen(line) - 1);
      }
      if (dtc.nCur > shown) { char more[8]; snprintf(more, sizeof more, " +%d", dtc.nCur - shown); strncat(line, more, sizeof line - strlen(line) - 1); }
      txt(u8g2_font_helvB12_tr, C_RED, line, DC, 266, 0);
    }
  } else {
    const char *w = dtc.state == 1 ? "READING..." : dtc.state == 3 ? "NO ANSWER" : on ? "TAP TAB" : "-";
    txt(u8g2_font_helvB12_tr, C_DIM, w, DC, 274, 0);
  }
}

// ------------------------------------------------------------------ tab 4: map (+ track log)
#include "map_track.h"
#include "trips.h"        // TRIPS: saved rides as a list, replay on the map (button on the MAP tab)
#include "gps_page.h"     // SETTINGS > GPS: GPS details
#include "sim_gps.h"      // SIMULATION: drive along the map's roads, made-up satellites
#include "link_page.h"    // LINK page: tap the link state in the header
#include "settings_page.h"  // tab 5: SETTINGS menu and its sub-pages
#include "pair_page.h"      // PAIR: pick the gauge this screen listens to
#include "trip_stats.h"     // STATS: the replayed ride's numbers (tap the REPLAY box)

// ------------------------------------------------------------------ frame
bool dtcPopUp();                                  // a new fault code while standing: the pop-up over the page (below)
void dtcPopPaint();
void clrPaint();                                  // clear fault codes: the pop-up (below)
bool dumpFrame = false;                          // USB tests: the next frame also goes out over Serial (D)
void drawAll() {
  if (dumpFrame) { Serial.print("\nDUMP\n"); Serial.flush(); }
  for (int b = 0; b < SH / BAND; b++) {
    OY = b * BAND;
    cv->moveTo(0, OY);
    cv->fillScreen(C_BG);
    if (page == 0) pageRide(); else if (page == 1) pageSensors(); else if (page == 2) pageAnalysis(); else if (page == 3) pageMap(); else if (page == PAGE_GPS) pageGps(); else if (page == PAGE_LINK) pageLink(); else if (page == PAGE_CAL) pageCal(); else if (page == PAGE_TRIPS) pageTrips(); else if (page == PAGE_STATS) pageStats(); else if (page == PAGE_PAIR) pagePair(); else pageSettings();
    if (clrState) clrPaint(); else if (dtcPopUp()) dtcPopPaint();
    bool bigMap = page == 3 && mapBig;               // the full-screen map: no logo bar, no tabs
    if (!bigMap && OY < HEAD_H) { FR(0, 0, SW, HEAD_H, C_BG); drawHeader(); }   // map trail lines may reach under the header
    if (!bigMap && OY + BAND > TAB_Y) { FR(0, TAB_Y, SW, SH - TAB_Y, C_BG); drawTabs(); }
    if (dumpFrame) Serial.write((const uint8_t *)cv->getFramebuffer(), SW * BAND * 2);
    cv->flush();
  }
  if (dumpFrame) { Serial.flush(); dumpFrame = false; }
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

#include "ai_dash.h"   // AI mechanic: ASK AI on ANALYSIS

// ------------------------------------------------------------------ fault code pop-up
// Shown once for each new set of current codes, only while the bike stands (not over the gauge while riding).
// OK = seen; ASK AI = seen, the chat opens with the question typed in. The meanings are the usual Honda PGM-FI main codes.
uint32_t dtcAck = 0;                              // the codes already seen (0 = none)
bool dtcTest = false;                             // USB tests (F): made-up codes, no gauge needed
const int DP_X = 12, DP_Y = 64, DP_W = 216, DP_H = 176;
uint32_t dtcSig() { uint32_t h = 7; for (int i = 0; i < min(dtc.nCur, 6); i++) h = h * 131 + dtc.cur[i][0] * 256 + dtc.cur[i][1] + 1; return h; }
bool dtcPopUp() { return dtc.state == 2 && dtc.nCur > 0 && dtcSig() != dtcAck && !aiMoving() && page != PAGE_SET && page != PAGE_CAL && !replayOn; }
const char *dtcName(int main) {
  switch (main) {
    case 1: return "MAP SENSOR";
    case 7: return "ENGINE TEMP SENSOR";
    case 8: return "THROTTLE SENSOR";
    case 9: return "INTAKE AIR TEMP SENSOR";
    case 11: return "SPEED SENSOR";
    case 12: return "FUEL INJECTOR";
    case 21: return "O2 SENSOR";
    case 23: return "O2 SENSOR HEATER";
    case 29: return "IDLE AIR CONTROL";
    case 33: return "ECU MEMORY";
    case 52: return "CRANK SENSOR";
    case 54: return "BANK ANGLE SENSOR";
  }
  return aiKeySaved() ? "ASK AI FOR THE MEANING" : "SEE THE SERVICE MANUAL";
}
const AiBox DTC_OK = {DP_X + 10, DP_Y + DP_H - 46, 80, 36};
const AiBox DTC_ASK = {DP_X + 96, DP_Y + DP_H - 46, DP_W - 106, 36};
const AiBox DTC_OK_W = {DP_X + 10, DP_Y + DP_H - 46, DP_W - 20, 36};   // OK alone, with no AI key
void dtcPopPaint() {
  FR(DP_X - 4, DP_Y - 4, DP_W + 8, DP_H + 8, C_BG);
  card(DP_X, DP_Y, DP_W, DP_H, nullptr);
  if (cardStyle == 3) bevelBox(DP_X, DP_Y, DP_W, DP_H, 8, C_RED, 0, false); else DRR(DP_X, DP_Y, DP_W, DP_H, RADI(6), C_RED);
  txt(u8g2_font_helvB10_tr, C_RED, "ECU FAULT CODE", SW / 2, DP_Y + 26, 0);
  char b[32] = "";
  for (int i = 0; i < min(dtc.nCur, 2); i++) { char one[10]; snprintf(one, sizeof one, "%s%d-%d", i ? "  " : "", dtc.cur[i][0], dtc.cur[i][1]); strncat(b, one, sizeof b - strlen(b) - 1); }
  txt(u8g2_font_helvB18_tr, C_RED, b, SW / 2, DP_Y + 66, 0);
  txt(u8g2_font_helvB08_tr, C_SCALE, dtcName(dtc.cur[0][0]), SW / 2, DP_Y + 90, 0);
  if (dtc.nCur > 2) { snprintf(b, sizeof b, "+%d MORE ON ANALYSIS", dtc.nCur - 2); txt(u8g2_font_helvB08_tr, C_DIM, b, SW / 2, DP_Y + 108, 0); }
  if (aiKeySaved()) { aiButton(DTC_OK, "OK", CH_EDGE, C_TITLE); aiButton(DTC_ASK, "ASK AI", CH_OR, CH_OR); }
  else aiButton(DTC_OK_W, "OK", CH_EDGE, C_TITLE);
}
void dtcPopTap(int x, int y) {
  if (!aiKeySaved()) { if (aiIn(DTC_OK_W, x, y)) dtcAck = dtcSig(); return; }
  if (aiIn(DTC_OK, x, y)) dtcAck = dtcSig();
  else if (aiIn(DTC_ASK, x, y)) {
    dtcAck = dtcSig();
    aiDraft = "รหัส";
    for (int i = 0; i < min(dtc.nCur, 3); i++) aiDraft += " " + String(dtc.cur[i][0]) + "-" + String(dtc.cur[i][1]);
    aiDraft += " คืออะไร ขี่ต่อได้ไหม";
    aiOpen();
  }
}
// ------------------------------------------------------------------ clear fault codes
// Tap the DTC CODE box on ANALYSIS (codes shown, bike standing). Asks first; the gauge clears only with the engine
// stopped (rpm 0 in a fresh reading, its own check) and answers TglClr, then sends the codes again.
const AiBox CLR_NO = {DP_X + 10, DP_Y + DP_H - 46, 92, 36};
const AiBox CLR_YES = {DP_X + 108, DP_Y + DP_H - 46, DP_W - 118, 36};
const AiBox CLR_OK = {DP_X + 10, DP_Y + DP_H - 46, DP_W - 20, 36};
bool dtcBoxHit(int x, int y) { return page == 2 && x >= 4 && x < (aiKeySaved() ? 118 : 236) && y >= 226 && y < 288; }   // the whole row with no AI key
void clrOpen() {
  if (demo || !val.ecu || dtc.state != 2 || dtc.nCur + dtc.nMem == 0 || aiMoving()) return;   // nothing to clear here
  clrState = 1;
}
void clrSend() {
  clrAt = millis();
  if (val.rpm > 0) { clrRes = TGL_CLR_ENGINE_ON; clrState = 3; return; }   // the gauge checks it too
#if LINK_ESPNOW
  TglHead h = {TGL_MAGIC, TGL_VER, TGL_DTC_CLR, myGauge};
  if (esp_now_send(gaugePeer ? gaugeMac : BCAST, (const uint8_t *)&h, sizeof h) == ESP_OK) { clrState = 2; Serial.println("clear codes: asked the gauge"); }
  else { clrRes = CLR_NO_LINK; clrState = 3; }
#else
  clrState = 2; drawAll();
  HTTPClient http; WiFiClient client;
  http.setTimeout(20000);
  String js;
  if (http.begin(client, "http://" GAUGE_HOST "/api/dtc/clear") && http.POST("") == 200) js = http.getString();
  http.end();
  clrRes = js.indexOf("\"ok\":true") >= 0 ? TGL_CLR_OK : js.indexOf("ดับเครื่อง") >= 0 ? TGL_CLR_ENGINE_ON : js.length() ? TGL_CLR_REFUSED : CLR_NO_LINK;
  clrMem = 0; clrState = 3;
  fetchDtc();
#endif
}
void clrPaint() {
  FR(DP_X - 4, DP_Y - 4, DP_W + 8, DP_H + 8, C_BG);
  card(DP_X, DP_Y, DP_W, DP_H, nullptr);
  bool good = clrState == 3 && clrRes == TGL_CLR_OK, bad = clrState == 3 && !good;
  uint16_t ec = good ? C_GREEN : bad ? C_RED : C_AMBER;
  if (cardStyle == 3) bevelBox(DP_X, DP_Y, DP_W, DP_H, 8, ec, 0, false); else DRR(DP_X, DP_Y, DP_W, DP_H, RADI(6), ec);
  const int cx = SW / 2;
  if (clrState == 1) {
    txt(u8g2_font_helvB12_tr, C_AMBER, "CLEAR FAULT CODES?", cx, DP_Y + 30, 0);
    txt(u8g2_font_helvB10_tr, C_TITLE, "ENGINE OFF, KEY ON", cx, DP_Y + 62, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, "A CODE COMES BACK IF", cx, DP_Y + 88, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, "THE FAULT IS STILL THERE", cx, DP_Y + 104, 0);
    aiButton(CLR_NO, "CANCEL", CH_EDGE, C_TITLE);
    aiButton(CLR_YES, "CLEAR", CH_OR, CH_OR);
  } else if (clrState == 2) {
    txt(u8g2_font_helvB12_tr, C_AMBER, "CLEARING...", cx, DP_Y + 70, 0);
    txt(u8g2_font_helvB08_tr, C_DIM, "KEEP THE KEY ON", cx, DP_Y + 100, 0);
  } else {
    txt(u8g2_font_helvB12_tr, ec, good ? "CODES CLEARED" : "NOT CLEARED", cx, DP_Y + 34, 0);
    char b[32];
    const char *why = good ? "THE CODE LIST IS READ AGAIN" : clrRes == TGL_CLR_ENGINE_ON ? "STOP THE ENGINE FIRST" :
                      clrRes == TGL_CLR_NO_ECU ? "THE ECU DID NOT ANSWER" : clrRes == TGL_CLR_NO_RPM ? "NO FRESH ECU READING, TRY AGAIN" :
                      clrRes == TGL_CLR_SIM ? "THE GAUGE IS IN SIMULATION" : clrRes == CLR_NO_LINK ? "NO ANSWER FROM THE GAUGE" : nullptr;
    if (!why) { snprintf(b, sizeof b, "THE ECU REFUSED (MEMORY %d)", clrMem); why = b; }
    txt(u8g2_font_helvB08_tr, C_TITLE, why, cx, DP_Y + 74, 0);
    aiButton(CLR_OK, "OK", CH_EDGE, C_TITLE);
  }
}
void clrTap(int x, int y) {
  if (clrState == 1) { if (aiIn(CLR_NO, x, y)) clrState = 0; else if (aiIn(CLR_YES, x, y)) clrSend(); }
  else if (clrState == 3 && aiIn(CLR_OK, x, y)) clrState = 0;
}
void openPage(int p) {
  if (replayOn) replayStop();                    // a tab ends the replay
  if (p == 1 && page == 1) sensPage ^= 1;        // the SENSORS tab again: the other card page
  page = p;
  mapBig = false;
  if (p == PAGE_SET) { setSub = -1; setScroll = 0; aiPrefsPeek(); }   // the SETTINGS tab always opens on its menu, at the top
  if (page == 2 && val.ecu && (dtc.state != 2 || millis() - dtc.at > 30000)) fetchDtc();
}

// ------------------------------------------------------------------ main
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOOT, INPUT_PULLUP);
#if BATT_SENSE
  analogSetPinAttenuation(PIN_BATT, ADC_11db);         // 0 .. ~3.1 V at the pin (4.2 V battery / 2 = 2.1 V)
#endif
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
  pairLoad();                                          // which gauge this screen listens to
  chartLoad();                                         // which two values the Ride charts show
  rideSelLoad();                                       // which values the Ride cards show
  aiPrefsPeek();                                       // a Gemini key saved? (no key = no ASK AI buttons)
  lastActive = millis();
  recOn = prefs.getBool("rec", false);                 // REC switch as it was at power-off
  sensorLoad();                                        // what each card on the Sensors tab shows
  gpsPosShown = prefs.getBool("gpspos", true);         // GPS tab: LAT / LON shown or hidden
#if BATT_RUNTEST
  runBegin();                                          // battery runtime test: keep the last run
#endif
  splash(0.15);                                        // power-on logo
  applyTune();                                         // backlight on
  mapBegin();                                          // SD card + map buffer (77 KB), before Wi-Fi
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

bool tDrawNow = false;                           // draw at once (a list being dragged)
uint32_t tDraw = 0;                              // when the last frame was drawn
const uint32_t DTC_IDLE_MS = 120000;             // fault codes on other tabs: every 2 min while standing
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
#if LINK_ESPNOW
  pairLoop();
#endif
  aiMoveTrack();                                 // ASK AI / Wi-Fi pages: locked only while really moving
  if (demo) { demoValues(); takeEspNow(); }
#if LINK_ESPNOW
  else if (takeEspNow()) { lastGood = now; decode(); }
  else if (now - lastGood > STALE_MS) { live = Live(); decode(); }
  if (!demo && dtc.state == 1 && now - dtc.at > 12000) dtc.state = 3;   // the gauge never answered
  if (clrState == 2 && now - clrAt > 25000) { clrRes = CLR_NO_LINK; clrState = 3; }   // 3 memories x up to 5 s, plus a wake-up
#else
  else if (demo) {}
  else if (now - lastPoll >= POLL_MS) {
    lastPoll = now;
    if (WiFi.status() == WL_CONNECTED && fetchLive()) { lastGood = now; decode(); }
    else if (now - lastGood > STALE_MS) { live = Live(); decode(); }
  }
#endif
  // fault codes: once when the ECU starts answering (as the gauge page), then every DTC_EVERY_MS on the Analysis tab
  if (dtcTest) {}
  else if (!demo && val.ecu && !ecuPrev) fetchDtc();
  else if (!demo && val.ecu && page == 2 && now - dtc.at > DTC_EVERY_MS) fetchDtc();
  else if (!demo && val.ecu && !aiMoving() && now - dtc.at > DTC_IDLE_MS) fetchDtc();   // the header badge on every page
  if (!val.ecu && !demo && !dtcTest && dtc.state == 2 && now - lastGood > 10000) dtc = Dtc();
  if (dtc.state == 2 && !dtc.nCur) dtcAck = 0;   // codes gone: the same code coming back is shown again
  ecuPrev = val.ecu;

  // touch: tap a tab = open it, a Sensors card = next sensor, REC chip on the map = recording on/off, drag = scroll a list
  static bool wasDown = false, held = false;
  static uint32_t tTouch = 0, downAt = 0;
  static int tx = 0, ty = 0, tRawX = 0, tRawY = 0;
  if (now - tTouch >= 30) {
    tTouch = now;
    int x, y;
    bool down = aiTouch(x, y);                   // the panel, or a tap sent over USB (tests)
    static bool wakeTap = false;
    if (down) lastActive = now;
    if (down && !wasDown) { downAt = now; held = false; wakeTap = screenOff; if (screenOff) backlightUpdate(true); }   // a touch on a dark screen only wakes it
    // the tap is where the touch last was before lifting: a stylus' first sample, while the pressure builds, is off
    if (down) { tx = x; ty = y; tRawX = touchRawX; tRawY = touchRawY; }
    static int dragY = -1, dragFrom = 0;
    static bool dragged = false;
    bool setList = page == PAGE_SET;               // the SETTINGS menu and its sub-pages drag like the trip list
    bool stList = page == PAGE_STATS;              // and the STATS list
    if (down && !wasDown) { dragY = y; dragFrom = setList ? setScroll : stList ? stScroll : tripScroll; dragged = false; }
    static int swX = 0, swY = 0;                   // SENSORS: a sideways swipe turns the card page
    if (down && now - downAt < 80) { swX = x; swY = y; }
    if (down && page == 1 && abs(x - swX) > 30) dragged = true;   // no card tap at the end of a swipe
    if (!down && wasDown && page == 1 && dragged && abs(tx - swX) > 60 && abs(ty - swY) < 60) { sensPage ^= 1; tDrawNow = true; }
    // the first ~80 ms of a touch are not trusted (the panel's first samples are off while the pressure builds);
    // a drag needs 12 px and a list longer than the card, else the touch stays a tap (open the ride)
    if (down && !dragged && now - downAt < 80) { dragY = y; dragFrom = setList ? setScroll : stList ? stScroll : tripScroll; }
    if (down && page == PAGE_TRIPS && tripDelAsk < 0 && dragY >= TRIP_ROW_Y && dragY < TRIP_LIST_END && tripScrollMax() > 0) {
      if (abs(y - dragY) > 12) dragged = true;
      if (dragged) { int s = constrain(dragFrom - (y - dragY), 0, tripScrollMax()); if (s != tripScroll) { tripScroll = s; tDrawNow = true; } }
    }
    if (down && stList && statsScrollMax() > 0 && dragY >= UI_LIST_Y && dragY < UI_LIST_Y1) {
      if (abs(y - dragY) > 12) dragged = true;
      if (dragged) { int s = constrain(dragFrom - (y - dragY), 0, statsScrollMax()); if (s != stScroll) { stScroll = s; tDrawNow = true; } }
    }
    if (down && setList && setScrollMax() > 0 && dragY >= setListY0() && dragY < UI_LIST_Y1) {
      if (abs(y - dragY) > 12) dragged = true;
      if (dragged) { int s = constrain(dragFrom - (y - dragY), 0, setScrollMax()); if (s != setScroll) { setScroll = s; tDrawNow = true; } }
    }
    if (!down && wasDown && !held && !wakeTap && !dragged && now - downAt < 600) {
      if (clrState) clrTap(tx, ty);                 // clear fault codes: CANCEL / CLEAR / OK
      else if (dtcPopUp()) dtcPopTap(tx, ty);       // a new fault code: OK / ASK AI
      else if (page == 3 && mapBig && replayOn) tripsTap(tx, ty);   // full-screen replay: the strip, else back
      else if (page == 3 && mapBig && !replayOn) { mapBig = false; mapLoaded = false; }   // full-screen map: any tap = back
      else if (page == PAGE_CAL) calTap(tRawX, tRawY);     // touch calibration: the two crosses
      else if (settingsTap(tx, ty)) {}                // a row on the SETTINGS page
      else if (pairTap(tx, ty)) {}                    // PAIR: tap a gauge
      else if (statsTap(tx, ty)) {}                   // STATS: back to the replay
      else if (linkTapHit(tx, ty)) openPage(dtc.state == 2 && dtc.nCur ? 2 : PAGE_LINK);   // link state (or the fault badge) in the header
      else if (tripsTap(tx, ty)) {}                  // TRIPS button, the trip list, the replay controls
      else if (recChipHit(tx, ty)) recToggle();  // REC chip on the map
      else if (zoomHit(tx, ty)) mapZoomNext();   // scale bar on the map: zoom 13 / 14 / 15
      else if (gpsPosHit(tx, ty)) { gpsPosShown = !gpsPosShown; prefs.putBool("gpspos", gpsPosShown); }   // GPS: LAT / LON
      else if (dtcBoxHit(tx, ty)) clrOpen();         // ANALYSIS: DTC CODE box = clear the codes (asks first)
      else if (aiBtnHit(tx, ty)) aiOpen();           // ANALYSIS: ASK AI
      else if (mapAreaHit(tx, ty)) { mapBig = true; mapLoaded = false; }   // MAP: the map over the whole screen
      else if (chartTap(tx, ty)) {}                  // Ride chart: left half = line A, right half = line B
      else if (rideTap(tx, ty)) {}                   // Ride: a value card = the next value
      else if (page == 1 && sensorCardHit(tx, ty) >= 0) sensorTap(sensPage * N_CARDS + sensorCardHit(tx, ty));   // card: the next sensor not shown, or empty
      else if (ty >= TAB_Y - 6) openPage(constrain(tx / TAB_W, 0, N_TABS - 1));   // only the tab bar changes the page
    }
    wasDown = down;
  }
  int key = aiSerial();                          // USB tests: A = open the AI chat, D = screen dump
  if (key == 'A' && !aiMoving()) aiOpen();
  else if (key == 'D') dumpFrame = true;
  else if (key == 'B') {                         // USB tests: made-up battery 75 / 25 / 10 / 0 / 100 %, then off
    static const int8_t T[] = {75, 25, 10, 0, 100, -1};
    static int i = -1; i = (i + 1) % 6; battTest = T[i];
    if (battTest < 0) { battPct = -1; battV = 0; }   // back to the real reading
    Serial.printf("batt test: %d%%\n", battTest);
  }
  else if (key == 'P') {                         // USB tests: the gauges heard (pairing)
    uint32_t t = millis();
    portENTER_CRITICAL(&rxMux); int rawN = gCandN; GaugeCand r0 = gCand[0]; portEXIT_CRITICAL(&rxMux);
    GaugeCand c[4]; int n = gaugesNear(c);
    uint8_t ch = 0; wifi_second_chan_t sc; esp_wifi_get_channel(&ch, &sc);
    wifi_ps_type_t ps = WIFI_PS_NONE; esp_wifi_get_ps(&ps);
    static uint32_t lastAll = 0; uint32_t all = rxAll;
    Serial.printf("pair test: raw %d (first %08lX, %ld ms ago), near %d, paired %08lX | ch %u ps %d mode %d st %d frames +%lu heap %u\n", rawN, (unsigned long)r0.name, (long)(t - r0.at), n, (unsigned long)myGauge,
                  ch, (int)ps, (int)WiFi.getMode(), (int)WiFi.status(), (unsigned long)(all - lastAll), ESP.getFreeHeap());
    lastAll = all;
    Serial.printf("  gps: fix %d, %.1f km/h, hdop %.2f, moving %d\n", (int)val.fix, val.speed, gpsInfo.hdop100 / 100.0f, (int)aiMoving());
  }
  else if (key == 'F') {                         // USB tests: made-up fault codes on / off
    dtcTest = !dtcTest; dtc = Dtc(); dtcAck = 0;
    if (dtcTest) { dtc.state = 2; dtc.nCur = 3; dtc.nMem = 2; dtc.cur[0][0] = 7; dtc.cur[0][1] = 1; dtc.cur[1][0] = 12; dtc.cur[1][1] = 1; dtc.cur[2][0] = 21; dtc.cur[2][1] = 1; dtc.at = now; }
  }
  frameDue = (now - tDraw >= 90 || (tDrawNow && now - tDraw >= 40)) && !screenOff;   // a frame goes out this loop
  mapTrackLoop(now);
  tripsLoop();                                   // trip list: distance / time of the rows on screen
  gpsPageLoop();
  static uint32_t rateAt = 0, rateCount = 0;     // packets per second for the LINK page
  if (now - rateAt >= 1000) { rxRate = (rxCount - rateCount) * 1000.0f / (now - rateAt); rateCount = rxCount; rateAt = now; }
  histSample(now);                               // Ride charts: history of every chart value
  battLoop(now);                                 // CYD battery: IO35 every 0.5 s
#if BATT_RUNTEST
  runLoop(now);                                  // battery runtime test: save time + volts every minute
#endif
  backlightUpdate();                             // theme for day / night, brightness, dim and off when idle
  if (frameDue) {
    tDraw = now; tDrawNow = false;
    uint32_t t0 = millis();
    drawAll();
    if (page == 3) {                             // MAP: frame timing in the log every 5 s (smoothness checks)
      static uint32_t at = 0, n = 0, sum = 0, mx = 0;
      uint32_t ms = millis() - t0;
      n++; sum += ms; mx = max(mx, ms);
      if (now - at >= 5000) {
        if (at) Serial.printf("map frames %lu/5s, draw avg %lu max %lu ms, map reads %lu ms\n", (unsigned long)n, (unsigned long)(sum / n), (unsigned long)mx, (unsigned long)mapReadMs);
        at = now; n = sum = mx = 0; mapReadMs = 0;
      }
    }
  }

  static uint32_t lastLog = 0;
  if (now - lastLog > 10000) {
    lastLog = now;
    Serial.printf("wifi %d link %d ecu %d rpm %.0f page %d heap %u batt %.2fV %d%% (pin %.2fV)\n", WiFi.status(), now - lastGood < STALE_MS, val.ecu, val.rpm, page, ESP.getFreeHeap(), battV, battPct, battRaw);
  }
}
