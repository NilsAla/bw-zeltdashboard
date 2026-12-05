#include "model.h"

#include <ArduinoJson.h>
#include <sys/time.h>
#include <time.h>

AppState g;
static SemaphoreHandle_t s_lock = nullptr;

void model_init() {
  s_lock = xSemaphoreCreateRecursiveMutex();
  setenv("TZ", TZ_INFO, 1);
  tzset();
}
void model_lock() { xSemaphoreTakeRecursive(s_lock, portMAX_DELAY); }
void model_unlock() { xSemaphoreGiveRecursive(s_lock); }

bool time_valid() { return time(nullptr) > 1700000000; }
uint32_t now_epoch() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (uint32_t)t : 0;
}

bool model_salt_eval(bool current, float drainEc, float feedEc) {
  if (drainEc <= 0 || feedEc <= 0) return current;
  float d = drainEc - feedEc;
  if (d >= SALT_ON_DELTA - 0.001f) return true;
  if (d <= SALT_OFF_DELTA + 0.001f) return false;
  return current;
}

static float jf(JsonVariantConst v, float def = NAN) { return v.isNull() ? def : v.as<float>(); }
static uint32_t ju(JsonVariantConst v) {
  if (v.isNull()) return 0;
  double d = v.as<double>();
  return d > 100000 ? (uint32_t)d : 0;  // ungesetzte HA-Datetimes (1970) ignorieren
}

static void apply_climate(JsonDocument& d) {
  g.temp = jf(d["t"]);
  g.hum = jf(d["h"]);
  g.vpd = jf(d["vpd"]);
  g.exhaust = d["exh"].isNull() ? -1 : d["exh"].as<int>();
  g.circ = d["circ"].isNull() ? -1 : d["circ"].as<int>();
  if (!d["day"].isNull()) {
    g.day = d["day"].as<int>() != 0;
    g.dayKnown = true;
  }
  g.light = d["light"].as<int>() != 0;
  g.dirty |= D_CLIMATE;
}

static void apply_history(JsonDocument& d) {
  JsonArrayConst t = d["t"], h = d["h"], v = d["v"], dy = d["d"];
  size_t n = t.size();
  if (n > HIST_MAX) n = HIST_MAX;
  size_t skip = t.size() - n;  // nur die neuesten HIST_MAX Werte
  for (size_t i = 0; i < n; i++) {
    g.hist.t[i] = jf(t[i + skip]);
    g.hist.h[i] = jf(h[i + skip]);
    g.hist.v[i] = jf(v[i + skip]);
    g.hist.day[i] = dy[i + skip].as<int>() ? 1 : 0;
  }
  g.hist.n = n;
  g.dirty |= D_HISTORY;
}

static void apply_pot(int idx, JsonDocument& d) {
  if (idx < 0 || idx >= POTS) return;
  Pot& p = g.pots[idx];
  p.ec = jf(d["ec"], 0);
  p.ph = jf(d["ph"], 0);
  p.ml = d["ml"] | 0;
  p.watered = ju(d["water"]);
  p.topped = ju(d["topped"]);
  p.salt = (d["salt"] | 0) != 0;
  g.dirty |= D_POTS;
}

static void apply_grow(JsonDocument& d) {
  g.week = d["week"] | 0;
  g.growDay = d["day"] | 0;
  const char* m = d["mix"] | "";
  g.mix = (m[0] >= 'A' && m[0] <= 'C') ? m[0] : 0;
  g.feedEc = jf(d["feed_ec"], 0);
  strlcpy(g.strainA, d["strain_a"] | "Sorte A", sizeof(g.strainA));
  strlcpy(g.strainB, d["strain_b"] | "Sorte B", sizeof(g.strainB));
  g.dirty |= D_GROW | D_POTS;
}

void model_apply(const char* topic, const uint8_t* payload, unsigned len) {
  const size_t pre = strlen(T_STATE);
  if (strncmp(topic, T_STATE, pre) != 0) return;
  const char* key = topic + pre;

  // Zeit-Fallback, falls kein NTP erreichbar ist (HA sendet minütlich epoch)
  if (strcmp(key, "time") == 0) {
    if (!time_valid()) {
      char buf[16];
      unsigned n = len < sizeof(buf) - 1 ? len : sizeof(buf) - 1;
      memcpy(buf, payload, n);
      buf[n] = 0;
      struct timeval tv = {(time_t)strtoul(buf, nullptr, 10), 0};
      if (tv.tv_sec > 1700000000) settimeofday(&tv, nullptr);
    }
    return;
  }

  JsonDocument d;
  if (deserializeJson(d, payload, len)) return;

  model_lock();
  if (strcmp(key, "climate") == 0) apply_climate(d);
  else if (strcmp(key, "history") == 0) apply_history(d);
  else if (strncmp(key, "pot/", 4) == 0) apply_pot(atoi(key + 4) - 1, d);
  else if (strcmp(key, "grow") == 0) apply_grow(d);
  else if (strcmp(key, "canister") == 0) {
    g.canisterActive = (d["active"] | 0) != 0;
    g.canisterStart = ju(d["start"]);
    g.dirty |= D_CANISTER;
  } else if (strcmp(key, "calib") == 0) {
    g.phCal = ju(d["ph"]);
    g.ecCal = ju(d["ec"]);
    g.dirty |= D_CALIB;
  } else if (strcmp(key, "saucer") == 0) {
    g.saucerUntil = ju(d["until"]);
    g.dirty |= D_SAUCER;
  }
  model_unlock();
}
