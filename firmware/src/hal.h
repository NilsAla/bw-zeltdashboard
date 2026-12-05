#pragma once
#include <Arduino.h>

// Display + LVGL + Touch + Backlight
void hal_begin();
void hal_loop();  // Backlight-Fades & Timeouts, im UI-Loop aufrufen

// Tag/Nacht vom Mars-Hydro Day-Sensor (über HA/MQTT)
void hal_set_daylight(bool day);
// Bildschirm sofort aufwecken (z.B. bei OTA-Start)
void hal_wake();
