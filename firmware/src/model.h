#pragma once
// Zentrales, thread-sicheres Datenmodell.
//  - Netzwerk-Task (Core 0) schreibt eingehende MQTT-States hinein
//  - UI-Loop (Core 1) liest und rendert; Zugriffe immer zwischen model_lock()/model_unlock()
#include <Arduino.h>
#include "config.h"

#define HIST_MAX 24

enum DirtyBits : uint32_t {
  D_CLIMATE = 1 << 0,
  D_HISTORY = 1 << 1,
  D_POTS = 1 << 2,
  D_GROW = 1 << 3,
  D_CANISTER = 1 << 4,
  D_CALIB = 1 << 5,
  D_SAUCER = 1 << 6,
  D_NET = 1 << 7,
  D_ALL = 0xFFFFFFFF,
};

struct Pot {
  float ec = 0;          // Drain-EC (mS/cm), 0 = noch nie gemessen
  float ph = 0;          // Drain-pH, 0 = noch nie gemessen
  int ml = 0;            // letzte Gießmenge
  uint32_t watered = 0;  // epoch letzte Bewässerung
  uint32_t topped = 0;   // epoch zuletzt getoppt
  bool salt = false;     // Salzstau (Hysterese Δ ≥ +1,0 → an, Δ ≤ +0,3 → aus)
};

struct History {
  uint8_t n = 0;  // Anzahl Stundenwerte (älteste zuerst)
  float t[HIST_MAX];
  float h[HIST_MAX];
  float v[HIST_MAX];
  uint8_t day[HIST_MAX];
};

struct NetStatus {
  bool wifi = false;
  bool mqtt = false;
  bool ap = false;
  char ip[16] = "";
};

struct AppState {
  // Klima (Mars Hydro via HA)
  float temp = NAN, hum = NAN, vpd = NAN;
  int exhaust = -1, circ = -1;  // %
  bool day = true, dayKnown = false, light = false;
  History hist;
  // Töpfe
  Pot pots[POTS];
  // Grow-Infos
  int week = 0, growDay = 0;
  char mix = 0;        // Mix des aktuellen Kanisters (A/B/C)
  float feedEc = 0;    // EC der Gießlösung (für Δ EC)
  char strainA[24] = "Sorte A";
  char strainB[24] = "Sorte B";
  // Kanister / Kalibrierung / Untersetzer
  bool canisterActive = false;
  uint32_t canisterStart = 0;
  uint32_t phCal = 0, ecCal = 0;
  uint32_t saucerUntil = 0;
  // Netzwerk
  NetStatus net;
  volatile int otaPct = -1;  // -1 = kein Update aktiv
  uint32_t dirty = D_ALL;
};

extern AppState g;

void model_init();
void model_lock();
void model_unlock();

// MQTT-Eingang (wird im Netzwerk-Task aufgerufen, lockt selbst)
void model_apply(const char* topic, const uint8_t* payload, unsigned len);

// Hysterese-Logik Salzstau (identisch zum HA-Package)
bool model_salt_eval(bool current, float drainEc, float feedEc);

// Zeit
uint32_t now_epoch();  // 0 solange Uhrzeit unbekannt
bool time_valid();
