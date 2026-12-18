#pragma once
// PAIR: the Thunder gauges heard around, tap one to listen to it only (pairing: see onRecv in the .ino).
// Opens by itself when the screen is not paired and hears two or more; SETTINGS > GAUGE > PAIRED GAUGE opens it too.
// Included from cyd_gauge_lcd.ino after settings_page.h (uses its UI kit).

GaugeCand pairShown[4]; int pairShownN = 0;        // the rows as drawn (a tap picks from these)
const int PAIR_ROW_Y = UI_LIST_Y + 34;

void pagePair() {
  pairShownN = gaugesNear(pairShown);
  char b[40];
  txt(UI_FS, C_DIM, myGauge ? "PAIRED WITH" : "NOT PAIRED YET", 12, UI_LIST_Y + 12, -1);
  txt(UI_F, myGauge ? C_AMBER : C_RED, myGauge ? myGaugeName : "TAP YOUR GAUGE BELOW", 12, UI_LIST_Y + 28, -1);
  if (!pairShownN) {
    txt(UI_F, C_DIM, "LOOKING FOR GAUGES...", SW / 2, PAIR_ROW_Y + 40, 0);
    txt(UI_FS, C_DIM, "turn the key on, gauge nearby", SW / 2, PAIR_ROW_Y + 58, 0);
  }
  for (int i = 0; i < pairShownN; i++) {
    int y = PAIR_ROW_Y + i * UI_RH;
    bool mine = pairShown[i].name == myGauge;
    DRR(6, y + 2, SW - 12, UI_RH - 4, RADI(6), mine ? C_AMBER : C_BORD);
    gaugeNameOf(pairShown[i], b, sizeof b);
    txt(UI_F, mine ? C_AMBER : C_TITLE, b, 14, uiBase(y, UI_RH), -1);
    if (mine) txt(UI_FS, C_GREEN, "PAIRED", SW - 14, uiBase(y, UI_RH) - 1, 1);
    else { snprintf(b, sizeof b, "%d dBm", pairShown[i].rssi); txt(UI_FS, C_DIM, b, SW - 14, uiBase(y, UI_RH) - 1, 1); }
  }
  uiBar("PAIR GAUGE");
}
bool pairTap(int x, int y) {
  if (page != PAGE_PAIR) return false;
  if (y >= TAB_Y - 6) return false;                // tab bar
  if (uiBarHit(x, y)) { page = PAGE_SET; setSub = SUB_GAUGE; setScroll = 0; return true; }
  int i = (y - PAIR_ROW_Y) / UI_RH;
  if (y >= PAIR_ROW_Y && i < pairShownN && pairShown[i].name != myGauge) gaugePair(pairShown[i]);
  return true;
}
