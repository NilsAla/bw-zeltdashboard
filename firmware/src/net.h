#pragma once
#include <Arduino.h>

// Startet den Netzwerk-Task auf Core 0 (WLAN, Setup-Portal, OTA, mDNS, MQTT, NTP)
void net_begin();

// Befehl an Home Assistant senden → Topic growzelt/cmd/<cmd>, Payload JSON.
// Nicht blockierend (Queue). false = MQTT offline / Queue voll.
bool net_send(const char* cmd, const char* json);
