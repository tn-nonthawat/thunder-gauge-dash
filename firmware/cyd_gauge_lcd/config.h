#pragma once
// CYD (ESP32-2432S028R) as a dash screen for Thunder Gauge.
// The CYD joins the gauge's own Wi-Fi and reads http://192.168.4.1/api/live (the same data the phone page uses).
// No change is needed on the gauge side: its background loop keeps reading the ECU, and a connected station
// keeps its Wi-Fi on.

// ---- Gauge Wi-Fi: set these to the name/password chosen in the gauge's setup wizard ----
#define GAUGE_SSID     "ThunderGauge-Lite"   // default name of a new Lite board
#define GAUGE_PASS     ""                    // a new board has no password (open Wi-Fi)
#define GAUGE_HOST     "192.168.4.1"
#define POLL_MS        150                   // how often to fetch /api/live
#define STALE_MS       3000                  // no good reply for this long = "no link"

// ---- Display (CYD ILI9341 on HSPI) ----
#define PIN_TFT_DC     2
#define PIN_TFT_CS     15
#define PIN_TFT_SCK    14
#define PIN_TFT_MOSI   13
#define PIN_TFT_MISO   12
#define PIN_TFT_BL     21
#define PIN_BOOT       0                     // BOOT button: VCOM / backlight tuning
#define BACKLIGHT      150                   // not used by cyd_gauge_lcd: its BOOT button picks the level (saved)
#define SCREEN_ROTATION 0                    // portrait 240 x 320 for the phone holder; 2 = upside down

// ---- Gauge ranges (Honda Wave 110i) ----
#define RPM_MAX        11000                 // same scale as the app (SR.rpm.hi)
#define RPM_RED        9000                  // app RED
#define EOT_HOT        120                   // engine temp °C: orange from here
#define EOT_CRIT       135                   // red from here
#define BATT_LOW       12.0f                 // V: orange below (engine running)
#define BATT_HIGH      15.0f                 // V: orange above

// ---- amber screen ----
#define RPM_SCALE      12000                 // end of the rpm arc
#define INJ_SCALE      6.0f                  // ms at the end of the injection bars
#define IGT_SCALE      50.0f                 // degrees at the end of the ignition bar
#define TRIM_SCALE     20.0f                 // +/- % at the ends of the fuel trim bar
#define DTC_EVERY_MS   60000                 // re-read fault codes this often while the Analysis tab is open
// touch (XPT2046 raw values at the screen edges, as the Dragon Radar CYD port)
#define TOUCH_RAW_LO   300
#define TOUCH_RAW_HI   3800

// ---- link to the gauge ----
// 1 = ESP-NOW (needs the gauge firmware with espnow_link.h): no Wi-Fi login, keeps working while a phone uses
//     Bluetooth. The screen takes packets only from the gauge whose Wi-Fi name is GAUGE_SSID.
// 0 = join the gauge Wi-Fi (GAUGE_SSID / GAUGE_PASS) and poll /api/live, for a gauge with the older firmware.
#define LINK_ESPNOW    1
