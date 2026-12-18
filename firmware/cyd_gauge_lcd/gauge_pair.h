#pragma once
// a Thunder gauge heard over ESP-NOW (pairing, see onRecv in the .ino); in a header so the Arduino-made
// function prototypes at the top of the sketch already know it
struct GaugeCand { uint32_t name; uint8_t mac[6]; uint32_t first, at; int rssi; };
