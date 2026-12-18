#pragma once
// Thai / English keyboard on the screen and the typed chat (included from ai_chat.h before aiPaint).
// Keys are small for a finger: while held, the key under the finger is shown large above it; slide to correct, lift to type.
// Serial: @x y<newline> = a tap there, ~x y0 y1<newline> = a drag, d = screen dump (tests over USB).

// ------------------------------------------------------------------ touch (real, or from Serial)
int vtX, vtY, vtY1 = -1; uint32_t vtUntil = 0, vtFrom = 0;
bool aiTouch(int &x, int &y) {
  if ((int32_t)(vtUntil - millis()) > 0) {
    x = vtX; y = vtY;
    if (vtY1 >= 0) y = vtY + (vtY1 - vtY) * (int)(millis() - vtFrom) / (int)(vtUntil - vtFrom);
    return true;
  }
  return touchAt(x, y);
}
int aiSerial() {
  static char b[20]; static int n = -1;                // inside "@x y" while n >= 0
  if ((int32_t)(millis() - vtUntil) < 120) return -1;  // a tap is still down or just lifted
  while (Serial.available()) {
    int k = Serial.read();
    static bool drag;
    if (n < 0) { if (k == '@' || k == '~') { n = 0; drag = k == '~'; continue; } return k; }
    if (k != '\n') { if (n < 19) b[n++] = (char)k; continue; }
    b[n] = 0; n = -1;
    int x = 0, y = 0, y1 = -1;
    if (sscanf(b, "%d %d %d", &x, &y, &y1) < 2) continue;
    vtX = constrain(x, 0, SW - 1); vtY = constrain(y, 0, SH - 1);
    vtY1 = drag && y1 >= 0 ? constrain(y1, 0, SH - 1) : -1;
    vtFrom = millis();
    vtUntil = millis() + (vtY1 >= 0 ? 400 : 180);      // long enough for the dash loop to see it
    return -1;                                         // one tap at a time: the next waits for this one to end
  }
  return -1;
}

// ------------------------------------------------------------------ keyboard
const char *KB_ROWS[5][4] = {
  {"ภถุึคตจขชๆ", "ไำพะัีรนยบล", "ฟหกดเ้่าสวง", "ผปแอิืทมใฝ"},
  {"-/ู฿!%:+=ฃ", "\"ฎฑธํ๊ณฯญฐฅ", "ฤฆฏโฌ็๋ษศซ.", "()ฉฮฺ์?ฒฬฦ"},
  {"1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.?"},
  {"!@#$%&*()-", "QWERTYUIOP", "ASDFGHJKL\"", "ZXCVBNM:;/"},
  {"1234567890", "-/:;()฿&@\"", ".,?!'+*=#%", "_<>[]{}^~$"}};
const int KB_Y = 106, KB_H = 30;                       // five rows, then BACK and SEND above the tab bar
const int KB_BOT = KB_Y + 5 * KB_H + 2;                // 258: BACK and SEND
bool kbThai = true, kbShift = false, kbNum = false;
int kbDown = -1;                                       // key under the finger: row * 16 + column, row 4 = the bottom row
bool kbFull = false;
String aiDraft;
const int AI_TYPE_MAX = 120;                           // letters in one question
const int KB_FN_X[6] = {0, 30, 64, 104, 190, 240};       // shift, language, 123, space, delete
int kbLayer() { return kbNum ? 4 : (kbThai ? 0 : 2) + (kbShift ? 1 : 0); }
int u8Len(const char *s) { int n = 0; for (; *s; s++) n += ((uint8_t)*s & 0xC0) != 0x80; return n; }
uint32_t kbChar(int key) {
  if (key < 0 || key >= 64) return 0;
  const char *p = KB_ROWS[kbLayer()][key >> 4];
  uint32_t c = 0;
  for (int i = 0; i <= (key & 15) && *p; i++) c = thNext(p);
  return c;
}
int kbHit(int x, int y) {
  if (y < KB_Y || y >= TAB_Y - 2) return -1;
  if (y >= KB_BOT - 2) return x < 98 ? 70 : 69;         // BACK, SEND
  int r = min(4, (y - KB_Y) / KB_H);
  if (r == 4) { for (int i = 0; i < 5; i++) if (x < KB_FN_X[i + 1]) return 64 + i; return 68; }
  int n = u8Len(KB_ROWS[kbLayer()][r]);
  return r * 16 + min(n - 1, x * n / SW);
}
static bool thMark(uint32_t c) { return thUpper(c) || thTone(c) || thLower(c); }
// one letter centred on cx, scale 1 or 2; vowel and tone marks sit on a dim "o ang"
void kbGlyph(uint32_t c, int cx, int base, int sc, uint16_t col, uint16_t bg) {
  const ThGlyph *g = thGlyph(c), *o = thGlyph(0xE2D);
  bool m = thMark(c);
  int w = m ? o->adv : g->adv + (c == 0xE33 ? 3 : 0), x = cx - w * sc / 2;
  auto put = [&](const ThGlyph *q, int px, uint16_t cc) {
    const uint8_t *d = TH_DATA + q->off;
    for (int i = 0, n = q->w * q->h; i < n; i++) {
      uint8_t a = (i & 1) ? d[i >> 1] & 15 : d[i >> 1] >> 4;
      if (a) FR(px + (q->x + i % q->w) * sc, base + (q->y + i / q->w) * sc, sc, sc, a == 15 ? cc : lerp565(bg, cc, a / 15.0f));
    }
  };
  if (m) { put(o, x, lerp565(bg, col, 0.35f)); put(g, x + o->adv * sc, col); }
  else put(g, x + (c == 0xE33 ? 3 * sc : 0), col);
}
void aiButton(AiBox b, const String &t, uint16_t edge, uint16_t col);
int aiExitTo = -1;                                     // a tab or the logo was tapped: the page to open after the AI
// under the gauge's logo bar: BACK on the left, the page title next to it, a line at y 70
// every AI page sits in a card like the RIDE and SENSORS tabs; its title row: a BACK pill, then the title
AiBox aiBackBox() { return {10, 44, 66, 20}; }
bool aiBackHit(int x, int y) { return x < 84 && y >= HEAD_H && y < 70; }
uint16_t aiCardBg() { return cardStyle == 1 || cardStyle == 3 ? TH->pillOff : C_BG; }   // inside a card
// a box in the look picked in SETTINGS > LOOK: cut corners (bevel) or rounded
void aiShape(int x, int y, int w, int h, uint16_t edge, uint16_t fill) {
  if (cardStyle == 3) bevelBox(x, y, w, h, min(8, h / 3), edge, fill, true);
  else { FRR(x, y, w, h, RADI(6), fill); DRR(x, y, w, h, RADI(6), edge); }
}
// the inside of card(x, y, w, h) between rows y0 and y1, without its outline (the chat scrolls under the title row)
void aiCardFill(int x, int y, int w, int h, int y0, int y1, uint16_t f) {
  for (int r = max(y0, y + 1) - y; r < min(y1, y + h - 1) - y; r++) {
    int c = cardStyle == 3 ? 8 : 0;
    int l = r < c ? x + c - r + 1 : x + 1, rr = r > h - 1 - c ? x + w - 2 - (r - (h - 1 - c)) : x + w - 2;
    if (rr >= l) HL(l, y + r, rr - l + 1, f);
  }
}
void aiPill(AiBox b, const char *t, bool lit) {        // like the pills on the ANALYSIS tab
  FRR(b.x, b.y, b.w, b.h, 10, lit ? C_AMBER : C_OFF);
  txt(u8g2_font_helvB08_tr, lit ? C_BG : C_TITLE, t, b.x + b.w / 2, b.y + 14, 0);
}
// the logo bar and the tab bar stay on every AI page; true = one of them was tapped (aiExitTo set)
bool aiBarTap(int x, int y) {
  if (y >= TAB_Y - 2) { aiExitTo = constrain(x / TAB_W, 0, N_TABS - 1); return true; }
  return false;
}
void aiBackBtn() {
  AiBox b = aiBackBox();
  FRR(b.x, b.y, b.w, b.h, 10, C_OFF);
  int cx = b.x + 10, cy = b.y + b.h / 2;
  for (int d = 0; d < 2; d++) {                        // a chevron two pixels thick
    G->drawLine(cx + 5 + d, cy - 5 - OY, cx + d, cy - OY, CH_OR);
    G->drawLine(cx + d, cy - OY, cx + 5 + d, cy + 5 - OY, CH_OR);
  }
  txt(u8g2_font_helvB08_tr, C_TITLE, "BACK", b.x + 22, cy + 4, -1);
}
void kbPaint() {
  // the text being typed: the last 3 lines
  card(4, 40, 232, 62, nullptr);
  uint16_t cb = aiCardBg();
  if (!aiDraft.length()) thText(kbThai ? "พิมพ์คำถาม..." : "Type here...", 14, 64, CH_DIM, cb);
  else {
    String s = aiDraft + "_";
    const char *p = s.c_str();
    while (thWrap(p, 0, 0, 200, 22, 9, 0, 0, false) > 2) { thNext(p); while (*p && thMark([&] { const char *q = p; return thNext(q); }())) thNext(p); }
    thWrap(p, 14, 62, 200, 21, 2, CH_TX, cb);
  }
  char t[16]; snprintf(t, sizeof t, "%d/%d", u8Len(aiDraft.c_str()), AI_TYPE_MAX);
  txt(u8g2_font_helvB08_tr, kbFull ? CH_RED : CH_DIM, t, 228, 96, 1);
  for (int r = 0; r < 4; r++) {
    const char *p = KB_ROWS[kbLayer()][r];
    int n = u8Len(p), y = KB_Y + r * KB_H;
    if (y + KB_H <= OY || y >= OY + BAND) continue;
    for (int i = 0; i < n; i++) {
      uint32_t c = thNext(p);
      int x0 = i * SW / n, x1 = (i + 1) * SW / n;
      bool on = kbDown == r * 16 + i;
      uint16_t bg = on ? CH_OR : CH_BOX;
      FRR(x0 + 1, y + 1, x1 - x0 - 2, KB_H - 2, 4, bg);
      kbGlyph(c, (x0 + x1) / 2, y + 21, 1, on ? CH_BG : CH_TX, bg);
    }
  }
  const char *L[5] = {kbShift ? "^^" : "^", kbThai ? "EN" : "TH", kbNum ? "ABC" : "123", "SPACE", "DEL"};
  for (int i = 0; i < 5; i++) {
    int x0 = KB_FN_X[i], w = KB_FN_X[i + 1] - x0, y = KB_Y + 4 * KB_H;
    bool on = kbDown == 64 + i || (i == 0 && kbShift) || (i == 2 && kbNum);
    uint16_t bg = on ? CH_OR : C_OFF;
    FRR(x0 + 1, y + 1, w - 2, KB_H - 2, 4, bg);
    aiLabel(L[i], x0 + w / 2, y + 20, on ? CH_BG : CH_TX, bg);
  }
  aiButton({6, KB_BOT, 88, TAB_Y - 4 - KB_BOT}, "BACK", CH_EDGE, C_TITLE);
  aiButton({100, KB_BOT, 134, TAB_Y - 4 - KB_BOT}, "SEND", CH_OR, CH_OR);
  uint32_t c = kbChar(kbDown);
  if (c) {                                             // the large letter above the finger
    int r = kbDown >> 4, n = u8Len(KB_ROWS[kbLayer()][r]), cx = (2 * (kbDown & 15) + 1) * SW / (2 * n);
    int bx = constrain(cx - 25, 0, SW - 50), by = KB_Y + r * KB_H - 62;
    FRR(bx, by, 50, 58, 8, CH_OR); FRR(bx + 2, by + 2, 46, 54, 7, CH_BG);
    kbGlyph(c, bx + 25, by + 41, 2, CH_TX, CH_BG);
  }
}
void aiFrame(int what);
void aiFrameRows(int what, int y0, int y1);            // only the bands between
void aiDump(int what);
void kbBack() {
  int n = aiDraft.length();
  if (!n) return;
  n--;
  while (n > 0 && ((uint8_t)aiDraft[n] & 0xC0) == 0x80) n--;
  aiDraft.remove(n);
}
// true = send aiDraft, false = back (the draft is kept)
bool aiType() {
  kbDown = -1; kbShift = false; kbNum = false; kbFull = false;
  aiFrame(5);
  int x, y;
  while (aiTouch(x, y)) delay(10);                     // the finger that opened the page
  bool down = false, del = false, top = false;
  uint32_t up = 0, t0 = 0, rep = 0;
  int cand = -1, same = 0;
  for (;;) {
    int k = aiSerial();
    if (k == 'd') { aiDump(5); aiFrame(5); }
    else if (k == 'q') return false;
    if (aiTouch(x, y)) {
      int h = kbHit(x, y);
      up = 0;
      if (!down) { down = true; cand = -2; same = 0; t0 = millis(); rep = 0; del = false; top = false; }
      if (h == cand) same++; else { cand = h; same = 1; }
      if (same >= 2) {                                 // one odd sample does not move the key
        top = h < 0;
        if (h != kbDown) { Serial.printf("kb down %d at %d,%d\n", h, x, y); int was = kbDown; kbDown = h; aiFrameRows(5, KB_Y - 64 + KB_H * (min(was < 0 || was >= 64 ? 4 : was >> 4, h < 0 || h >= 64 ? 4 : h >> 4)), SH); }
      }
      if (kbDown == 68 && millis() - t0 > 500 && millis() - rep > 140) { rep = millis(); del = true; kbBack(); kbFull = false; aiFrameRows(5, 40, KB_Y); }
    } else if (down) {
      if (!up) up = millis();
      if (millis() - up >= 30) {                       // really lifted
        down = false;
        int key = kbDown;
        Serial.printf("kb up %d\n", key);
        kbDown = -1;
        if (key < 0) { if (aiBarTap(x, y)) return false; continue; }
        if (key == 70) return false;                   // BACK: the draft is kept
        uint32_t c = kbChar(key);
        if (c) {
          kbFull = u8Len(aiDraft.c_str()) >= AI_TYPE_MAX;
          if (!kbFull) aiUtf8(aiDraft, c);
          kbShift = false;
        } else if (key == 64) kbShift = !kbShift && !kbNum;
        else if (key == 65) { kbThai = !kbThai; kbShift = kbNum = false; }
        else if (key == 66) { kbNum = !kbNum; kbShift = false; }
        else if (key == 67) { if (u8Len(aiDraft.c_str()) < AI_TYPE_MAX && aiDraft.length()) aiDraft += ' '; }
        else if (key == 68) { if (!del) kbBack(); kbFull = false; }
        else if (key == 69) {
          String s = aiDraft; s.trim();
          if (s.length()) { aiDraft = s; return true; }
        }
        aiFrame(5);
        Serial.printf("kb draft %u bytes\n", aiDraft.length());
      }
    }
    delay(6);
  }
}

// ------------------------------------------------------------------ chat
struct AiMsg { bool me, bad; String t; int h; };
const int MSG_N = 16;                                  // kept until power-off or "clear"
AiMsg aiMsg[MSG_N];
int aiMsgs = 0, aiScroll = 0, aiTotal = 0;             // scroll = pixels up from the newest
bool aiChatMode = false, aiBusy = false;
uint32_t aiWaitFrom = 0;                              // when the question went out (0 = not waiting)
String aiReply;
const int CT_TOP = 76, CT_BOT = 244;                  // inside the chat card, under its title row                  // between the title line and the buttons
void aiMsgAdd(bool me, const String &t, bool bad) {
  if (aiMsgs == MSG_N) { for (int i = 1; i < MSG_N; i++) aiMsg[i - 1] = aiMsg[i]; aiMsgs--; }
  AiMsg &m = aiMsg[aiMsgs++];
  m.me = me; m.bad = bad; m.t = t;
  m.h = 22 * thWrap(t.c_str(), 0, 0, 186, 22, 40, 0, 0, false) + 12 + (bad ? 22 : 0);
}
String aiRetryQ;                                      // the question that failed (its bubble stays): RESEND asks it again
AiBox aiRetryBox = {0, -100, 0, 0};                   // where RESEND was drawn last (screen y)
int aiTail() { return aiBusy ? 38 : aiErr.length() ? (aiRetryQ.length() ? 76 : 38) : 0; }
// a failed question left in the talk: taken out when something else is asked, the talk is cleared or left
void aiDropFailed() {
  if (aiRetryQ.length() && aiMsgs && aiMsg[aiMsgs - 1].me) { aiMsgs--; aiMsg[aiMsgs].t = ""; }
  aiRetryQ = "";
}
int aiScrollMax() { int h = aiTail(); for (int i = 0; i < aiMsgs; i++) h += aiMsg[i].h + 6; aiTotal = h; return max(0, h - (CT_BOT - CT_TOP)); }
AiBox aiCtBox(int i) { static const int X[4] = {6, 78, 146, 238}; return {X[i], 252, X[i + 1] - X[i] - 4, 36}; }   // BACK, CLR, TYPE   // back, up, down, type
AiBox aiMenuBtn() { return {144, 40, 90, 26}; }      // SETTINGS in the card's title row, a button like BACK
bool aiPillHit(AiBox b, int x, int y) { return x >= b.x - 3 && x < b.x + b.w + 3 && y >= HEAD_H && y < 70; }   // SETTINGS in the top right corner
extern int aiStep;
const char *aiModelName();                            // ai_chat.h
void chatPaint() {
  int mx = aiScrollMax();
  aiScroll = constrain(aiScroll, 0, mx);
  int y = mx ? CT_BOT - aiTotal + aiScroll : CT_TOP + 4;
  uint16_t cb = CH_BG;                                 // the chat card is an outline on the background, like the TRIPS list
  if (!aiMsgs && !aiTail()) {
    String w = aiTripWhen[0] ? String("พิมพ์ถามได้ทุกเรื่อง AI เห็นค่ารถจากทริป ") + aiTripWhen + (aiTripFile[0] ? "" : " (ล่าสุด)")
                             : String("พิมพ์ถามได้ทุกเรื่อง AI เห็นค่ารถจากทริปล่าสุด");
    thWrap(w.c_str(), 14, 140, 210, 24, 3, CH_TX, cb);
  }
  for (int i = 0; i < aiMsgs; i++) {
    AiMsg &m = aiMsg[i];
    if (y + m.h > OY && y < OY + BAND && y + m.h > CT_TOP && y < CT_BOT) {
      int x = m.me ? 26 : 10;
      uint16_t bg = m.me ? CH_ME : TH->pillOff;        // the AI's bubbles: the card colour, like a trip row
      aiShape(x, y, 200, m.h, m.me ? CH_ME : C_BORD, bg);
      int n = thWrap(m.t.c_str(), x + 8, y + 21, 186, 22, 40, CH_TX, bg);
      if (m.bad) thText("มีตัวเลขนอกข้อมูลรถ", x + 8, y + 21 + n * 22, CH_RED, bg);
    }
    y += m.h + 6;
  }
  if (aiBusy) {
    static const char *S[4] = {"รอสักครู่", "กำลังต่อเน็ต..", "กำลังติดต่อ AI..", "AI กำลังคิด.."};
    String s = S[constrain(aiStep, 0, 3)];
    if (aiStep == 3 && aiWaitFrom) s += " " + String((millis() - aiWaitFrom) / 1000) + " วิ";
    aiShape(10, y, 200, 32, C_BORD, TH->pillOff); thText(s.c_str(), 18, y + 22, CH_OR, TH->pillOff);
  } else if (aiErr.length()) {
    thText(aiErr.c_str(), 14, y + 22, CH_RED, cb);
    if (aiRetryQ.length()) {                           // busy, no answer, cancelled...: send the same question again
      aiRetryBox = {10, y + 34, 130, 34};
      if (aiRetryBox.y + aiRetryBox.h > CT_TOP && aiRetryBox.y < CT_BOT) aiButton(aiRetryBox, "ส่งอีกครั้ง", CH_OR, CH_OR);
    }
  }
  // what scrolled past the title row or the bottom: the card's inside again, then its outline
  // the title and SETTINGS sit above the card (the card starts at y 70)
  FR(0, HEAD_H, SW, 70 - HEAD_H, CH_BG);
  aiCardFill(4, 70, 232, 178, 70, CT_TOP, CH_BG); aiCardFill(4, 70, 232, 178, CT_BOT, 248, CH_BG); FR(0, 248, SW, TAB_Y - 248, CH_BG);
  if (cardStyle == 3) bevelBox(4, 70, 232, 178, 8, C_BORD, 0, false); else DRR(4, 70, 232, 178, RADI(6), C_BORD);
  aiShape(6, 40, 134, 26, CH_EDGE, CH_BOX);             // the title in a frame like SETTINGS next to it
  txt(u8g2_font_helvB10_tr, C_TITLE, "AI", 16, 58, -1);
  txt(u8g2_font_helvB08_tr, C_DIM, aiModelName(), 36, 57, -1);
  if (mx > 0) {                                        // where the view is in the talk
    int len = CT_BOT - CT_TOP - 8, th = max(16, len * (CT_BOT - CT_TOP) / aiTotal);
    int ty = CT_TOP + 4 + (len - th) * (mx - aiScroll) / mx;
    FR(231, CT_TOP + 4, 2, len, C_OFF); FR(230, ty, 4, th, C_AMBER);
  }
}
void chatBars() {                                      // SETTINGS in the title row; BACK, CLR and TYPE under the card
  if (aiBusy) { if (aiStep == 3) aiButton({6, 252, 228, 36}, "CANCEL", CH_EDGE, C_TITLE); return; }
  aiButton(aiMenuBtn(), "SETTINGS", CH_EDGE, C_TITLE);
  aiButton(aiCtBox(0), "BACK", CH_EDGE, C_TITLE);
  aiButton(aiCtBox(1), "CLR", CH_EDGE, aiMsgs ? C_TITLE : C_OFF);
  aiButton(aiCtBox(2), "TYPE", CH_OR, CH_OR);
}
// the earlier talk for the prompt: the last 10 messages before the question
String aiTalk() {
  String s;
  for (int i = max(0, aiMsgs - 11); i < aiMsgs - 1; i++) { s += aiMsg[i].me ? "\nเจ้าของ: " : "\nช่าง: "; s += aiMsg[i].t; }
  s.replace("|", "");
  return s;
}
bool aiQuestion(const String &q);
bool aiTap(int &x, int &y);
static bool aiIn(AiBox b, int x, int y);
// 0 = back (leave), 1 = settings
int aiTalkPage() {
  aiChatMode = true; aiErr = ""; aiScroll = 0;
  aiDropFailed();                                      // one left from the last visit
  bool type = false, resend = false;                   // the page first; the keyboard on TYPE
  aiFrame(4);
  { int a, b; while (aiTouch(a, b)) delay(10); }       // the finger that opened the page
  // the question's bubble is already the last message; on failure it stays there with RESEND under it
  auto ask = [&](const String &q) {
    aiErr = ""; aiRetryQ = "";
    aiScroll = 0; aiBusy = true; aiStep = 0;
    aiFrame(4);
    bool ok = aiQuestion(q);
    aiBusy = false;
    if (ok) { aiDraft = ""; aiErr = ""; aiMsgAdd(false, aiReply, aiNumBad); aiScroll = max(0, aiMsg[aiMsgs - 1].h - (CT_BOT - CT_TOP)); }
    else {                                             // the text also stays in the keyboard
      aiRetryQ = q; aiScroll = 0;
      Serial.printf("error: %s\n", aiErr.c_str());
    }
  };
  for (;;) {
    if (aiExitTo >= 0) { aiDropFailed(); aiChatMode = false; aiErr = ""; return 0; }
    if (type) {
      type = false;
      if (aiType()) {
        String q = aiDraft;
        aiDropFailed();                                // a new question replaces the one that failed
        aiMsgAdd(true, q, false);
        ask(q);
      }
      { int a, b; while (aiTouch(a, b)) delay(10); }     // the finger on SEND or BACK is not a tap here
      aiFrame(4);
    }
    if (resend) {
      resend = false;
      String q = aiRetryQ;
      ask(q);
      { int a, b; while (aiTouch(a, b)) delay(10); }
      aiFrame(4);
    }
    int x, y, act = -1;
    static int sy = -1, ly, lx, from;                  // finger: start y, last y / x, aiScroll when it came down
    static bool moved;
    static uint32_t drawn = 0, upAt = 0;
    if (aiTouch(x, y)) {
      upAt = 0;
      if (sy < 0) { sy = ly = y; lx = x; from = aiScroll; moved = false; }
      else {
        lx = x; ly = y;
        if (sy >= CT_TOP && sy < CT_BOT && abs(y - sy) > 8) moved = true;
        if (moved && millis() - drawn > 40) {
          int s = constrain(from + (y - sy), 0, aiScrollMax());
          if (s != aiScroll) { aiScroll = s; aiFrameRows(4, 40, 250); }
          drawn = millis();
        }
      }
    } else if (sy >= 0) {
      if (!upAt) upAt = millis();
      if (millis() - upAt >= 30) {                     // really lifted
        sy = -1;
        if (!moved) {
          x = lx; y = ly;
          if (aiBarTap(x, y)) continue;
          if (aiRetryQ.length() && aiErr.length() && y >= CT_TOP && y < CT_BOT && aiIn(aiRetryBox, x, y)) act = 6;
          else if (aiPillHit(aiMenuBtn(), x, y)) act = 5;
          else if (aiIn(aiCtBox(0), x, y)) act = 0;
          else if (aiIn(aiCtBox(1), x, y)) act = 4;
          else if (aiIn(aiCtBox(2), x, y)) act = 3;
        } else aiFrame(4);                             // the scroll bar and the buttons again
      }
    }
    int k = aiSerial();
    if (k == 'd') { aiDump(4); aiFrame(4); }
    else if (k == 'q') act = 0;
    else if (k == 'e') act = 5;
    else if (k == 'z') {                               // USB test: a question that failed as if the AI were busy
      aiDropFailed(); aiMsgAdd(true, "ทดสอบส่งอีกครั้ง", false);
      aiRetryQ = "ทดสอบส่งอีกครั้ง"; aiErr = "AI คนใช้เยอะ ลองใหม่"; aiScroll = 0; aiFrame(4);
    }
    if (act == 0 || act == 5) { aiDropFailed(); aiChatMode = false; aiErr = ""; return act == 5; }
    if (act == 3) type = true;
    if (act == 6) resend = true;
    if (act == 4 && aiMsgs) { for (auto &m : aiMsg) m.t = ""; aiMsgs = 0; aiErr = ""; aiRetryQ = ""; aiScroll = 0; aiFrame(4); }
    delay(8);
  }
}
