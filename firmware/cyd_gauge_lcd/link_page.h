#pragma once
// LINK page (included from cyd_gauge_lcd.ino after gps_page.h): opened by tapping the link state (ECU / LINK / SIM)
// at the right of the header; any tab leaves it. Everything about the connection to the gauge: ESP-NOW channel,
// the gauge's MAC and signal, packet rate and age, what the ECU sends (tables, age, raw bytes), fault codes, GPS
// module, and the screen itself (SD, REC, memory, uptime).
const int PAGE_LINK = 5;
bool linkTapHit(int x, int y) { return x >= 150 && y < HEAD_H - 4; }

void pageLink() {
  uint32_t now = millis();
  char b[48];
  int y = MAP_Y0 + 10;
  auto head = [&](const char *t) {
    txt(u8g2_font_helvB08_tr, C_AMBER, t, 6, y, -1);
    HL(6 + txtW(u8g2_font_helvB08_tr, t) + 4, y - 4, SW - 16 - txtW(u8g2_font_helvB08_tr, t), C_BORD);
    y += 12;
  };
  auto row = [&](const char *label, const char *v, uint16_t c) {
    txt(u8g2_font_helvB08_tr, C_TITLE, label, 10, y, -1);
    txt(u8g2_font_helvB08_tr, c, v, SW - 6, y, 1);
    y += 11;
  };
  // ---- link
  head("LINK");
#if LINK_ESPNOW
  snprintf(b, sizeof b, "ESP-NOW, channel %d", TGL_CHANNEL); row("TYPE", b, C_AMBER);
#else
  row("TYPE", WiFi.status() == WL_CONNECTED ? "Wi-Fi, connected" : "Wi-Fi, searching", C_AMBER);
#endif
  row("GAUGE NAME", myGauge ? myGaugeName : "NOT PAIRED", myGauge ? C_AMBER : C_RED);
  if (gaugeKnown) {
    snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", gaugeMac[0], gaugeMac[1], gaugeMac[2], gaugeMac[3], gaugeMac[4], gaugeMac[5]);
    row("GAUGE MAC", b, C_AMBER);
  } else row("GAUGE MAC", "not heard yet", C_DIM);
  bool link = lastGood && now - lastGood < STALE_MS;
  if (rxCount) {
    int q = rxRssi > -60 ? 0 : rxRssi > -75 ? 1 : 2;
    snprintf(b, sizeof b, "%d dBm  %s", rxRssi, q == 0 ? "GOOD" : q == 1 ? "OK" : "WEAK");
    row("SIGNAL", b, q == 0 ? C_GREEN : q == 1 ? C_AMBER : C_RED);
  } else row("SIGNAL", "-", C_DIM);
  snprintf(b, sizeof b, "%.1f /s  (total %lu)", rxRate, (unsigned long)rxCount); row("PACKETS", b, link ? C_AMBER : C_DIM);
  if (lastGood) snprintf(b, sizeof b, "%lu ms ago", (unsigned long)(now - lastGood)); else strcpy(b, "never");
  row("LAST DATA", b, link ? C_GREEN : C_RED);
  // ---- ECU
  head("ECU");
  row("STATE", demo ? "SIMULATION (CYD)" : !link ? "NO LINK" : val.ecu ? "ANSWERING" : "NOT ANSWERING", demo ? C_SEG_LO : val.ecu ? C_GREEN : C_RED);
  snprintf(b, sizeof b, "0x%02X   O2 0x20   SW 0xD1", live.lt); row("TABLES", b, C_AMBER);
  if (live.dn) snprintf(b, sizeof b, "%lu ms", (unsigned long)live.age); else strcpy(b, "-");
  row("DATA AGE", b, live.dn && live.age < 1000 ? C_GREEN : C_DIM);
  const char *dt = dtc.state == 1 ? "READING..." : dtc.state == 3 ? "NO ANSWER" : dtc.state == 0 ? "NOT READ" : nullptr;
  if (!dt) { snprintf(b, sizeof b, "%d now, %d stored", dtc.nCur, dtc.nMem); dt = b; }
  row("FAULT CODES", dt, dtc.state == 2 ? (dtc.nCur ? C_RED : C_GREEN) : C_DIM);
  // raw bytes as received (hex), small font
  auto hex = [&](const char *tag, const uint8_t *d, int n) {
    int x = 10;
    txt(u8g2_font_5x7_tr, C_TITLE, tag, x, y, -1);
    x += 16;
    if (!n) { txt(u8g2_font_5x7_tr, C_DIM, "-", x, y, -1); y += 9; return; }
    for (int i = 0; i < n; i++) {
      char h[4]; snprintf(h, sizeof h, "%02X", d[i]);
      if (x > SW - 16) { x = 26; y += 9; }
      txt(u8g2_font_5x7_tr, d[i] == 0xFF ? C_DIM : C_SCALE, h, x, y, -1);
      x += 12;
    }
    y += 9;
  };
  y -= 1;
  hex("d", live.d, live.dn);
  hex("o", live.o, live.on);
  hex("s", live.s, live.sn);
  y += 3;
  // ---- GPS and this screen
  head("GPS / SCREEN");
  bool g = gpsInfoAt && now - gpsInfoAt < 3000;
  if (!val.gpsSeen) strcpy(b, "no module");
  else snprintf(b, sizeof b, "%s  %d/%d sats", !val.fix ? "no fix" : (g && gpsInfo.fixType >= 3) ? "3D fix" : "fix", g ? gpsInfo.used : val.sats, g ? gpsInfo.view : 0);
  row("GPS", b, !val.gpsSeen ? C_RED : val.fix ? C_GREEN : C_AMBER);
  snprintf(b, sizeof b, "%s, map %s", sdOk ? "OK" : "none", mapOk ? "z14" : "none"); row("SD CARD", b, sdOk ? C_AMBER : C_RED);
  snprintf(b, sizeof b, "%s %.1f km", recOn ? "ON" : "OFF", trkKm); row("REC", b, recOn ? C_RED : C_DIM);
  uint32_t up = now / 1000;
  snprintf(b, sizeof b, "%lu:%02lu:%02lu   heap %u KB", (unsigned long)(up / 3600), (unsigned long)(up / 60 % 60), (unsigned long)(up % 60), ESP.getFreeHeap() / 1024);
  row("UPTIME", b, C_AMBER);
}
