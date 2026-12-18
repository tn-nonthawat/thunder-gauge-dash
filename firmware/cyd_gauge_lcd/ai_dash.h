#pragma once
// AI mechanic for the dash: the ASK AI button on ANALYSIS opens a chat in Thai or English with Gemini.
// Sent to Google: the numbers of the last recorded ride and the live values, the question, the earlier talk.
// Never sent: position, track, names, date and time. The bike is never written to (read-only for the gauge and the ECU).
// Wi-Fi name / password and the API key are typed on the screen (or the phone page) and live in NVS "ailab" only:
// never printed, never sent anywhere but the x-goog-api-key header to Google.
#include <WebServer.h>
#include <NetworkClientSecure.h>

static const char *AI_HOST = "generativelanguage.googleapis.com";
Preferences aiPrefs;
String aiSsid, aiPass, aiKey;
int aiLine = 0;
// The radio stays awake while the AI uses Wi-Fi: in modem sleep it wakes for every beacon, and those current steps
// made the backlight flicker. (A lower transmit power did not help, so it is left at the default.)
void aiLowTx() { WiFi.setSleep(false); }
void (*aiExtraPaint)() = nullptr;                      // Wi-Fi list, password pad, phone page (below)
void aiFrame(int what);
void aiPhonePaint();
void aiPickWifi();
void openPage(int p);
extern int aiExitTo;
extern char aiApName[24], aiApPass[12];
void aiCls(const char *title) {
  panel->fillScreen(0x0000);
  panel->setFont((const GFXfont *)nullptr); panel->setTextSize(2); panel->setTextColor(0xFD20);
  panel->setCursor(6, 6); panel->print(title);
  panel->setTextSize(1);
  aiLine = 32;
}
void aiSay(uint16_t c, const char *fmt, ...) {
  char b[160];
  va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
  Serial.println(b);
  if (aiLine > 218) { panel->fillRect(0, 30, SW, 200, 0x0000); aiLine = 32; }
  panel->setTextColor(c); panel->setCursor(6, aiLine); panel->print(b);
  aiLine += 10 * (1 + (strlen(b) - 1) / 38);
}
const uint16_t AI_W = 0xFFFF, AI_G = 0x07E0, AI_R = 0xF9A6, AI_D = 0x9CF3;

bool aiTouch(int &x, int &y);                          // ai_type.h
bool aiBarTap(int x, int y);
bool aiTap(int &x, int &y) {
  static bool was = false; static int lx, ly;
  int tx, ty;
  bool d = aiTouch(tx, ty);
  if (d) { lx = tx; ly = ty; }
  bool tap = was && !d;
  was = d;
  if (tap) { x = lx; y = ly; }
  if (tap && aiBarTap(x, y)) return false;           // a tab or the logo: the caller sees aiExitTo and leaves
  return tap;
}

void aiLoad() {
  WiFi.persistent(false);                              // no second copy of the hotspot password in the Wi-Fi NVS
  aiPrefs.begin("ailab", false);
  aiSsid = aiPrefs.getString("ssid", ""); aiPass = aiPrefs.getString("pass", ""); aiKey = aiPrefs.getString("key", "");
}

// ------------------------------------------------------------------ ESP-NOW off / on
void aiLinkOff() { esp_now_deinit(); gaugePeer = false; }
void aiLinkOn() {
  WiFi.disconnect(true, true);
  delay(100);
  espnowBegin();                                       // channel 1 again, callback and broadcast peer
}

// ------------------------------------------------------------------ setup page on the phone
String aiEsc(const String &s) {
  String o;
  for (char c : s) { if (c == '<') o += "&lt;"; else if (c == '&') o += "&amp;"; else if (c == '"') o += "&quot;"; else o += c; }
  return o;
}
void aiSetup() {
  char ap[24], pw[12];
  snprintf(ap, sizeof ap, "ThunderDash-%03u", (unsigned)(esp_random() % 1000));
  snprintf(pw, sizeof pw, "%08u", (unsigned)(esp_random() % 100000000));
  aiLinkOff();
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ap, pw, 1, 0, 1);                        // one phone at a time
  aiLowTx();
  strcpy(aiApName, ap); strcpy(aiApPass, pw);
  aiExtraPaint = aiPhonePaint;
  aiFrame(8);
  Serial.println("setup page open");                   // the password stays on the screen only

  WebServer web(80);
  bool done = false;
  uint32_t doneAt = 0;
  auto page = [&](const char *msg) {
    String h = F("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'><title>AI SETUP</title>"
                 "<style>body{background:#111;color:#eee;font:18px sans-serif;margin:20px;max-width:420px}input,button{width:100%;box-sizing:border-box;"
                 "font-size:18px;padding:12px;margin:6px 0 16px;background:#222;color:#fff;border:1px solid #f90;border-radius:8px}"
                 "button{background:#f90;color:#000}small{color:#aaa}</style><h2>AI SETUP</h2>");
    if (*msg) { h += "<p><b>"; h += msg; h += "</b></p>"; }
    h += F("<form method=post action=/save autocomplete=off>ชื่อฮอตสปอต (2.4 GHz)<input name=s maxlength=32 required value=\"");
    h += aiEsc(aiSsid);
    h += F("\">รหัสฮอตสปอต <small>เว้นว่าง = ใช้รหัสเดิม</small><input name=p type=password maxlength=63>"
           "Gemini API key <small>");
    if (aiKey.length() > 4) { h += "มีแล้ว ลงท้าย "; h += aiEsc(aiKey.substring(aiKey.length() - 4)); h += " · เว้นว่าง = ใช้ตัวเดิม"; }
    else h += F("ยังไม่มี · เว้นว่างไว้ทดสอบแค่แรมและความเร็วได้");
    h += F("</small><input name=k type=password maxlength=200><button>บันทึก</button></form>"
           "<form method=post action=/del><button style='background:#722;color:#fff'>ลบรหัสและ key ออกจากเครื่อง</button></form>"
           "<p><small>เสียงและค่ารถจะถูกส่งไป Google แบบฟรีอาจมีคนตรวจอ่าน อย่าพูดข้อมูลส่วนตัว</small></p>");
    web.sendHeader("Cache-Control", "no-store");
    web.send(200, "text/html; charset=utf-8", h);
  };
  web.on("/", HTTP_GET, [&]() { page(""); });
  web.on("/save", HTTP_POST, [&]() {
    String s = web.arg("s"), p = web.arg("p"), k = web.arg("k");
    k.trim();
    if (!s.length() || s.length() > 32) { page("ใส่ชื่อฮอตสปอต"); return; }
    if (p.length() && p.length() < 8) { page("รหัสต้องมี 8 ตัวขึ้นไป"); return; }
    for (char c : k) if (c <= ' ' || c > '~') { page("key มีอักขระที่ใช้ไม่ได้"); return; }
    if (s != aiSsid && !p.length()) { aiPass = ""; aiPrefs.putString("pass", ""); }
    aiSsid = s; aiPrefs.putString("ssid", s);
    if (p.length()) { aiPass = p; aiPrefs.putString("pass", p); }
    if (k.length()) { aiKey = k; aiPrefs.putString("key", k); }
    page("บันทึกแล้ว เปิดฮอตสปอตแล้วกด TEST x1 บนจอ");
    done = true; doneAt = millis();
  });
  web.on("/del", HTTP_POST, [&]() {
    aiPrefs.clear(); aiSsid = aiPass = aiKey = "";
    page("ลบแล้ว");
  });
  web.onNotFound([&]() { web.sendHeader("Location", "http://192.168.4.1/"); web.send(302, "text/plain", ""); });
  web.begin();
  uint32_t t0 = millis();
  int x, y;
  while (millis() - t0 < 300000 && !(done && millis() - doneAt > 2000)) {
    web.handleClient();
    if (aiTap(x, y) || aiExitTo >= 0 || Serial.read() == 'x') break;
    delay(5);
  }
  web.stop();
  WiFi.softAPdisconnect(true);
  aiLinkOn();
}

bool aiWriteAll(NetworkClientSecure &c, const uint8_t *p, size_t n) {
  uint32_t t = millis();
  while (n) {
    size_t w = c.write(p, n);
    if (w) { p += w; n -= w; t = millis(); }
    else { if (!c.connected() || millis() - t > 10000) return false; delay(5); }
  }
  return true;
}


#include "ai_chat.h"

// ------------------------------------------------------------------ Wi-Fi list, password and phone page, in the gauge's look
// drawn through the band canvas like the chat (aiFrame(6)); aiPaint hands what >= 6 to aiExtraPaint
struct AiWifiList { String names[6]; int rssi[6]; bool open[6]; int n = 0; bool scanning = false; } aiW;
struct AiPassPad { String name, pass; int mode = 0; bool shortMsg = false; } aiP;     // mode 0 digits, 1-3 letter layers
const char *AI_LAYER[3] = {"abcdefghijklmnopqrstuvwxyz-_.@", "ABCDEFGHIJKLMNOPQRSTUVWXYZ!#$%", "&*()+=/?:;,'\"~^<>[]{}|\\`       "};
char aiApName[24], aiApPass[12];
// a name in the gauge's font when it is plain ASCII, cut to maxW; Thai and other letters in Mitr
void aiName(const String &s, int x, int base, uint16_t col, uint16_t bg, int maxW) {
  if (!aiAscii(s.c_str())) { thText(s.c_str(), x, base + 1, col, bg); return; }
  String t = s;
  while (t.length() > 1 && txtW(u8g2_font_helvB10_tr, t.c_str()) > maxW) t.remove(t.length() - 1);
  if (t.length() < s.length()) { t.remove(max(0, (int)t.length() - 2)); t += ".."; }
  txt(u8g2_font_helvB10_tr, col, t.c_str(), x, base, -1);
}
void aiPadKey(int x, int y, int w, int h, const char *t, bool fn, const uint8_t *font) {
  FRR(x, y, w, h, RADI(4), fn ? C_OFF : CH_BOX);
  if (*t && *t != ' ') txt(font, fn ? C_AMBER : CH_TX, t, x + w / 2, y + h / 2 + 6, 0);   // abc / 123 / DEL in amber: they look like keys
}
AiBox aiRowBox(int k) { return {6, UI_LIST_Y + k * UI_RH, SW - 12, UI_RH}; }   // four names fit above RESCAN
const int AI_RESCAN_Y = UI_LIST_Y1 - UI_BTN_H - 2;
void aiWifiPaint() {                                   // SETTINGS look (settings_page.h): "<" bar, rows, one button
  if (aiW.scanning) txt(UI_F, C_DIM, "SCANNING...", SW / 2, 150, 0);
  else if (!aiW.n) txt(UI_F, CH_RED, "NO WI-FI FOUND", SW / 2, 150, 0);
  for (int k = 0; k < aiW.n; k++) {
    AiBox r = aiRowBox(k);
    bool saved = aiW.names[k] == aiSsid;
    aiName(aiW.names[k], 12, uiBase(r.y, r.h), saved ? C_AMBER : C_TITLE, C_BG, 128);
    int bars = aiW.rssi[k] >= -55 ? 4 : aiW.rssi[k] >= -65 ? 3 : aiW.rssi[k] >= -75 ? 2 : 1;
    for (int i = 0; i < 4; i++) FR(SW - 40 + i * 8, r.y + 27 - (i + 1) * 4, 5, (i + 1) * 4, i < bars ? C_AMBER : C_OFF);
    if (!aiW.open[k]) txt(UI_FS, C_DIM, "*", SW - 46, uiBase(r.y, r.h), 1);   // needs a password
    if (saved) txt(UI_FS, C_DIM, "SAVED", SW - 54, uiBase(r.y, r.h) - 1, 1);
    uiRowLine(12, r.y);
  }
  uiButton(6, AI_RESCAN_Y, SW - 12, "RESCAN");
  uiBar("WI-FI  2.4 GHz");
}
void aiPassPaint() {
  card(4, 40, 232, 62, nullptr);
  aiName(aiP.name, 14, 59, C_TITLE, aiCardBg(), 210);
  aiShape(12, 68, 216, 28, C_AMBER, CH_BG);
  String m;
  int n = aiP.pass.length();
  for (int i = max(0, n - 16); i < n; i++) m += i == n - 1 ? aiP.pass[i] : '*';   // only the last letter shows
  txt(u8g2_font_helvB12_tr, CH_TX, m.c_str(), 20, 88, -1);
  char c[8]; snprintf(c, sizeof c, "%d", n);
  txt(u8g2_font_helvB08_tr, aiP.shortMsg ? CH_RED : C_DIM, aiP.shortMsg ? "MIN 8" : c, 220, 86, 1);
  if (aiP.mode == 0) {
    static const char *K[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "DEL", "0", "abc"};
    for (int i = 0; i < 12; i++) aiPadKey(6 + i % 3 * 77, 106 + i / 3 * 38, 73, 35, K[i], i == 9 || i == 11, i == 9 || i == 11 ? u8g2_font_helvB10_tr : u8g2_font_helvB18_tr);
  } else {
    for (int i = 0; i < 30; i++) { char t[2] = {AI_LAYER[aiP.mode - 1][i], 0}; aiPadKey(6 + i % 5 * 46, 106 + i / 5 * 22, 42, 20, t, false, u8g2_font_helvB10_tr); }
    aiPadKey(6, 240, 73, 19, aiP.mode == 1 ? "ABC" : aiP.mode == 2 ? "#+=" : "abc", true, u8g2_font_helvB10_tr);   // next letter layer
    aiPadKey(83, 240, 73, 19, "123", true, u8g2_font_helvB10_tr);                                                   // straight to the digits
    aiPadKey(160, 240, 74, 19, "DEL", true, u8g2_font_helvB10_tr);
  }
  aiButton({6, 262, 80, 28}, "BACK", CH_EDGE, C_TITLE);
  aiButton({90, 262, 144, 28}, "OK", CH_OR, CH_OR);
}
void aiPhonePaint() {
  card(4, 40, 232, 208, nullptr);
  txt(u8g2_font_helvB10_tr, C_TITLE, "API KEY", 14, 59, -1);
  aiButton({6, 252, 228, 36}, "BACK", CH_EDGE, C_TITLE);
  static const char *L[3] = {"1. JOIN THIS WI-FI", "PASSWORD", "2. OPEN IN THE BROWSER"};
  const char *V[3] = {aiApName, aiApPass, "192.168.4.1"};
  for (int i = 0; i < 3; i++) {
    aiShape(12, 70 + i * 56, 216, 50, C_BORD, CH_BG);
    txt(u8g2_font_helvB08_tr, C_TITLE, L[i], 22, 86 + i * 56, -1);
    txt(u8g2_font_helvB18_tr, C_AMBER, V[i], 22, 112 + i * 56, -1);
  }
  txt(u8g2_font_helvB08_tr, C_DIM, "CLOSES IN 5 MIN", 228, 58, 1);
}

// letters: 5 columns x 6 rows per layer (opens on a-z); digits: a big 3 x 4 pad. false = cancelled
bool aiTypePass(const String &name, String &out) {
  aiP.name = name; aiP.pass = ""; aiP.mode = 1; aiP.shortMsg = false;   // opens on a-z so letters are plain to see; 123 is one tap
  aiExtraPaint = aiPassPaint;
  aiFrame(7);
  for (;;) {
    int x, y;
    if (aiExitTo >= 0) { aiP.pass = ""; return false; }
    if (!aiTap(x, y)) { int k = aiSerial(); if (k == 'q') { aiP.pass = ""; return false; } if (k == 'd' && !aiP.pass.length()) { aiDump(7); aiFrame(7); } delay(10); continue; }   // dump only while empty
    String &p = aiP.pass;
    bool full = false;
    aiP.shortMsg = false;
    if (y >= 260 && x < 88) { p = ""; out = ""; return false; }   // BACK
    if (y >= 260) {
      if (!p.length() || p.length() >= 8) { out = p; p = ""; return true; }
      aiP.shortMsg = true;
    } else if (y < 104) continue;
    else if (aiP.mode == 0) {
      int i = min(3, max(0, y - 106) / 38) * 3 + min(2, max(0, x - 6) / 77);
      if (i == 9) { if (p.length()) p.remove(p.length() - 1); }
      else if (i == 11) { aiP.mode = 1; full = true; }
      else if (p.length() < 63) p += (char)(i == 10 ? '0' : '1' + i);
    } else if (y >= 239) {
      if (x < 81) { aiP.mode = aiP.mode == 3 ? 1 : aiP.mode + 1; full = true; }   // abc -> ABC -> #+= -> abc
      else if (x < 158) { aiP.mode = 0; full = true; }                            // 123
      else if (p.length()) p.remove(p.length() - 1);
    } else {
      int i = min(5, max(0, y - 106) / 22) * 5 + min(4, max(0, x - 6) / 46);
      char c = AI_LAYER[aiP.mode - 1][i];
      if (c != ' ' && p.length() < 63) p += c;
    }
    if (full) aiFrame(7); else aiFrameRows(7, 40, 104);
  }
}
// the list: names the board can hear now (2.4 GHz only), strongest first
void aiPickWifi() {
  bool scan = true;
  aiExtraPaint = aiWifiPaint;
  for (;;) {
    if (scan) {
      scan = false;
      aiW.n = 0; aiW.scanning = true; aiFrame(6);
      aiLinkOff();
      WiFi.disconnect(); WiFi.mode(WIFI_STA); aiLowTx();
      int found = WiFi.scanNetworks();
      for (int i = 0; i < found && aiW.n < 4; i++) {
        String nm = WiFi.SSID(i);
        bool dup = !nm.length();
        for (int k = 0; k < aiW.n; k++) dup |= aiW.names[k] == nm;
        if (dup) continue;
        aiW.names[aiW.n] = nm; aiW.rssi[aiW.n] = WiFi.RSSI(i); aiW.open[aiW.n] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN; aiW.n++;
      }
      WiFi.scanDelete();
      aiW.scanning = false; aiFrame(6);
    }
    int x, y;
    if (aiExitTo >= 0) break;
    if (!aiTap(x, y)) { int k = aiSerial(); if (k == 'q') break; if (k == 'd') { aiDump(6); aiFrame(6); } delay(10); continue; }
    if (uiBarHit(x, y)) break;                         // "<" button: back
    if (y < UI_LIST_Y) continue;                       // the title label
    if (y >= AI_RESCAN_Y) { if (y < UI_LIST_Y1) scan = true; continue; }
    int k = (y - UI_LIST_Y) / UI_RH;
    if (y < UI_LIST_Y || k >= aiW.n) continue;
    String pw;
    bool ok = aiW.open[k] ? true : aiTypePass(aiW.names[k], pw);
    aiExtraPaint = aiWifiPaint;
    if (aiExitTo >= 0) break;
    if (!ok) { aiFrame(6); continue; }
    if (pw.length() || aiW.open[k] || aiW.names[k] != aiSsid) {   // OK with nothing typed on the saved Wi-Fi = keep its password
      aiPass = pw; aiPrefs.putString("pass", pw);
    }
    pw = "";
    aiSsid = aiW.names[k]; aiPrefs.putString("ssid", aiSsid);
    break;
  }
  for (auto &s : aiW.names) s = "";
  aiExtraPaint = nullptr;
  aiLinkOn();
}

// ------------------------------------------------------------------ the ANALYSIS button
// the chat and the Wi-Fi pages are for when the bike stands. Moving = GPS speed 10 km/h or more for 4 s in a row,
// with a fix good enough to trust (HDOP 3 or better, when the gauge sends it), AND 25 m or more from where it was
// 8 s before. A GPS standing still, worst indoors, reports 3-10 km/h and more for seconds at a time while its
// position only wanders round the same spot; that locked the AI out ("STOP FIRST", ASK AI greyed) on 2026-12-10.
uint32_t aiSlowAt = 0;                                 // last time it did not count as moving
bool aiMov = false;                                    // set only here, so a long pause of loop() (a screen dump) never flips it
void aiMoveTrack() {                                   // from loop()
  static double hLat[9], hLon[9];                      // position once a second, the last 9 s
  static int hN = 0, hI = 0;
  static uint32_t hAt = 0;
  uint32_t now = millis();
  if (!val.fix) hN = 0;
  else if (now - hAt >= 1000) { hAt = now; hLat[hI] = val.lat; hLon[hI] = val.lon; hI = (hI + 1) % 9; if (hN < 9) hN++; }
  bool gpsKnown = gpsInfoAt && now - gpsInfoAt < 5000;
  bool goodFix = !gpsKnown || gpsInfo.hdop100 <= 300;
  bool went = false;
  if (hN == 9) {                                       // the oldest of the 9 = ~8 s ago
    double dy = (val.lat - hLat[hI]) * 110540, dx = (val.lon - hLon[hI]) * cos(val.lat * DEG_TO_RAD) * 111320;
    went = dx * dx + dy * dy >= 25.0 * 25.0;
  }
  if (!(val.fix && goodFix && went && !isnan(val.speed) && val.speed >= 10)) aiSlowAt = now;
  aiMov = now - aiSlowAt >= 4000;
}
bool aiMoving() { return aiMov; }
bool aiKeySaved();
bool aiBtnHit(int x, int y) { return page == 2 && aiKeySaved() && x >= AI_BX && x < AI_BX + AI_BW && y >= AI_BY && y < AI_BY + AI_BH; }
void aiOpen() {
  if (aiMoving()) return;
  aiExitTo = -1;
  aiLoad();
  aiChat(true);
  aiPrefs.end();
  if (aiExitTo >= 0) openPage(aiExitTo);              // a tab or the logo was tapped on an AI page
  lastActive = millis();
}
// TRIPS: ASK AI about one saved ride (back to the TRIPS list afterwards)
void aiOpenTrip(const char *name) {
  snprintf(aiTripFile, sizeof aiTripFile, "%s", name);
  aiOpen();
  aiTripFile[0] = 0;                                   // ASK AI on ANALYSIS: the newest ride again
}
// SETTINGS > WI-FI and SETTINGS > AI > API KEY: one AI page on its own, then back to the SETTINGS menu
static void aiAlone(void (*fn)()) {
  if (aiMoving()) return;
  aiExitTo = -1;
  aiLoad();
  mapBgWait();                                         // the Wi-Fi scan and the phone page need the map buffer's memory
  free(mapBuf); mapBuf = nullptr; mapLoaded = false;
  fn();                                                // both turn ESP-NOW back on themselves
  aiExtraPaint = nullptr;
  aiPrefs.end();
  mapBuf = (uint8_t *)malloc(MAP_BYTES);
  aiPrefsPeek();
  if (aiExitTo >= 0) openPage(aiExitTo);
  lastActive = millis();
}
void aiWifiOpen() { aiAlone(aiPickWifi); }
void aiKeyOpen() { aiAlone(aiSetup); }
// SETTINGS > AI: model and character straight from NVS "ailab"; only whether a key is saved, never the key
static bool aiKeyHas = false;
void aiPrefsPeek() {
  Preferences p;
  if (!p.begin("ailab", true)) { aiKeyHas = false; return; }
  aiPick = constrain((int)p.getUChar("model", 0), 0, AI_NM);
  aiMood = constrain((int)p.getUChar("mood", 0), 0, 2);
  aiKeyHas = p.isKey("key") && p.getString("key", "").length() > 0;
  p.end();
}
bool aiKeySaved() { return aiKeyHas; }
const char *aiPickName() { return AI_PICK[aiPick]; }
const char *aiMoodName() { return AI_MOOD[aiMood]; }
static void aiPut(const char *k, int v) { Preferences p; if (p.begin("ailab", false)) { p.putUChar(k, v); p.end(); } }
void aiPickNext(int d) { aiPick = (aiPick + d + AI_NM + 1) % (AI_NM + 1); aiModel = aiPick ? aiPick - 1 : 2; aiPut("model", aiPick); }
void aiMoodNext(int d) { aiMood = (aiMood + d + 3) % 3; aiPut("mood", aiMood); }
