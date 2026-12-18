#pragma once
// Colour themes. Every C_* colour in the sketch reads from the active theme (TH), so a theme change shows on the
// next frame. Pick one on the SETTINGS page (tap the logo); night mode can switch to its own theme.
// The TN panel washes dark greys out to blue, so the dark themes keep their background pure black.
struct Theme {
  const char *name;
  uint16_t bg, amber, title, scale, ghost, off, bord, segLo, segHi, red, redOff, green, grnOff, dim, white;
  uint16_t logo, logoA, logoB;   // logo box, header name gradient start / end
  uint16_t pillOff, pillTxt;     // unlit pills on the Analysis tab
  uint16_t road3, road2, road1;  // map roads: big, middle, small
};
#define T565 RGB565
const Theme THEMES[] = {
  // name      bg                 main                 title                scale                ghost             off                 border              bar start           bar end             red                red off            green              green off         dim                 ink
  {"AMBER",   T565(0, 0, 0),     T565(255, 150, 30), T565(255, 196, 70), T565(255, 214, 150), T565(40, 20, 6),  T565(72, 38, 12),   T565(160, 86, 34),  T565(255, 222, 70), T565(255, 140, 30), T565(255, 64, 40), T565(95, 22, 12),  T565(80, 232, 110), T565(22, 60, 28), T565(130, 90, 60),  T565(255, 255, 255),
               T565(255, 122, 40), T565(255, 92, 40), T565(255, 190, 50), T565(48, 20, 8), T565(140, 72, 36), T565(255, 200, 96), T565(220, 142, 60), T565(135, 82, 36)},
  {"ICE",     T565(0, 0, 0),     T565(40, 200, 255), T565(120, 220, 255), T565(200, 240, 255), T565(4, 18, 30), T565(8, 36, 56),    T565(30, 100, 150), T565(80, 255, 230), T565(40, 150, 255), T565(255, 64, 60), T565(90, 20, 20),  T565(80, 240, 140), T565(20, 60, 30), T565(70, 110, 140), T565(255, 255, 255),
               T565(30, 140, 255), T565(40, 120, 255), T565(80, 230, 255), T565(6, 26, 40), T565(40, 90, 120), T565(120, 220, 255), T565(50, 150, 210), T565(25, 80, 120)},
  {"MATRIX",  T565(0, 0, 0),     T565(60, 255, 90),  T565(150, 255, 150), T565(200, 255, 200), T565(6, 28, 8),  T565(12, 50, 16),   T565(30, 130, 50),  T565(190, 255, 60), T565(40, 220, 80),  T565(255, 70, 50), T565(90, 24, 16),  T565(120, 255, 200), T565(24, 64, 50), T565(70, 130, 80), T565(255, 255, 255),
               T565(30, 200, 70),  T565(40, 200, 60), T565(160, 255, 90), T565(8, 36, 10), T565(50, 110, 60), T565(150, 255, 150), T565(60, 190, 80), T565(25, 100, 40)},
  {"NEON",    T565(0, 0, 0),     T565(255, 60, 200), T565(0, 230, 255),  T565(180, 240, 255), T565(30, 6, 26), T565(56, 12, 48),   T565(140, 40, 200), T565(0, 230, 255),  T565(255, 40, 200), T565(255, 60, 60), T565(90, 20, 24),  T565(80, 255, 160), T565(20, 60, 40), T565(120, 80, 160), T565(255, 255, 255),
               T565(170, 40, 255), T565(255, 50, 200), T565(0, 220, 255), T565(36, 8, 40), T565(110, 60, 140), T565(0, 230, 255), T565(200, 50, 200), T565(90, 30, 130)},
  {"MONO",    T565(0, 0, 0),     T565(235, 235, 235), T565(200, 200, 200), T565(255, 255, 255), T565(22, 22, 22), T565(45, 45, 45),  T565(110, 110, 110), T565(255, 255, 255), T565(170, 170, 170), T565(255, 60, 50), T565(80, 20, 16), T565(90, 230, 120), T565(24, 56, 30), T565(120, 120, 120), T565(255, 255, 255),
               T565(90, 90, 90),   T565(170, 170, 170), T565(255, 255, 255), T565(30, 30, 30), T565(100, 100, 100), T565(255, 255, 255), T565(170, 170, 170), T565(85, 85, 85)},
  {"NIGHT",   T565(0, 0, 0),     T565(255, 40, 20),  T565(230, 60, 40),  T565(255, 110, 90), T565(28, 4, 2),   T565(50, 8, 4),     T565(120, 20, 10),  T565(255, 90, 40),  T565(255, 30, 20),  T565(255, 200, 60), T565(60, 40, 10), T565(200, 90, 40), T565(50, 16, 8),  T565(120, 30, 20),  T565(255, 120, 100),
               T565(180, 20, 10),  T565(200, 30, 10), T565(255, 80, 40), T565(36, 6, 3), T565(110, 26, 16), T565(230, 60, 40), T565(160, 30, 20), T565(90, 16, 10)},
  // light themes: easier to read in sunlight on this panel
  {"DAY",     T565(255, 255, 255), T565(200, 70, 0), T565(40, 40, 40),  T565(0, 0, 0),      T565(238, 232, 224), T565(215, 205, 195), T565(170, 120, 80), T565(230, 150, 0), T565(220, 60, 0), T565(220, 0, 0), T565(240, 200, 200), T565(0, 150, 40), T565(200, 230, 200), T565(140, 130, 120), T565(0, 0, 0),
               T565(255, 122, 40), T565(200, 60, 0), T565(230, 120, 0), T565(228, 220, 212), T565(150, 140, 130), T565(40, 40, 40), T565(120, 110, 100), T565(185, 180, 175)},
  {"LCD",     T565(156, 170, 130), T565(20, 30, 20), T565(30, 45, 30),  T565(10, 20, 10),   T565(142, 156, 118), T565(128, 142, 106), T565(60, 80, 55), T565(20, 30, 20),  T565(45, 65, 45),  T565(150, 20, 10), T565(140, 146, 110), T565(10, 80, 20), T565(132, 152, 112), T565(80, 95, 70), T565(0, 0, 0),
               T565(40, 60, 40),   T565(20, 30, 20), T565(60, 80, 50), T565(140, 154, 116), T565(80, 95, 70), T565(20, 30, 20), T565(60, 75, 50), T565(110, 124, 92)},
  // white digits on black, red / orange frame (the "PRO" ride layout was drawn for it)
  {"INFERNO", T565(0, 0, 0),     T565(250, 250, 250), T565(235, 235, 235), T565(255, 255, 255), T565(30, 30, 30), T565(50, 40, 36),  T565(255, 90, 30),  T565(255, 190, 50), T565(255, 60, 30), T565(255, 40, 25), T565(100, 16, 10), T565(90, 230, 110), T565(22, 60, 28), T565(150, 140, 135), T565(255, 255, 255),
               T565(255, 60, 20),  T565(255, 40, 30), T565(255, 170, 50), T565(34, 26, 24), T565(150, 140, 135), T565(255, 255, 255), T565(255, 140, 60), T565(140, 60, 30)},
  // green / magenta circuit look (the CLASSIC ride layout was drawn for it)
  {"TOXIC",   T565(0, 0, 0),     T565(250, 250, 250), T565(240, 240, 240), T565(200, 255, 150), T565(26, 26, 26), T565(42, 30, 38),  T565(150, 60, 95),  T565(130, 255, 60), T565(255, 60, 60), T565(235, 40, 75), T565(85, 14, 28), T565(150, 255, 80), T565(30, 60, 20), T565(150, 125, 140), T565(255, 255, 255),
               T565(120, 230, 60), T565(130, 255, 60), T565(210, 80, 255), T565(30, 14, 26), T565(150, 125, 140), T565(255, 255, 255), T565(150, 255, 80), T565(130, 50, 90)},
};
const int N_THEMES = sizeof THEMES / sizeof THEMES[0];
const int THEME_NIGHT = 5;   // keep NIGHT at index 5 (saved settings refer to themes by index)
const Theme *TH = &THEMES[0];

#define C_BG      (TH->bg)
#define C_AMBER   (TH->amber)     // lit digits, main colour
#define C_TITLE   (TH->title)     // card titles, labels
#define C_SCALE   (TH->scale)     // scale numbers
#define C_GHOST   (TH->ghost)     // unlit digit segments
#define C_OFF     (TH->off)       // unlit bar segments
#define C_BORD    (TH->bord)      // card borders
#define C_SEG_LO  (TH->segLo)     // bar gradient start
#define C_SEG_HI  (TH->segHi)     // bar gradient end
#define C_RED     (TH->red)
#define C_RED_OFF (TH->redOff)
#define C_GREEN   (TH->green)
#define C_GRN_OFF (TH->grnOff)
#define C_DIM     (TH->dim)
#define C_WHITE   (TH->white)     // strongest ink (white on the dark themes)

// Look (SETTINGS > LOOK): Ride tab layout and how digits, cards and corners are drawn on every tab
const char *const LAYOUTS[] = {"CLASSIC", "ANALOG", "MINIMAL", "RACE", "BARS", "PRO", "RETRO"};
const char *const DIGIT_STYLES[] = {"LCD", "CLEAN", "SPORT", "SMOOTH"};   // 7-seg with unlit segments / without / thick slanted / smooth font
const char *const CARD_STYLES[] = {"FRAME", "FILLED", "OPEN", "BEVEL"};  // border / tinted fill + border / only a line under the title / cut corners
const char *const CORNER_STYLES[] = {"ROUND", "SQUARE"};
const int N_LAYOUTS = 7, N_DIGITS = 4, N_CARDSTY = 4, N_CORNERS = 2;
int layoutIdx = 0, digitStyle = 0, cardStyle = 0, cornerStyle = 0;
const char *const MAP_LAYOUTS[] = {"FULL", "SPLIT", "PANEL"};   // MAP tab: map over the whole tab / map on top / map in the middle
const int N_MAPLAY = 3;
int mapLayout = 2;                                 // PANEL by default
int mapHeadUp = 1;                                // MAP: 1 = turned so the way the bike goes is up, 0 = north up
inline int RADI(int r) { return cornerStyle ? 0 : r; }
