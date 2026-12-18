#pragma once
// AI mechanic (test build, included from cyd_ai_test.ino after ai_lab.h): Thai text, question buttons, three follow-up
// buttons that come with every answer, three characters. Text questions only (no sound yet). The bike is never written to.
// Sent to Google: numbers of the last recorded ride / the live values, the question, the last answer.
// Never sent: position, track, names, date and time.
// Serial (tests over USB): A = open from the dash, 1-7 = question, a b c = follow-up, p = character, o = model,
// t = chat, e = menu from the chat, L = model list, d = screen dump, q = back / leave.
#include "thai_font.h"

// ------------------------------------------------------------------ Thai text (Mitr 16 px, 4-bit alpha)
static uint32_t thNext(const char *&p) {               // one UTF-8 character
  uint8_t c = (uint8_t)*p++;
  if (c < 0x80) return c;
  int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  if (!n) return '?';
  uint32_t v = c & (0x3F >> n);
  while (n-- && ((uint8_t)*p & 0xC0) == 0x80) v = v << 6 | ((uint8_t)*p++ & 0x3F);
  return v;
}
static const ThGlyph *thGlyph(uint32_t c) {
  static const ThGlyph NONE = {0, 0, 0, 0, 0, 0};
  if (c == '|') return &NONE;                          // word mark from the AI: a place to break a line, not drawn
  if (c == 0x2013 || c == 0x2014) c = '-';
  if (c == 0x2018 || c == 0x2019) c = '\'';
  if (c == 0x201C || c == 0x201D) c = '"';
  if (c >= 32 && c < 127) return &TH_GLYPH[c - 32];
  if (c >= 0xE01 && c < 0xE3B) return &TH_GLYPH[95 + c - 0xE01];
  if (c >= 0xE3F && c < 0xE5C) return &TH_GLYPH[95 + 58 + c - 0xE3F];
  return c == 0xB0 ? &TH_GLYPH['*' - 32] : &TH_GLYPH['?' - 32];
}
static bool thUpper(uint32_t c) { return c == 0xE31 || (c >= 0xE34 && c <= 0xE37) || c == 0xE47 || c == 0xE4D; }
static bool thTone(uint32_t c) { return c >= 0xE48 && c <= 0xE4C; }
static bool thLower(uint32_t c) { return c >= 0xE38 && c <= 0xE3A; }
static bool thTall(uint32_t c) { return c == 0xE1B || c == 0xE1D || c == 0xE1F || c == 0xE2C; }
// a line may not start with c / end with c
static bool thNoStart(uint32_t c) { return thUpper(c) || thTone(c) || thLower(c) || (c >= 0xE30 && c <= 0xE33) || c == 0xE45 || c == 0xE46 || c == 0xE2F || c == '.' || c == ',' || c == '!' || c == '?' || c == ')' || c == '%' || c == ':'; }
static bool thNoEnd(uint32_t c) { return (c >= 0xE40 && c <= 0xE44) || c == '('; }
int thWidth(const char *s, const char *end = nullptr) {
  int w = 0;
  while (*s && (!end || s < end)) w += thGlyph(thNext(s))->adv;
  return w;
}
static void thBlit(const ThGlyph *g, int x, int y, uint16_t col, uint16_t bg) {
  if (y + g->y + g->h <= OY || y + g->y >= OY + BAND) return;
  const uint8_t *d = TH_DATA + g->off;
  for (int i = 0, n = g->w * g->h; i < n; i++) {
    uint8_t a = (i & 1) ? d[i >> 1] & 15 : d[i >> 1] >> 4;
    if (a) G->drawPixel(x + g->x + i % g->w, y + g->y + i / g->w - OY, a == 15 ? col : lerp565(bg, col, a / 15.0f));
  }
}
// baseline at y
void thText(const char *s, int x, int y, uint16_t col, uint16_t bg, const char *end = nullptr) {
  uint32_t base = 0; int lift = 0;
  while (*s && (!end || s < end)) {
    uint32_t c = thNext(s);
    const ThGlyph *g = thGlyph(c);
    int dx = 0, dy = 0;
    if (thUpper(c)) { lift = g->h + 1; if (thTall(base)) dx = -3; }
    else if (thTone(c)) {
      const char *q = s;
      dy = -lift;
      if (!lift && (!end || q < end) && *q && thNext(q) == 0xE33) dy = -4;   // the ring of sara am goes under the tone
      if (thTall(base)) dx = -3;
    } else if (!thLower(c)) { base = c; lift = 0; }
    else if (base == 0xE0D || base == 0xE10 || base == 0xE0E || base == 0xE0F) dy = 3;
    thBlit(g, x + dx, y + dy, col, bg);
    x += g->adv;
  }
}
// word-wrapped; Thai breaks between syllable-safe letters, spaces are preferred. draw = false only counts. returns the lines
int thWrap(const char *s, int x, int y, int w, int lineH, int maxLines, uint16_t col, uint16_t bg, bool draw = true) {
  int lines = 0;
  bool marks = strchr(s, '|') != nullptr;
  while (*s && lines < maxLines) {
    const char *p = s, *cut = nullptr, *sp = nullptr, *any = nullptr;
    int cw = 0, spW = 0;
    uint32_t prev = 0;
    while (*p) {
      const char *at = p;
      uint32_t c = thNext(p);
      if (c == '\n') { cut = at; break; }
      bool latin = c > 32 && c < 127, platin = prev > 32 && prev < 127;   // numbers and English words stay whole
      if (prev && !thNoStart(c) && !thNoEnd(prev) && !(latin && platin)) { any = at; if (!marks || c == '|' || c == ' ') cut = at; if (c == ' ') { sp = at; spW = cw; } }
      cw += thGlyph(c)->adv;
      if (cw > w && c != ' ') break;
      prev = c;
      if (!*p) cut = p;
    }
    if (!cut) cut = any ? any : p;
    if (*p && *cut != '\n' && sp && cut != sp && !marks && spW > w * 55 / 100) cut = sp;
    if (draw) thText(s, x, y + lines * lineH, col, bg, cut);
    lines++;
    s = cut;
    while (*s == ' ' || *s == '\n' || *s == '|') s++;
  }
  return lines;
}

// ------------------------------------------------------------------ what is asked
struct AiTopic { const char *t, *q; };
const AiTopic AI_TOPIC[7] = {
  {"สรุปทริป", "สรุปทริปนี้ให้ฟังหน่อย"}, {"ความร้อน", "ความร้อนเครื่องเป็นยังไงบ้าง"},
  {"แบตเตอรี่", "แบตกับระบบชาร์จเป็นยังไงบ้าง"}, {"เดินเบา", "เดินเบาเป็นยังไงบ้าง"},
  {"ส่วนผสม", "หัวฉีด O2 และ trim เป็นยังไงบ้าง"}, {"โค้ดปัญหา", "มีโค้ดปัญหาไหม"},
  {"แซวหน่อย", "แซวสไตล์การขี่ของฉันจากค่าที่มี"}};
const char *AI_MOOD[3] = {"KIND", "SASSY", "PRO"};   // shown on the button; the prompt says it in Thai
const char *AI_MOODTXT[3] = {"พูดแบบพี่ช่างใจดี อบอุ่น ให้กำลังใจ", "พูดแบบช่างปากแซ่บ กวนๆ แซวขำๆ แบบเพื่อนสนิท แต่ไม่หยาบและไม่ดูถูก", "พูดแบบช่างมืออาชีพ กระชับ สุภาพ"};
int aiMood = 0;
String aiHead, aiBody, aiTip, aiAsk[3], aiLastQ, aiSaid, aiErr;
int aiUsed = 0;                                        // questions since power-on
const int AI_MAX = 40;

// the numbers of one recorded ride (/track/*.ecu, one record a second): the one picked in TRIPS (aiTripFile),
// else the newest. Never the position; its date and time stay on the screen (aiTripWhen), never in the prompt
String aiTripJson() {
  aiTripWhen[0] = 0;
  if (!sdOk) return "";
  String best;
  File dir = aiTripFile[0] ? File() : SD.open("/track");
  if (aiTripFile[0]) best = String(aiTripFile) + ".ecu";
  else if (dir) {
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      String n = f.name();
      if (n.endsWith(".ecu") && f.size() >= 60 * sizeof(EcuRec) && n > best) best = n;
      f.close();
    }
    dir.close();
  }
  if (!best.length()) return "";
  TripStats S;
  if (!tripStatsRead(("/track/" + best).c_str(), S)) return "";
  tripLabel(best.substring(0, best.length() - 4).c_str(), aiTripWhen, sizeof aiTripWhen);
  if (!S.run) return "";
  const uint32_t n = S.n, run = S.run, hot = S.hot, red = S.red, idle = S.idle;
  String j;
  char t[200];
  snprintf(t, sizeof t, "{\"minutes\":%.1f,\"ecu_ok_pct\":%d,\"engine_on_min\":%.1f", n / 60.0f, (int)(100 * S.on / n), run / 60.0f); j += t;
  if (S.fixN) { snprintf(t, sizeof t, ",\"km\":%.1f,\"max_kmh\":%.0f,\"moving_min\":%.1f", S.kmS / 3600, S.kmM, S.moveN / 60.0f); j += t; }
  snprintf(t, sizeof t, ",\"rpm_avg\":%.0f,\"rpm_max\":%.0f,\"over7000rpm_sec\":%u,\"tps_avg\":%.0f,\"tps_max\":%.0f,\"tps_over70_sec\":%u", S.rpmS / run, S.rpmM, (unsigned)S.rhi, S.tpsS / run, S.tpsM, (unsigned)S.wideN); j += t;
  snprintf(t, sizeof t, ",\"ect_start\":%.0f,\"ect_max\":%.0f,\"ect_110_to_134_min\":%.0f,\"ect_110_to_134_pct\":%d,\"ect_135_up_min\":%.1f",
           S.ect0, S.ectM, (hot - red) / 60.0f, (int)(100 * (hot - red) / run), red / 60.0f); j += t;
  if (S.btMax > 0) { snprintf(t, sizeof t, ",\"batt_run_avg\":%.1f,\"batt_run_min\":%.1f,\"batt_run_max\":%.1f", S.btS / run, S.btMin, S.btMax); j += t; }
  if (idle >= 10) { snprintf(t, sizeof t, ",\"hot_idle_rpm\":%.0f,\"hot_idle_rpm_sd\":%.0f,\"hot_idle_inj_ms\":%.2f,\"hot_idle_batt\":%.1f", S.idS / idle, sqrtf(max(0.0f, S.idS2 / idle - S.idS / idle * (S.idS / idle))), S.injI / idle, S.btI / idle); j += t; }
  if (S.trimN) { snprintf(t, sizeof t, ",\"fuel_trim_avg_pct\":%.1f", S.trimS / S.trimN); j += t; }
  if (S.o2n) { snprintf(t, sizeof t, ",\"o2_min_v\":%.2f,\"o2_max_v\":%.2f", S.o2lo, S.o2hi); j += t; }
  snprintf(t, sizeof t, ",\"fuel_cut_sec\":%u}", (unsigned)S.cut); j += t;
  return j;
}
String aiTrip, aiLive;
void aiSnapshot() {                                    // before ESP-NOW goes off
  aiTrip = aiTripJson();
  char t[240];
  if (val.ecu || demo) {
    snprintf(t, sizeof t, "{\"simulated\":%s,\"engine\":\"%s\",\"rpm\":%.0f,\"tps\":%.0f,\"ect\":%.0f,\"batt\":%.1f,\"inj_ms\":%.2f,\"ign_deg\":%.1f}",
             demo ? "true" : "false", val.rpm > 300 ? "running" : "stopped", val.rpm, val.tps, val.eot, val.batt, val.inj, val.igt);
    aiLive = t;
  } else aiLive = "";
  aiLive.replace("nan", "null");
}
String aiJsonEsc(const String &s) {
  String o;
  o.reserve(s.length() + 16);
  for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if ((uint8_t)c < 32) o += ' '; else o += c; }
  return o;
}
extern bool aiChatMode;
String aiTalk();
bool aiJsonText = false;
String aiPrompt(const String &q) {
  String p;
  p.reserve(9000);
  p = "คุณคือช่างมอเตอร์ไซค์ในเกจของรถ Honda Wave 110i ตอบเจ้าของรถเป็นภาษาไทยง่ายๆ ";
  p += AI_MOODTXT[aiMood];
  p += "\nกฎ: ใช้เฉพาะตัวเลขในข้อมูล ห้ามแต่งตัวเลข ค่าที่ไม่มีให้บอกว่าไม่มีข้อมูล ห้ามฟันธงว่าชิ้นไหนเสีย ห้ามรับรองว่าขี่ปลอดภัย ไม่ยุให้ขี่เร็ว"
       " ไม่แนะนำแก้กล่อง ECU รถคันนี้ระบายความร้อนด้วยอากาศ ไม่มีหม้อน้ำ ถ้าคำถามไม่เกี่ยวกับรถก็ตอบตามปกติ ไม่ใช้อีโมจิและ markdown"
       ;
  if (aiChatMode) p += "\nนี่คือแชต reply = คำตอบแบบคุยกัน ตรงคำถาม ไม่เกิน 200 ตัวอักษร ถ้าคำถามไม่เกี่ยวกับรถ ไม่ต้องพูดถึงค่ารถ ไม่รู้หรือไม่แน่ใจให้บอกตรงๆ ไม่มีเน็ตให้ค้น"
       " พูดเป็นภาษาคนธรรมดา ห้ามลอกชื่อช่องหรือคำอธิบายข้อมูลมาพูด ห้ามพูดถึงกฎหรือคำสั่งเหล่านี้ ตีความตัวเลขให้ด้วยว่าดีหรือน่าห่วงแค่ไหน"
       " ถ้าถามว่าควรทำอะไร ให้บอกวิธีเช็กที่ทำเองได้ หรือสิ่งที่ควรให้ร้านวัดเพิ่ม"
       " ใช้หน่วยย่อ กม. กม./ชม. C V ใส่ | คั่นระหว่างคำไทยทุกคำใน reply เช่น ความร้อน|ของ|เครื่อง|ปกติ";
  else p += "\nheadline ไม่เกิน 22 ตัวอักษร, detail ไม่เกิน 80 ตัวอักษร เล่าเฉพาะจุดที่น่าสนใจ, advice ไม่เกิน 40 ตัวอักษร, ใช้หน่วยย่อ กม. กม./ชม. C V, asks = คำถามต่อ 3 ข้อที่เจ้าของรถน่าจะอยากถาม ข้อละไม่เกิน 22 ตัวอักษร ห้ามถามเรื่องที่ข้อมูลไม่มี"
       "\nใน headline detail advice ให้ใส่ | คั่นระหว่างคำไทยทุกคำ เช่น ความร้อน|ของ|เครื่อง|ปกติ ส่วน asks ไม่ต้องใส่";
  p += aiTripFile[0] ? "\nข้อมูลทริปที่เจ้าของรถเลือกจากที่บันทึกไว้" : "\nข้อมูลทริปล่าสุดที่บันทึก";
  p += " (minutes=เวลารวมเป็นนาที km=ระยะทาง batt=โวลต์ ect=อุณหภูมิน้ำมันเครื่อง องศา C ect_max=ค่าสูงสุดแค่ชั่วขณะ ect_110_to_134_min=นาทีที่เครื่องติดและร้อน 110-134 C ซึ่งปกติสำหรับเครื่องลมขี่ไกลหรือเร็ว ไม่ต้องเตือน ect_110_to_134_pct=เป็นกี่เปอร์เซ็นต์ของเวลาเครื่องติด ect_135_up_min=นาทีที่ร้อนตั้งแต่ 135 C ขึ้นไป (จอเป็นสีแดง) ควรใส่ใจเมื่อเกินราว 10 นาที เมื่อพูดถึงค่าสูงสุดกับเวลาที่ร้อน ให้แยกประโยคให้ชัดว่าค่าสูงสุดเกิดแค่ช่วงสั้น บอกเวลาเป็นนาทีหรือชั่วโมง ห้ามเป็นวินาที hot_idle=เดินเบาตอนเครื่องร้อน batt_run_min=ต่ำสุดตอนเครื่องติดรวมเดินเบา ไม่มีค่าไฟตอนสตาร์ต เขียนจำนวนเป็นเลขอารบิกเสมอ ห้ามเปลี่ยนความหมายหรือหน่วย): ";
  p += aiTrip.length() ? aiTrip : String("ไม่มี");
  p += "\nค่าสดก่อนต่อเน็ต: "; p += aiLive.length() ? aiLive : String("ไม่มี กล่องเกจไม่ได้ต่ออยู่");
  p += "\nโค้ดปัญหา: ";
  if (dtc.state != 2) p += "ยังไม่ได้อ่าน";
  else if (!dtc.nCur && !dtc.nMem) p += "ไม่มี";
  else { p += "ปัจจุบัน " + String(dtc.nCur) + " ที่เก็บไว้ " + String(dtc.nMem) + ":"; for (int i = 0; i < min(dtc.nCur, 6); i++) p += " " + String(dtc.cur[i][0]) + "-" + String(dtc.cur[i][1]); }
  if (aiChatMode) { String k = aiTalk(); if (k.length()) p += "\nคุยกันก่อนหน้านี้:" + k; }
  else if (aiLastQ.length()) p += "\nก่อนหน้านี้ถาม: " + aiLastQ + " ตอบไป: " + aiSaid;
  if (aiJsonText) p += aiChatMode ? "\nตอบเป็น JSON อย่างเดียว ไม่มีข้อความอื่น มีคีย์เดียวคือ reply ค่าเป็นคำตอบจริงของคุณ ห้ามเว้นว่างหรือตอบแค่จุด"
                                  : "\nตอบเป็น JSON อย่างเดียว ไม่มีข้อความอื่น รูปแบบ {\"headline\":\"...\",\"detail\":\"...\",\"advice\":\"...\",\"asks\":[\"...\",\"...\",\"...\"]}";
  p += "\nคำถาม: " + q;
  return p;
}

// ------------------------------------------------------------------ answer JSON
static void aiUtf8(String &o, uint32_t v) {
  if (v < 0x80) o += (char)v;
  else if (v < 0x800) { o += (char)(0xC0 | v >> 6); o += (char)(0x80 | (v & 63)); }
  else { o += (char)(0xE0 | v >> 12); o += (char)(0x80 | (v >> 6 & 63)); o += (char)(0x80 | (v & 63)); }
}
// p at the opening quote: the string's value, p moved past the closing quote
static String aiStr(const char *&p) {
  String o;
  if (*p != '"') return o;
  for (p++; *p && *p != '"'; p++) {
    if (*p != '\\') { o += *p; continue; }
    if (!*++p) break;
    if (*p == 'n' || *p == 't' || *p == 'r') o += ' ';
    else if (*p == 'u') { char h[5] = {0}; for (int i = 0; i < 4 && p[1]; i++) h[i] = *++p; aiUtf8(o, strtoul(h, nullptr, 16)); }
    else o += *p;
  }
  if (*p == '"') p++;
  return o;
}
static String aiField(const String &js, const char *key) {
  String k = String("\"") + key + "\"";
  int i = js.indexOf(k);
  if (i < 0) return "";
  const char *p = js.c_str() + i + k.length();
  while (*p == ' ' || *p == ':' || *p == '\n') p++;
  return aiStr(p);
}

// colours of the active theme (SETTINGS > SCREEN), so the AI pages look like the rest of the gauge
#define CH_BG   (C_BG)
#define CH_BOX  (TH->pillOff)                          // inside of buttons, keys and the AI's bubbles
#define CH_OR   (C_AMBER)
#define CH_TX   (C_WHITE)
#define CH_DIM  (C_DIM)
#define CH_GR   (C_GREEN)
#define CH_EDGE (C_BORD)
#define CH_RED  (C_RED)
#define CH_ME   (TH->off)                              // the owner's bubbles
// English in the gauge's font (centred on cx, baseline y), Thai in Mitr
bool aiAscii(const char *s) { for (; *s; s++) if ((uint8_t)*s >= 0x80) return false; return true; }
void aiLabel(const char *s, int cx, int base, uint16_t col, uint16_t bg) {
  if (aiAscii(s)) txt(u8g2_font_helvB10_tr, col, s, cx, base, 0);
  else thText(s, cx - thWidth(s) / 2, base + 1, col, bg);
}
struct AiBox { int x, y, w, h; };
extern bool aiNumBad;
extern int aiStep;
#include "ai_type.h"

// ------------------------------------------------------------------ the question, start to end
// a word mark next to a number or an English word becomes a space
void aiSpace(String &s) {
  for (int i = 1; i + 1 < (int)s.length(); i++)
    if (s[i] == '|' && (isalnum((uint8_t)s[i - 1]) || isalnum((uint8_t)s[i + 1]) || s[i - 1] == '.')) s.setCharAt(i, ' ');
}
bool aiNumBad = false;
void aiArabic(String &s) {                             // Thai digits become 0-9, so the number check sees them
  for (int i = 0; i < 10; i++) { char t[4] = {(char)0xE0, (char)0xB9, (char)(0x90 + i), 0}, d[2] = {(char)('0' + i), 0}; s.replace(t, d); }
}
// every number in the answer must be in what was sent (as it is, or rounded); a made-up one shows a warning
bool aiNumbersOk(const String &ans, const String &src) {
  const char *p = ans.c_str();
  while (*p) {
    if (!isdigit((uint8_t)*p)) { p++; continue; }
    char *e; float v = strtof(p, &e);
    bool found = false;
    const char *q = src.c_str();
    while (*q && !found) {
      if (!isdigit((uint8_t)*q)) { q++; continue; }
      char *f; float w = strtof(q, &f);
      found = fabsf(v - w) < 0.051f || (v == floorf(v) && fabsf(v - w) <= 0.5f);
      q = f;
    }
    if (!found) return false;
    p = e;
  }
  return true;
}
void aiFrame(int what);                                // draws the whole screen through the band canvas
int aiStep = 0, aiHttp = 0;                            // 1 Wi-Fi, 2 secure link, 3 thinking
uint32_t aiT[4];
bool aiNet() {
  if (WiFi.status() == WL_CONNECTED) return true;
  aiStep = 1; aiFrame(1);
  aiLinkOff();
  WiFi.disconnect(); WiFi.mode(WIFI_STA);
  aiLowTx();
  WiFi.begin(aiSsid.c_str(), aiPass.length() ? aiPass.c_str() : nullptr);
  aiLowTx();
  uint32_t t = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t < 20000) delay(50);
  if (WiFi.status() == WL_CONNECTED) Serial.printf("wifi %d dBm, sleep %d\n", WiFi.RSSI(), (int)WiFi.getSleep());
  return WiFi.status() == WL_CONNECTED;
}
// by hand: one model; automatic: 3.5 lite first, then 3.6, then 3.8; when a free quota is used up (429) or it is not available, the next one is asked
struct AiModel { String id; const char *shown; uint32_t until; uint8_t kind; };   // kind 0 lite, 1 flash (thinks), 2 Gemma (no JSON mode)   // until: not asked again before this millis() (UINT32_MAX = until power-off)
const int AI_NM = 6;
AiModel AI_MODELS[AI_NM] = {{"gemini-3.8-flash", "3.8", 0, 1}, {"gemini-3.6-flash", "3.6", 0, 1}, {"gemini-3.5-flash-lite", "3.5 lite", 0, 0},
                            {"gemini-3.1-flash-lite", "3.1 lite", 0, 0}, {"gemma-4-31b-it", "Gemma", 0, 2}, {"gemini-4-hydrogen", "Hydrogen", 0, 1}};
const char *AI_FIND[AI_NM] = {"", "", "", "3.1-flash-lite", "gemma-4-31b", "hydrogen"};   // looked for in Google's model list (serial L)
int aiPick = 0;                                        // 0 = automatic, 1-3 = always that model
const char *AI_PICK[AI_NM + 1] = {"AUTO", "3.8 flash", "3.6 flash", "3.5 lite", "3.1 lite", "Gemma 31B", "Hydrogen"};
int aiModel = 0;                                       // the one that answered last
const char *aiModelName() { return AI_MODELS[aiModel].shown; }
bool aiTry(const String &q, int m);
bool aiQuestion(const String &q) {
  if (aiPick) {                                        // chosen by hand: only that one, tried again once when busy
    aiModel = aiPick - 1;
    if (aiTry(q, aiModel)) return true;
    if (aiHttp != 503) return false;
    delay(2500);
    return aiTry(q, aiModel);
  }
  // automatic: the light model first (fast, 500 a day); the flash ones only when it cannot answer
  static const int ORDER[3] = {2, 1, 0};
  bool any = false;
  for (int k = 0; k < 3; k++) {
    int m = ORDER[k];
    if (AI_MODELS[m].until && (AI_MODELS[m].until == UINT32_MAX || (int32_t)(AI_MODELS[m].until - millis()) > 0)) continue;
    any = true;
    if (aiTry(q, m)) { aiModel = m; return true; }
    if (AI_MODELS[m].kind == 0 && aiHttp == 503) { delay(2500); if (aiTry(q, m)) { aiModel = m; return true; } }   // busy: once more before the slow ones
    if (aiHttp != 429 && aiHttp != 503 && aiHttp != 404 && aiHttp != 500 && aiHttp != -1 && aiHttp != 400) return false;
  }
  if (!any) aiErr = "AI ไม่ว่างทุกรุ่น ลองใหม่ภายหลัง";
  return false;
}
// serial L: Google's list of models for this key; the names of the added models are taken from it and kept in NVS
void aiListModels() {
  if (!aiKey.length() || !aiNet()) { Serial.println("list: no Wi-Fi or key"); return; }
  NetworkClientSecure c;
  c.useBuiltinCACertBundle();
  c.setHandshakeTimeout(15);
  if (!c.connect(AI_HOST, 443, 15000)) { Serial.println("list: no link"); return; }
  String h = String("GET /v1beta/models?pageSize=1000 HTTP/1.0\r\nHost: ") + AI_HOST + "\r\nx-goog-api-key: " + aiKey + "\r\n\r\n";
  c.print(h); h = String();
  static const char PAT[] = "\"models/";
  String names, cur;
  int pi = 0; bool in = false;
  uint32_t t = millis();
  while (millis() - t < 20000 && (c.connected() || c.available())) {
    int ch = c.read();
    if (ch < 0) { delay(5); continue; }
    if (in) {
      if (ch == '"') { in = false; if (names.indexOf("," + cur + ",") < 0 && names.length() < 6000) names += "," + cur + ","; cur = ""; }
      else if (cur.length() < 60) cur += (char)ch;
      continue;
    }
    pi = ch == PAT[pi] ? pi + 1 : (ch == PAT[0] ? 1 : 0);
    if (!PAT[pi]) { in = true; pi = 0; }
  }
  c.stop();
  names.replace(",,", ",");
  Serial.println("models:" + names);
  for (int i = 3; i < AI_NM; i++) {
    String best;
    for (int a = 0, b; (b = names.indexOf(',', a + 1)) > 0; a = b) {
      String n = names.substring(a + 1, b);
      if (n.indexOf(AI_FIND[i]) >= 0 && n.indexOf("tts") < 0 && n.indexOf("image") < 0 && (!best.length() || n.length() < best.length())) best = n;
    }
    Serial.printf("%s -> %s\n", AI_MODELS[i].shown, best.length() ? best.c_str() : "(not in the list)");
    if (best.length()) { AI_MODELS[i].id = best; aiPrefs.putString((String("id") + i).c_str(), best); }
  }
}
bool aiLowOnly[AI_NM] = {true, false, false, false, false, true};   // 3.8 and Hydrogen refuse "minimal" thinking
bool aiRetryLow = false;
bool aiTry1(const String &q, int m);
void aiDump(int what);
bool aiTry(const String &q, int m) {                  // once more with "low" thinking when "minimal" was refused
  bool ok = aiTry1(q, m);
  if (!ok && aiRetryLow) { aiRetryLow = false; ok = aiTry1(q, m); }
  return ok;
}                     // 3.8 refuses "minimal" thinking (400): it gets "low" from the start
bool aiTry1(const String &q, int m) {
  aiErr = ""; aiRetryLow = false; aiHttp = 0;
  if (!aiSsid.length()) { aiErr = "ยังไม่ได้ตั้ง Wi-Fi"; return false; }
  if (!aiKey.length()) { aiErr = "ยังไม่ได้ใส่ API key"; return false; }
  if (aiUsed >= AI_MAX) { aiErr = "ครบจำนวนคำถามแล้ว"; return false; }
  uint32_t t0 = millis();
  if (!aiNet()) { aiErr = "ต่อ Wi-Fi ไม่ได้"; return false; }
  aiT[0] = millis() - t0;
  aiStep = 2; aiFrame(1);
  t0 = millis();
  String body;
  {
    aiJsonText = AI_MODELS[m].kind == 2;
    String pr = aiPrompt(q);
    if (!pr.endsWith(q)) { aiErr = "แรมไม่พอ"; return false; }
    body.reserve(pr.length() + 900);
    body = "{\"generationConfig\":{";
    if (AI_MODELS[m].kind == 1) { body += "\"thinkingConfig\":{\"thinkingLevel\":\""; body += aiLowOnly[m] ? "low" : "minimal"; body += "\"},"; }
    if (aiJsonText) body += "\"maxOutputTokens\":4000,\"temperature\":0.6},";
    else {
    body += "\"maxOutputTokens\":4000,\"temperature\":0.6,\"responseMimeType\":\"application/json\",\"responseSchema\":{\"type\":\"OBJECT\",\"properties\":{";
    if (aiChatMode) body += "\"reply\":{\"type\":\"STRING\"}},\"required\":[\"reply\"]}},";
    else body += "\"headline\":{\"type\":\"STRING\"},\"detail\":{\"type\":\"STRING\"},\"advice\":{\"type\":\"STRING\"},"
                 "\"asks\":{\"type\":\"ARRAY\",\"items\":{\"type\":\"STRING\"}}},\"required\":[\"headline\",\"detail\",\"advice\",\"asks\"]}},";
    }
    body += "\"contents\":[{\"parts\":[{\"text\":\"";
    for (char ch : pr) { if (ch == '"' || ch == '\\') { body += '\\'; body += ch; } else if ((uint8_t)ch < 32) body += ' '; else body += ch; }
    body += "\"}]}]}";
    if (body.length() < pr.length() || !body.endsWith("\"}]}]}")) { aiErr = "แรมไม่พอ"; return false; }
  }
  Serial.printf("body %u, heap %u, largest %u\n", body.length(), ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  String h = String("POST /v1beta/models/") + AI_MODELS[m].id + ":generateContent HTTP/1.1\r\nHost: " + AI_HOST +
             "\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + body.length() + "\r\nx-goog-api-key: " + aiKey + "\r\n\r\n";
  const size_t CAP = 8192;                             // the answer's room is taken before the secure link breaks the heap up
  char *ans = (char *)malloc(CAP);
  if (!ans) { aiErr = "แรมไม่พอ"; return false; }
  NetworkClientSecure c;
  c.useBuiltinCACertBundle();
  c.setHandshakeTimeout(15);
  if (!c.connect(AI_HOST, 443, 15000)) { free(ans); aiErr = "ต่อเซิร์ฟเวอร์ไม่ได้"; return false; }
  aiT[1] = millis() - t0;
  aiStep = 3; aiFrame(1);
  t0 = millis();
  bool ok = aiWriteAll(c, (const uint8_t *)h.c_str(), h.length()) && aiWriteAll(c, (const uint8_t *)body.c_str(), body.length());
  h = String(); body = String();
  aiUsed++;
  if (!ok) { free(ans); aiErr = "ส่งคำถามไม่สำเร็จ"; return false; }
  size_t an = 0;
  // a model chosen by hand is waited for up to 3 min (the rider can CANCEL); in AUTO a silent one is left sooner for the next
  uint32_t limit = aiPick ? 180000 : AI_MODELS[m].kind == 0 ? 30000 : 15000;
  bool cancel = false;
  uint32_t shown = millis();
  aiWaitFrom = t0;
  while (millis() - t0 < limit) {
    uint8_t skip[64];
    bool full = an >= CAP - 1;                         // the rest (thought signature) is read and dropped
    int n = c.available() ? (full ? c.read(skip, sizeof skip) : c.read((uint8_t *)ans + an, CAP - 1 - an)) : 0;
    if (n > 0) { if (!full) an += n; }
    else if (!c.connected()) break;
    else delay(10);
    if (!an && aiChatMode) {                           // nothing back yet: the seconds on screen, CANCEL under the card
      int x, y;
      if (aiTouch(x, y) && y >= 250 && y < TAB_Y - 2) { cancel = true; break; }
      int k = aiSerial();
      if (k == 'x') { cancel = true; break; }
      if (k == 'd') aiDump(4);
      if (millis() - shown >= 1000) { shown = millis(); aiFrameRows(4, 40, 250); }
    }
  }
  ans[an] = 0;
  c.stop();
  aiWaitFrom = 0;
  if (cancel) { free(ans); aiHttp = -2; aiErr = "ยกเลิกแล้ว"; Serial.println("cancelled"); return false; }
  aiT[2] = millis() - t0;
  aiHttp = -1;                                         // no answer at all
  sscanf(ans, "HTTP/%*s %d", &aiHttp);
  String inner;
  char *hd = strstr(ans, "\r\n\r\n");
  if (hd) {
    // chunked answers: the size lines between the chunks are taken out
    char *b = hd + 4;
    *hd = 0;
    bool chunked = strcasestr(ans, "transfer-encoding: chunked") != nullptr;
    if (chunked) {
      char *src = b, *dst = b, *end = ans + an;
      while (src < end) {
        char *e; long n = strtol(src, &e, 16);
        if (n <= 0 || e == src) break;
        src = strchr(e, '\n'); if (!src) break; src++;
        n = min<long>(n, end - src);
        memmove(dst, src, n); dst += n; src += n + 2;
      }
      *dst = 0;
    }
    char *t = strstr(b, "\"text\":");
    if (t && aiJsonText) for (char *u = t; (u = strstr(u + 1, "\"text\":")); ) t = u;   // Gemma: the last text part is the answer
    if (t) { const char *p = strchr(t + 7, '"'); if (p) inner = aiStr(p); }
  }
  if (aiHttp == 429) AI_MODELS[m].until = strstr(ans, "PerDay") || (hd && strstr(hd + 1, "PerDay")) ? UINT32_MAX : max<uint32_t>(1, millis() + 60000);
  else if (aiHttp == 404) AI_MODELS[m].until = UINT32_MAX;
  else if (aiHttp == 503 || aiHttp == 500 || aiHttp == -1) AI_MODELS[m].until = AI_MODELS[m].kind == 0 ? 0 : max<uint32_t>(1, millis() + 300000);   // busy: left alone for 5 min
  if (aiHttp != 200 && hd) { const char *g = strstr(hd + 1, "\"message\":"); if (g) Serial.printf("server: %.160s\n", g); }
  bool noMin = aiHttp == 400 && AI_MODELS[m].kind == 1 && !aiLowOnly[m] && strstr(hd ? hd + 1 : ans, "hinking");
  free(ans);
  if (noMin) { aiLowOnly[m] = true; Serial.println("minimal thinking refused, low instead"); aiRetryLow = true; aiErr = "AI ปฏิเสธ ลองใหม่"; return false; }
  Serial.printf("%s ", AI_MODELS[m].id.c_str());
  Serial.printf("http %d, wifi %lu tls %lu answer %lu ms, %u bytes, heap %u, stack %u\n", aiHttp, (unsigned long)aiT[0], (unsigned long)aiT[1],
                (unsigned long)aiT[2], (unsigned)an, ESP.getFreeHeap(), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  if (aiHttp == 503) { aiErr = "AI คนใช้เยอะ ลองใหม่"; return false; }
  if (aiHttp == 429 && aiPick) { aiErr = String("โควตา ") + AI_MODELS[m].shown + " หมด เลือกรุ่นอื่นได้"; return false; }
  if (aiHttp == 429) { aiErr = "โควตาหมด รอสักครู่"; return false; }
  if (aiHttp == -1 && aiPick) { aiErr = String(AI_MODELS[m].shown) + " ไม่ตอบใน 3 นาที"; return false; }
  if (aiHttp == -1) { aiErr = "AI ไม่ตอบ ลองใหม่"; return false; }
  if (aiHttp != 200) { aiErr = "เซิร์ฟเวอร์ตอบ " + String(aiHttp); return false; }
  if (aiChatMode) {
    aiReply = aiField(inner, "reply");
    aiReply.trim();
    String core = aiReply; core.replace(".", ""); core.replace("|", ""); core.replace("\u2026", ""); core.trim();
    if (core.length() < 2) { aiErr = "AI ตอบไม่ครบ ลองใหม่"; Serial.println("reply was only dots: " + aiReply); return false; }   // a small model copied the "..." of the format
    aiArabic(aiReply); aiSpace(aiReply);
    String plain = aiReply;
    plain.replace("|", "");
    aiNumBad = !aiNumbersOk(plain, aiTrip + " " + aiLive + " " + q + " " + aiTalk() + " 110");
    Serial.println("Q " + q); Serial.println("A " + plain); Serial.println(aiNumBad ? "numbers not in the data" : "numbers ok");
    return true;
  }
  String a = aiField(inner, "headline"), d = aiField(inner, "detail"), v = aiField(inner, "advice");
  if (!a.length() || !d.length()) { aiErr = "คำตอบไม่ครบ ลองใหม่"; return false; }
  aiArabic(a); aiArabic(d); aiArabic(v);
  aiSpace(a); aiSpace(d); aiSpace(v);
  aiHead = a; aiBody = d; aiTip = v; aiLastQ = q;
  Serial.println("marks " + String(a.indexOf('|') >= 0 ? "yes" : "no"));
  String plain = aiHead + " / " + aiBody + " / " + aiTip;   // without the word marks: the log and the next question
  plain.replace("|", "");
  aiSaid = plain;
  aiNumBad = !aiNumbersOk(plain, aiTrip + " " + aiLive + " " + q + " 110");
  if (aiNumBad) Serial.println("numbers not in the data");
  for (auto &s : aiAsk) s = "";
  int i = inner.indexOf("\"asks\"");
  if (i >= 0) {
    const char *p = strchr(inner.c_str() + i, '[');
    for (int k = 0; p && k < 3; k++) { while (*p && *p != '"' && *p != ']') p++; if (*p != '"') break; aiAsk[k] = aiStr(p); aiAsk[k].replace("|", ""); }
  }
  Serial.println("Q " + q); Serial.println("A " + aiSaid);
  for (auto &s : aiAsk) Serial.println("? " + s);
  return true;
}

// ------------------------------------------------------------------ screens: 0 menu, 1 working, 2 answer, 3 error
AiBox aiMenuBox(int i) {                               // 0-6 topics, 7 character, 8 Wi-Fi, 9 leave
  if (i < 6) return {6 + i % 2 * 116, 116 + i / 2 * 40, 112, 36};
  if (i == 6) return {6, 236, 112, 36};
  if (i == 7) return {122, 236, 112, 36};
  return {6 + (i - 8) * 116, 278, 112, 36};
}
AiBox aiTalkBox() { return {6, 76, 228, 36}; }
AiBox aiPickBox() { return {122, 43, 112, 27}; }
AiBox aiAnsBox(int i) { return i < 3 ? AiBox{6, 206 + i * 28, 228, 26} : AiBox{6, 291, 228, 26}; }   // follow-ups, back
// a card-style button; the main one (edge and text in the main colour) is filled like a lit pill
void aiButton(AiBox b, const String &t, uint16_t edge, uint16_t col) {
  bool main = edge == CH_OR && col == CH_OR;
  uint16_t fill = main ? CH_OR : CH_BOX, ink = main ? CH_BG : col;
  aiShape(b.x, b.y, b.w, b.h, main ? CH_OR : edge, fill);
  String s = t;
  bool cut = false;
  while (!aiAscii(s.c_str()) && s.length() && thWidth(s.c_str()) > b.w - (cut ? 22 : 10)) {   // too long: shortened by whole letters
    int n = s.length() - 1;
    while (n > 0 && ((uint8_t)s[n] & 0xC0) == 0x80) n--;
    s.remove(n); cut = true;
  }
  if (cut) s += "..";
  aiLabel(s.c_str(), b.x + b.w / 2, b.y + b.h / 2 + 5, ink, fill);
}
AiBox aiSetRow(int i) { return {12, 70 + i * 58, 216, 52}; }   // settings: model, character, Wi-Fi and key
// a small picture for each setting row, amber on a tinted tile: a chip, a face, Wi-Fi waves
void aiSetIcon(int i, int x, int y, uint16_t cb) {
  uint16_t tile = lerp565(cb, C_AMBER, 0.18f), c = C_AMBER;
  FRR(x, y, 32, 32, RADI(6), tile);
  int cx = x + 16, cy = y + 16;
  if (i == 0) {
    DRR(cx - 8, cy - 8, 16, 16, 2, c); FR(cx - 4, cy - 4, 8, 8, c);
    for (int k = -1; k <= 1; k++) { FR(cx - 12, cy + k * 5 - 1, 3, 2, c); FR(cx + 10, cy + k * 5 - 1, 3, 2, c); FR(cx + k * 5 - 1, cy - 12, 2, 3, c); FR(cx + k * 5 - 1, cy + 10, 2, 3, c); }
  } else if (i == 1) {
    DC(cx, cy, 11, c); DC(cx, cy, 10, c);
    DC(cx, cy + 1, 6, c); FR(cx - 7, cy - 6, 15, 8, tile);   // the smile: the lower half of a circle
    FC(cx - 4, cy - 3, 2, c); FC(cx + 4, cy - 3, 2, c);
  } else {
    int ox = cx, oy = y + 26;                            // three arcs in a 90 degree fan above a dot
    for (int py = y + 4; py < oy; py++)
      for (int px = x + 4; px < x + 28; px++) {
        int dx = px - ox, dy = oy - py;
        if (abs(dx) > dy) continue;
        float d = sqrtf(dx * dx + dy * dy);
        for (int r = 6; r <= 18; r += 6) if (d >= r - 1.3f && d <= r + 0.7f) { G->drawPixel(px, py - OY, c); break; }
      }
    FC(ox, oy - 1, 2, c);
  }
}
void aiPaint(int what) {
  if (what >= 6) { if (aiExtraPaint) aiExtraPaint(); return; }
  if (what == 1 && aiChatMode) what = 4;
  if (what == 4) chatPaint();
  if (what == 0) { card(4, 40, 232, 208, nullptr); txt(u8g2_font_helvB10_tr, C_TITLE, "AI SETTINGS", 14, 59, -1); aiButton({6, 252, 228, 36}, "BACK", CH_EDGE, C_TITLE); }
  if (what == 4) { chatBars(); return; }
  if (what == 5) { kbPaint(); return; }
  if (what == 0) {
    static const char *L[2] = {"AI MODEL", "PERSONALITY"};   // Wi-Fi and the API key: SETTINGS > WI-FI / AI
    static const char *MOOD_SUB[3] = {"FRIENDLY ANSWERS", "PLAYFUL ANSWERS", "SHORT, TECHNICAL"};
    for (int i = 0; i < 2; i++) {
      AiBox r = aiSetRow(i);
      card(r.x, r.y, r.w, r.h, nullptr);
      uint16_t cb = aiCardBg();
      aiSetIcon(i, r.x + 8, r.y + 10, cb);
      txt(u8g2_font_helvB10_tr, C_TITLE, L[i], r.x + 50, r.y + 23, -1);
      const char *sub = i == 0 ? (aiPick ? "ALWAYS THIS ONE" : "3.5 LITE FIRST") : MOOD_SUB[aiMood];
      txt(u8g2_font_helvB08_tr, C_DIM, sub, r.x + 50, r.y + 40, -1);
      const char *v = i == 0 ? AI_PICK[aiPick] : AI_MOOD[aiMood];
      int pw = txtW(u8g2_font_helvB08_tr, v) + 14, px = r.x + r.w - 20 - pw;   // the value in a filled pill
      FRR(px, r.y + 9, pw, 18, RADI(9), C_AMBER);
      txt(u8g2_font_helvB08_tr, CH_BG, v, px + pw / 2, r.y + 22, 0);
      txt(u8g2_font_helvB10_tr, C_DIM, ">", r.x + r.w - 8, r.y + 31, 1);
    }
  } else if (what == 1) {
    static const char *S[4] = {"", "กำลังต่อเน็ต", "กำลังติดต่อ AI", "ช่างกำลังคิด"};
    for (int i = 1; i <= 3; i++) {
      uint16_t c = i < aiStep ? CH_GR : i == aiStep ? CH_OR : CH_EDGE;
      FRR(50, 100 + i * 36, 14, 14, 7, c);
      thText(S[i], 76, 112 + i * 36, c, CH_BG);
    }
  } else if (what == 2) {
    int y = 62;
    y += 22 * thWrap(aiHead.c_str(), 10, y, 222, 22, 2, CH_OR, CH_BG);
    int left = (198 - y) / 22 + 1, tip = thWrap(aiTip.c_str(), 10, 0, 222, 22, 3, 0, 0, false);
    tip = min(tip, 2);
    y += 22 * thWrap(aiBody.c_str(), 10, y, 222, 22, max(1, left - tip), CH_TX, CH_BG);
    if (aiNumBad) thText("มีตัวเลขไม่ตรงข้อมูล", 10, 198, CH_RED, CH_BG);
    else thWrap(aiTip.c_str(), 10, y, 222, 22, max(0, min(tip, (198 - y) / 22 + 1)), CH_GR, CH_BG);
    for (int i = 0; i < 3; i++) if (aiAsk[i].length()) aiButton(aiAnsBox(i), aiAsk[i], CH_OR, CH_TX);
    aiButton(aiAnsBox(3), "กลับ", CH_EDGE, CH_DIM);
  } else {
    thWrap(aiErr.c_str(), 10, 110, 222, 24, 3, CH_RED, CH_BG);
    aiButton(aiAnsBox(2), "ลองใหม่", CH_OR, CH_TX);
    aiButton(aiAnsBox(3), "กลับ", CH_EDGE, CH_DIM);
  }
}
void aiBars() {                                        // the gauge's own logo bar and tab bar, over the page
  if (OY < HEAD_H) { FR(0, 0, SW, HEAD_H, C_BG); drawHeader(); }
  if (OY + BAND > TAB_Y) { FR(0, TAB_Y, SW, SH - TAB_Y, C_BG); drawTabs(); }
}
void aiDump(int what) {                                // the screen as raw RGB565 over Serial (tests)
  Serial.print("\nDUMP\n"); Serial.flush();
  for (int b = 0; b < SH / BAND; b++) {
    OY = b * BAND;
    cv->moveTo(0, OY); cv->fillScreen(CH_BG);
    aiPaint(what);
    aiBars();
    Serial.write((const uint8_t *)cv->getFramebuffer(), SW * BAND * 2);
  }
  Serial.flush();
}
void aiFrameRows(int what, int y0, int y1) {
  for (int b = 0; b < SH / BAND; b++) {
    OY = b * BAND;
    if (OY + BAND <= y0 || OY >= y1) continue;
    cv->moveTo(0, OY);
    cv->fillScreen(CH_BG);
    aiPaint(what);
    aiBars();
    cv->flush();
  }
}
void aiFrame(int what) { aiFrameRows(what, 0, SH); }
static bool aiIn(AiBox b, int x, int y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }

// the AI settings card: model and character (Wi-Fi and key are in SETTINGS); BACK (or a tab) leaves. From the chat and from SETTINGS
static void aiSetMenu() {
    aiFrame(0);
    for (;;) {
      int x, y, act = -1;                              // 0 model, 1 character, 3 back
      if (aiTap(x, y)) {
        if (y >= 250 && y < TAB_Y - 2) act = 3;           // BACK under the card
        for (int i = 0; i < 2; i++) if (aiIn(aiSetRow(i), x, y)) act = i;
      }
      int k = aiSerial();
      if (k == 'o') act = 0; else if (k == 'p') act = 1; else if (k == 'q') act = 3;
      else if (k == 'd') { aiDump(0); aiFrame(0); }
      else if (k == 'L') { aiListModels(); aiFrame(0); }
      if (aiExitTo >= 0) break;
      if (act < 0) { delay(15); continue; }
      if (act == 3) break;
      if (act == 0) { aiPick = (aiPick + 1) % (AI_NM + 1); aiPrefs.putUChar("model", aiPick); aiModel = aiPick ? aiPick - 1 : 2; }
      if (act == 1) { aiMood = (aiMood + 1) % 3; aiPrefs.putUChar("mood", aiMood); }
      aiFrame(0);
    }
}

// the chat page ("กลับ" there leaves); its "ตั้งค่า" button: model, character, Wi-Fi and key. chatFirst is kept for the call
void aiChat(bool chatFirst) {
  aiMood = constrain((int)aiPrefs.getUChar("mood", 0), 0, 2);
  aiPick = constrain((int)aiPrefs.getUChar("model", 0), 0, AI_NM);
  aiModel = aiPick ? aiPick - 1 : 2;                   // shown in the header before the first answer
  for (int i = 3; i < AI_NM; i++) { String v = aiPrefs.getString((String("id") + i).c_str(), ""); if (v.length()) AI_MODELS[i].id = v; }
  aiLastQ = "";
  if (recOn && ecuN) ecuFlush();                       // rides being recorded: nothing is logged while this page is open
  aiSnapshot();
  static char chatWhen[24] = "";                       // a different ride than last time: start a clean chat
  if (strcmp(chatWhen, aiTripWhen)) {
    for (auto &m : aiMsg) m.t = "";
    aiMsgs = 0; aiErr = ""; aiRetryQ = ""; aiScroll = 0;
    snprintf(chatWhen, sizeof chatWhen, "%s", aiTripWhen);
  }
  Serial.println("TRIP " + aiTrip); Serial.println("LIVE " + aiLive);
  void mapBgWait(); mapBgWait();                       // the map task may still be reading into mapBuf
  free(mapBuf); mapBuf = nullptr; mapLoaded = false;
  while (aiTalkPage()) aiSetMenu();                    // "ตั้งค่า" on the chat page: settings, then the chat again
leave:
  aiLinkOn();
  mapBuf = (uint8_t *)malloc(MAP_BYTES);
  Serial.printf("left, map buffer %s, heap %u\n", mapBuf ? "back" : "LOST", ESP.getFreeHeap());
}
