#include "net.h"

#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>

#include "config.h"
#include "model.h"

// ---------------------------------------------------------------------------
struct Cfg {
  String ssid, pass, mhost, muser, mpass, admin;
  uint16_t mport = 1883;
};
struct Cmd {
  char topic[40];
  char payload[200];
};

static Cfg s_cfg;
static Preferences s_prefs;
static WebServer s_web(80);
static DNSServer s_dns;
static WiFiClient s_tcp;
static PubSubClient s_mqtt(s_tcp);
static QueueHandle_t s_cmdQ = nullptr;

static volatile bool s_mqttUp = false;
static bool s_apOn = false;
static bool s_mdnsOn = false;
static bool s_wasConnected = false;
static bool s_otaAuthOk = false;
static bool s_otaRejected = false;
static uint32_t s_wifiStart = 0, s_lastWifiRetry = 0, s_lastMqttTry = 0, s_mqttBackoff = MQTT_RETRY_MS;
static String s_clientId;

// ---------------------------------------------------------------------------
//  Konfiguration (NVS)
// ---------------------------------------------------------------------------
static void cfg_load() {
  s_prefs.begin("panel", true);
  s_cfg.ssid = s_prefs.getString("ssid", "");
  s_cfg.pass = s_prefs.getString("pass", "");
  s_cfg.mhost = s_prefs.getString("mhost", "");
  s_cfg.mport = s_prefs.getUShort("mport", 1883);
  s_cfg.muser = s_prefs.getString("muser", "");
  s_cfg.mpass = s_prefs.getString("mpass", "");
  s_cfg.admin = s_prefs.getString("admin", "");
  s_prefs.end();
}

static void cfg_save() {
  s_prefs.begin("panel", false);
  s_prefs.putString("ssid", s_cfg.ssid);
  s_prefs.putString("pass", s_cfg.pass);
  s_prefs.putString("mhost", s_cfg.mhost);
  s_prefs.putUShort("mport", s_cfg.mport);
  s_prefs.putString("muser", s_cfg.muser);
  s_prefs.putString("mpass", s_cfg.mpass);
  s_prefs.putString("admin", s_cfg.admin);
  s_prefs.end();
}

// ---------------------------------------------------------------------------
//  Web-Portal
// ---------------------------------------------------------------------------
static const char HTML_HEAD[] PROGMEM = R"HTML(<!doctype html><html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Blütenwerk Grow-Panel</title>
<style>
:root{--b:#033028;--c:#063D33;--g:#BBFF00;--v:#AF81C2;--t:#F8F7F4;--m:#8FB3A9;--a:#FB923C}
*{box-sizing:border-box}body{margin:0;background:var(--b);color:var(--t);font:16px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
main{max-width:520px;margin:0 auto;padding:24px 16px 48px}h1{font-size:26px;margin:0 0 4px;letter-spacing:.5px}
h1 b{color:var(--g)}p.s{color:var(--m);margin:0 0 20px}section{background:var(--c);border-radius:18px;padding:18px;margin:0 0 16px}
h2{font-size:13px;letter-spacing:1.5px;color:var(--g);margin:0 0 12px;text-transform:uppercase}
label{display:block;font-size:13px;color:var(--m);margin:10px 0 4px}
input{width:100%;padding:12px 14px;border-radius:12px;border:2px solid #0F5446;background:var(--b);color:var(--t);font-size:16px}
input:focus{outline:none;border-color:var(--g)}
button,.btn{display:inline-block;width:100%;padding:14px;border:0;border-radius:14px;background:var(--g);color:var(--b);font-weight:700;font-size:16px;margin-top:16px;text-align:center;text-decoration:none;cursor:pointer}
.btn.sec{background:#0B4A3F;color:var(--t)}.row{display:flex;gap:10px}.row>*{flex:1}
table{width:100%;border-collapse:collapse;font-size:14px}td{padding:4px 0}td:last-child{text-align:right;color:var(--m)}
.ok{color:var(--g)}.bad{color:var(--a)}progress{width:100%;height:14px;accent-color:#BBFF00}small{color:var(--m)}
</style></head><body><main><h1><b>B</b> Blütenwerk Grow-Panel</h1>)HTML";

static const char HTML_FOOT[] PROGMEM = "</main></body></html>";

static String esc(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      case '\'': o += "&#39;"; break;
      default: o += c;
    }
  }
  return o;
}

static bool web_auth() {
  if (s_cfg.admin.isEmpty()) return true;
  if (s_web.authenticate("admin", s_cfg.admin.c_str())) return true;
  s_web.requestAuthentication(BASIC_AUTH, "Grow-Panel");
  return false;
}

static void send_page(const String& body) {
  s_web.setContentLength(CONTENT_LENGTH_UNKNOWN);
  s_web.send(200, "text/html; charset=utf-8", "");
  s_web.sendContent_P(HTML_HEAD);
  s_web.sendContent(body);
  s_web.sendContent_P(HTML_FOOT);
  s_web.sendContent("");
}

static void web_root() {
  if (!web_auth()) return;
  String b;
  b.reserve(4096);
  bool up = WiFi.status() == WL_CONNECTED;
  b += F("<p class='s'>Setup · Firmware " FW_VERSION "</p><section><h2>Status</h2><table>");
  b += "<tr><td>WLAN</td><td class='" + String(up ? "ok'>" : "bad'>") +
       (up ? esc(WiFi.SSID()) + " · " + WiFi.localIP().toString() + " · " + String(WiFi.RSSI()) + " dBm" : String("nicht verbunden")) +
       "</td></tr>";
  b += "<tr><td>MQTT</td><td class='" + String(s_mqttUp ? "ok'>verbunden" : "bad'>getrennt") + "</td></tr>";
  b += "<tr><td>Adresse</td><td>http://" MDNS_HOST ".local</td></tr>";
  b += "<tr><td>Heap / PSRAM frei</td><td>" + String(ESP.getFreeHeap() / 1024) + " KB / " + String(ESP.getFreePsram() / 1024) + " KB</td></tr>";
  b += F("</table></section>");

  // WLAN-Liste aus asynchronem Scan
  b += F("<form method='post' action='/save'><section><h2>WLAN</h2><label>SSID</label><input name='ssid' list='nets' required value='");
  b += esc(s_cfg.ssid) + "'><datalist id='nets'>";
  int n = WiFi.scanComplete();
  if (n > 0) {
    for (int i = 0; i < n && i < 20; i++) b += "<option value='" + esc(WiFi.SSID(i)) + "'>";
    WiFi.scanDelete();
  }
  if (n == WIFI_SCAN_FAILED || (n >= 0 && s_apOn)) WiFi.scanNetworks(true);
  b += F("</datalist><label>Passwort</label><input name='pass' type='password' placeholder='");
  b += s_cfg.pass.isEmpty() ? "" : "unverändert lassen";
  b += F("'></section><section><h2>MQTT (Mosquitto)</h2><div class='row'><div><label>Broker (IP oder Name)</label><input name='mhost' placeholder='homeassistant.local' value='");
  b += esc(s_cfg.mhost) + "'></div><div style='flex:.45'><label>Port</label><input name='mport' type='number' value='" + String(s_cfg.mport) + "'></div></div>";
  b += "<label>Benutzer</label><input name='muser' autocomplete='off' value='" + esc(s_cfg.muser) + "'>";
  b += F("<label>Passwort</label><input name='mpass' type='password' placeholder='");
  b += s_cfg.mpass.isEmpty() ? "" : "unverändert lassen";
  b += F("'></section><section><h2>Panel-Schutz</h2><label>Admin-Passwort für diese Seite &amp; OTA (Benutzer: admin)</label>"
         "<input name='admin' type='password' placeholder='");
  b += s_cfg.admin.isEmpty() ? "kein Passwort gesetzt" : "unverändert lassen – „-“ entfernt es";
  b += F("'></section><button>Speichern &amp; neu starten</button></form>"
         "<div class='row'><a class='btn sec' href='/ota'>Firmware-Update</a><a class='btn sec' href='/reboot'>Neustart</a></div>");
  send_page(b);
}

static void web_save() {
  if (!web_auth()) return;
  auto keepOr = [](const String& in, const String& cur) { return in.isEmpty() ? cur : in; };
  String newSsid = s_web.arg("ssid");
  newSsid.trim();
  if (newSsid != s_cfg.ssid) s_cfg.pass = "";  // neues Netz → altes Passwort verwerfen
  s_cfg.ssid = newSsid;
  s_cfg.pass = keepOr(s_web.arg("pass"), s_cfg.pass);
  s_cfg.mhost = s_web.arg("mhost");
  s_cfg.mhost.trim();
  s_cfg.mport = (uint16_t)constrain(s_web.arg("mport").toInt(), 1, 65535);
  s_cfg.muser = s_web.arg("muser");
  s_cfg.mpass = keepOr(s_web.arg("mpass"), s_cfg.mpass);
  String adm = s_web.arg("admin");
  if (adm == "-") s_cfg.admin = "";
  else if (!adm.isEmpty()) s_cfg.admin = adm;
  cfg_save();
  send_page(F("<section><h2>Gespeichert</h2><p>Das Panel startet neu und verbindet sich mit dem WLAN.<br>"
              "Danach erreichbar unter <b>http://" MDNS_HOST ".local</b></p></section>"));
  delay(800);
  ESP.restart();
}

static void web_ota_page() {
  if (!web_auth()) return;
  send_page(F("<p class='s'>Firmware-Update · aktuell " FW_VERSION "</p><section><h2>firmware.bin hochladen</h2>"
              "<p><small>Nur <b>firmware.bin</b> verwenden – <b>factory.bin</b> ist ausschließlich für den USB-Erstflash.</small></p>"
              "<form id='f' method='post' action='/ota' enctype='multipart/form-data'>"
              "<input type='file' name='fw' accept='.bin' required><progress id='p' max='100' value='0' hidden></progress>"
              "<button>Update starten</button></form><p id='m'></p></section><a class='btn sec' href='/'>Zurück</a>"
              "<script>f.onsubmit=e=>{e.preventDefault();let x=new XMLHttpRequest(),d=new FormData(f);p.hidden=0;"
              "x.upload.onprogress=v=>p.value=v.loaded/v.total*100;x.onload=()=>{m.innerHTML=x.responseText};"
              "x.onerror=()=>m.textContent='Fehler bei der Übertragung';x.open('POST','/ota');x.send(d)}</script>"));
}

static void web_ota_done() {
  if (!s_otaAuthOk) {
    s_web.requestAuthentication(BASIC_AUTH, "Grow-Panel");
    return;
  }
  bool ok = !s_otaRejected && !Update.hasError();
  s_web.sendHeader("Connection", "close");
  s_web.send(200, "text/html; charset=utf-8",
             ok ? "<b class='ok'>Update erfolgreich – Panel startet neu …</b>"
                : (s_otaRejected ? "<b class='bad'>Abgelehnt: bitte firmware.bin statt factory.bin hochladen.</b>"
                                 : "<b class='bad'>Update fehlgeschlagen: " + String(Update.errorString()) + "</b>"));
  g.otaPct = ok ? 100 : -1;
  if (ok) {
    delay(1000);
    ESP.restart();
  }
}

static void web_ota_upload() {
  HTTPUpload& up = s_web.upload();
  if (up.status == UPLOAD_FILE_START) {
    s_otaAuthOk = s_cfg.admin.isEmpty() || s_web.authenticate("admin", s_cfg.admin.c_str());
    s_otaRejected = up.filename.indexOf("factory") >= 0;
    if (!s_otaAuthOk || s_otaRejected) return;
    Serial.printf("[ota] start %s\n", up.filename.c_str());
    if (s_mqtt.connected()) s_mqtt.disconnect();
    g.otaPct = 0;
    Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (!s_otaAuthOk || s_otaRejected) return;
    if (Update.write(up.buf, up.currentSize) != up.currentSize) Update.printError(Serial);
    int total = s_web.clientContentLength();
    if (total > 0) g.otaPct = constrain((int)((uint64_t)up.totalSize * 100 / total), 0, 99);
  } else if (up.status == UPLOAD_FILE_END) {
    if (!s_otaAuthOk || s_otaRejected) return;
    if (!Update.end(true)) Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    g.otaPct = -1;
  }
}

static void web_captive() {
  // Im AP-Modus alles auf das Setup umleiten (Captive-Portal)
  if (s_apOn) {
    s_web.sendHeader("Location", "http://192.168.4.1/", true);
    s_web.send(302, "text/plain", "");
  } else {
    s_web.send(404, "text/plain", "404");
  }
}

static void web_begin() {
  s_web.on("/", HTTP_GET, web_root);
  s_web.on("/save", HTTP_POST, web_save);
  s_web.on("/ota", HTTP_GET, web_ota_page);
  s_web.on("/ota", HTTP_POST, web_ota_done, web_ota_upload);
  s_web.on("/reboot", HTTP_GET, [] {
    if (!web_auth()) return;
    send_page(F("<section><h2>Neustart</h2><p>Panel startet neu …</p></section>"));
    delay(500);
    ESP.restart();
  });
  s_web.onNotFound(web_captive);
  s_web.begin();
}

// ---------------------------------------------------------------------------
//  WLAN
// ---------------------------------------------------------------------------
static void ap_start() {
  if (s_apOn) return;
  WiFi.mode(s_cfg.ssid.isEmpty() ? WIFI_AP : WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASS);
  s_dns.setErrorReplyCode(DNSReplyCode::NoError);
  s_dns.start(53, "*", WiFi.softAPIP());
  WiFi.scanNetworks(true);
  s_apOn = true;
  Serial.printf("[net] Setup-AP '%s' aktiv – http://%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
}

static void ap_stop() {
  if (!s_apOn) return;
  s_dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  s_apOn = false;
}

static void wifi_loop() {
  bool up = WiFi.status() == WL_CONNECTED;
  uint32_t now = millis();

  if (up && !s_wasConnected) {
    Serial.printf("[net] WLAN ok: %s\n", WiFi.localIP().toString().c_str());
    ap_stop();
    if (!s_mdnsOn && MDNS.begin(MDNS_HOST)) {
      MDNS.addService("http", "tcp", 80);
      s_mdnsOn = true;
    }
    configTzTime(TZ_INFO, "pool.ntp.org", "time.cloudflare.com", "ptbtime1.ptb.de");
    s_lastMqttTry = 0;
    s_mqttBackoff = MQTT_RETRY_MS;
  }
  if (!up && s_wasConnected) Serial.println("[net] WLAN verloren");
  s_wasConnected = up;

  if (up) return;
  if (s_cfg.ssid.isEmpty()) {
    ap_start();
    return;
  }
  // Kein WLAN nach Timeout → Setup-AP zusätzlich öffnen, STA weiter periodisch probieren
  if (!s_apOn && now - s_wifiStart > WIFI_CONNECT_TIMEOUT_MS) ap_start();
  if (s_apOn && now - s_lastWifiRetry > WIFI_RETRY_MS && WiFi.softAPgetStationNum() == 0) {
    s_lastWifiRetry = now;
    WiFi.begin(s_cfg.ssid.c_str(), s_cfg.pass.c_str());
  }
}

// ---------------------------------------------------------------------------
//  MQTT
// ---------------------------------------------------------------------------
static void mqtt_rx(char* topic, uint8_t* payload, unsigned int len) { model_apply(topic, payload, len); }

static void mqtt_loop() {
  if (s_cfg.mhost.isEmpty() || WiFi.status() != WL_CONNECTED || g.otaPct >= 0) {
    s_mqttUp = false;
    return;
  }
  if (s_mqtt.connected()) {
    s_mqtt.loop();
    s_mqttUp = true;
    // Befehle aus der UI abarbeiten
    Cmd c;
    while (xQueueReceive(s_cmdQ, &c, 0) == pdTRUE) s_mqtt.publish(c.topic, c.payload, false);
    return;
  }
  s_mqttUp = false;
  uint32_t now = millis();
  if (s_lastMqttTry && now - s_lastMqttTry < s_mqttBackoff) return;
  s_lastMqttTry = now;

  // *.local-Namen per mDNS auflösen
  IPAddress ip;
  if (s_cfg.mhost.endsWith(".local")) {
    ip = MDNS.queryHost(s_cfg.mhost.substring(0, s_cfg.mhost.length() - 6), 1500);
    if (ip == IPAddress()) {
      s_mqttBackoff = min<uint32_t>(s_mqttBackoff * 2, 60000);
      return;
    }
    s_mqtt.setServer(ip, s_cfg.mport);
  } else {
    s_mqtt.setServer(s_cfg.mhost.c_str(), s_cfg.mport);
  }

  bool ok = s_mqtt.connect(s_clientId.c_str(),
                           s_cfg.muser.isEmpty() ? nullptr : s_cfg.muser.c_str(),
                           s_cfg.mpass.isEmpty() ? nullptr : s_cfg.mpass.c_str(),
                           T_AVAIL, 1, true, "offline");
  if (ok) {
    Serial.println("[mqtt] verbunden");
    s_mqtt.publish(T_AVAIL, "online", true);
    s_mqtt.subscribe(T_STATE "#");
    s_mqttBackoff = MQTT_RETRY_MS;
    s_mqttUp = true;
  } else {
    Serial.printf("[mqtt] Fehler rc=%d\n", s_mqtt.state());
    s_mqttBackoff = min<uint32_t>(s_mqttBackoff * 2, 60000);
  }
}

static void status_publish() {
  NetStatus st;
  st.wifi = WiFi.status() == WL_CONNECTED;
  st.mqtt = s_mqttUp;
  st.ap = s_apOn;
  strlcpy(st.ip, (st.wifi ? WiFi.localIP() : WiFi.softAPIP()).toString().c_str(), sizeof(st.ip));
  model_lock();
  if (st.wifi != g.net.wifi || st.mqtt != g.net.mqtt || st.ap != g.net.ap || strcmp(st.ip, g.net.ip) != 0) {
    g.net = st;
    g.dirty |= D_NET;
  }
  model_unlock();
}

// ---------------------------------------------------------------------------
static void net_task(void*) {
  cfg_load();
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char id[8];
  snprintf(id, sizeof(id), "%02x%02x%02x", mac[3], mac[4], mac[5]);
  s_clientId = String(MQTT_CLIENT_PREFIX) + id;

  WiFi.persistent(false);
  WiFi.setHostname(MDNS_HOST);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // geringe Latenz
  WiFi.setAutoReconnect(true);
  if (!s_cfg.ssid.isEmpty()) WiFi.begin(s_cfg.ssid.c_str(), s_cfg.pass.c_str());
  s_wifiStart = millis();

  s_mqtt.setCallback(mqtt_rx);
  s_mqtt.setBufferSize(4096);
  s_mqtt.setKeepAlive(30);
  s_mqtt.setSocketTimeout(3);
  s_tcp.setTimeout(3);

  web_begin();

  uint32_t lastStatus = 0;
  for (;;) {
    if (s_apOn) s_dns.processNextRequest();
    s_web.handleClient();
    wifi_loop();
    mqtt_loop();
    if (millis() - lastStatus > 500) {
      lastStatus = millis();
      status_publish();
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

void net_begin() {
  s_cmdQ = xQueueCreate(16, sizeof(Cmd));
  xTaskCreatePinnedToCore(net_task, "net", 10240, nullptr, 1, nullptr, 0);
}

bool net_send(const char* cmd, const char* json) {
  if (!s_mqttUp) return false;
  Cmd c;
  snprintf(c.topic, sizeof(c.topic), T_CMD "%s", cmd);
  strlcpy(c.payload, json, sizeof(c.payload));
  return xQueueSend(s_cmdQ, &c, 0) == pdTRUE;
}
