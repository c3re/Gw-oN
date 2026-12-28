#include "net.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <ESPAsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <Updater.h>
#include <WebAuthentication.h>
#include <time.h>

#include "config.h"
#include "mqtt_client.h"
#include "page.h"
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "include/secrets.h fehlt: secrets.example.h kopieren und ein Kennwort setzen"
#endif
static_assert(sizeof(AP_PASSWORD) >= 13, "AP_PASSWORD braucht mindestens 12 Zeichen");

Stats stats;
Trial trial;

namespace net {
namespace {
const char* const kReasons[] = {"wrong", "timeout", "won"};
const char* const kColorNames[] = {"red", "blue", "yellow", "green"};
const char* const kPhases[] = {"idle", "ready", "playing", "playing", "over", "initials"};

struct Settings {
  String ssid, wifiPass, mqttHost, mqttUser, mqttPass, mqttTopic = "gwon";
  uint16_t mqttPort = 1883;
} settings;

AsyncWebServer server(80);
GwonMqtt mqtt;
DNSServer dns;
bool apMode = false, online = false;
String topicAvailability;

// Von den Web-Handlern gesetzt, in loop() abgearbeitet: Handler schreiben nie selbst in den Flash.
Settings pending;
bool saveSettingsRequested = false, resetStatsRequested = false, resetHighRequested = false;
bool restartRequested = false, mqttHello = false;
uint32_t restartAt = 0, lastMqttTry = 0;
uint32_t loopMax = 0, loopMaxPrevious = 0;  // längste Lücke zwischen zwei Durchläufen, je 10 s

AsyncWebServerRequest* uploadOwner = nullptr;
bool uploadOk = false;
size_t uploadDone = 0, uploadTotal = 1;
uint32_t uploadLast = 0;
constexpr uint32_t kUploadStallMs = 20000;

// ------------------------------------------------------------ Dateien
bool writeFile(const char* path, const uint8_t* data, size_t len) {
  File f = LittleFS.open("/tmp", "w");
  const bool ok = f && f.write(data, len) == len;
  f.close();
  return ok && LittleFS.rename("/tmp", path);  // erst nach vollständigem Schreiben ersetzen
}

void saveStats() {
  stats.check = stats.checksum();
  if (!writeFile("/stats.bin", reinterpret_cast<const uint8_t*>(&stats), Stats::storedSize()))
    Serial.println(F("Statistik nicht gespeichert"));
}

void saveTrial() {
  trial.check = trial.checksum();
  if (!writeFile("/trial.bin", reinterpret_cast<const uint8_t*>(&trial), sizeof(trial)))
    Serial.println(F("Farbtest nicht gespeichert"));
}

// Nach loadStats(): Beim ersten Mal liefert die Gesamtstatistik die Vergleichswerte.
void loadTrial() {
  File f = LittleFS.open("/trial.bin", "r");
  if (f) {
    if (f.read(reinterpret_cast<uint8_t*>(&trial), sizeof(trial)) != int(sizeof(trial))) trial = Trial{};
    f.close();
  }
  if (trial.valid() && trial.palette == cfg::kPaletteId) return;
  trial.start(cfg::kPaletteId, stats);
  saveTrial();
}

void loadStats() {
  stats.reset();
  File f = LittleFS.open("/stats.bin", "r");
  if (!f) return;
  const bool ok = f.size() == Stats::storedSize() &&
                  f.read(reinterpret_cast<uint8_t*>(&stats), Stats::storedSize()) == int(Stats::storedSize());
  f.close();
  if (!ok || !stats.valid()) stats.reset();
}

void saveSettings(const Settings& s) {
  JsonDocument d;
  d["ssid"] = s.ssid; d["wifiPass"] = s.wifiPass;
  d["mqttHost"] = s.mqttHost; d["mqttPort"] = s.mqttPort; d["mqttTopic"] = s.mqttTopic;
  d["mqttUser"] = s.mqttUser; d["mqttPass"] = s.mqttPass;
  String out;
  serializeJson(d, out);
  if (!writeFile("/config.json", reinterpret_cast<const uint8_t*>(out.c_str()), out.length()))
    Serial.println(F("Einstellungen nicht gespeichert"));
}

void loadSettings() {
  File f = LittleFS.open("/config.json", "r");
  if (!f) return;
  JsonDocument d;
  if (!deserializeJson(d, f)) {
    settings.ssid = d["ssid"] | ""; settings.wifiPass = d["wifiPass"] | "";
    settings.mqttHost = d["mqttHost"] | ""; settings.mqttPort = d["mqttPort"] | 1883;
    settings.mqttTopic = d["mqttTopic"] | "gwon";
    settings.mqttUser = d["mqttUser"] | ""; settings.mqttPass = d["mqttPass"] | "";
  }
  f.close();
}

// ------------------------------------------------------------ JSON
void fillState(JsonObject o) {
  const bool active = game.phase == Phase::Round || game.phase == Phase::Hit;
  o["phase"] = kPhases[uint8_t(game.phase)];
  o["round"] = active ? game.round : 0;
  o["score"] = game.score;
  o["session_high"] = game.sessionHigh;
  o["highscore"] = game.allTimeHigh;
  o["initials"] = game.initials[0] ? String(game.initials[0]) + game.initials[1] : String();
}

void fillRecord(JsonObject o, const GameRecord& r) {
  o["ended_at"] = r.endedAt;
  o["score"] = r.score;
  o["reason"] = kReasons[r.reason];
  o["avg_reaction_ms"] = r.avgReaction;
}

void fillStats(JsonObject o) {
  o["games"] = stats.games;
  o["avg_score"] = stats.games ? round(10.0 * stats.points / stats.games) / 10 : 0;
  o["play_seconds"] = stats.playSeconds;
  o["avg_reaction_ms"] = stats.total().avg();
  for (uint8_t i = 0; i < 3; ++i) o["ended"][kReasons[i]] = stats.reasons[i];
  for (uint8_t i = 0; i < 4; ++i) o["reaction_by_color"][kColorNames[i]] = stats.byColor[i].avg();
  // von links nach rechts, die Kette läuft von rechts nach links
  for (int8_t i = 3; i >= 0; --i) o["reaction_by_button"].add(stats.byButton[i].avg());
}

void fillTrial(JsonObject o) {
  o["palette"] = trial.palette;
  o["games"] = trial.games;
  o["goal"] = cfg::kTrialGames;
  o["games_before"] = trial.gamesBefore;
  for (uint8_t i = 0; i < 4; ++i) {
    const Trial::PerColor& c = trial.color[i];
    JsonObject j = o["colors"][kColorNames[i]].to<JsonObject>();
    const double n = c.hits.count, mean = n ? c.hits.ms / n : 0;
    j["hits"] = c.hits.count;
    j["avg_ms"] = c.hits.avg();
    j["sd_ms"] = n > 1 ? int(sqrt(max(0.0, (double(c.squares) - n * mean * mean) / (n - 1)))) : 0;
    j["hits_before"] = trial.before[i].count;
    j["avg_ms_before"] = trial.before[i].avg();
    j["timeouts"] = c.timeouts;
    j["wrong"] = c.wrong();
    for (uint8_t k = 0; k < 4; ++k) if (c.pressed[k]) j["pressed"][kColorNames[k]] = c.pressed[k];
  }
}

void publish(const char* sub, bool retain, const JsonDocument& d) {
  if (!mqtt.connected()) return;
  String out;
  serializeJson(d, out);
  mqtt.publish((settings.mqttTopic + sub).c_str(), 0, retain, out.c_str());
}

void publishStats() {
  JsonDocument d;
  fillStats(d.to<JsonObject>());
  publish("/stats", true, d);
  d.clear();
  fillTrial(d.to<JsonObject>());
  publish("/trial", true, d);
}

// ------------------------------------------------------------ Web
// Digest-Anmeldung mit selbst vergebenen, befristeten Nonces und steigendem Zähler (nc):
// Die Prüfung der Bibliothek allein würde eine mitgeschnittene Anmeldung erneut annehmen.
constexpr char kRealm[] = "Gw/oN";
constexpr uint32_t kNonceLifeMs = 3600000;
struct Nonce { String value; uint32_t issued, lastNc; } nonces[4];
uint8_t nextNonce = 0;

// Feld aus dem Authorization-Header. Doppelte Felder sind ungültig, damit beide Prüfungen dasselbe lesen.
bool authField(const String& header, const char* name, String& out) {
  bool found = false;
  for (int from = 0; from >= 0 && from < int(header.length());) {
    const int comma = header.indexOf(',', from);
    String part = header.substring(from, comma < 0 ? header.length() : comma);
    from = comma < 0 ? -1 : comma + 1;
    part.trim();
    const int eq = part.indexOf('=');
    if (eq < 0 || part.substring(0, eq) != name) continue;
    if (found) return false;
    found = true;
    out = part.substring(eq + 1);
    if (out.startsWith("\"")) {  // nur ein vollständiges Paar, wie es die Bibliothek entfernt
      if (out.length() < 2 || !out.endsWith("\"")) return false;
      out = out.substring(1, out.length() - 1);
    }
    if (out.indexOf('"') >= 0) return false;
  }
  return found;
}

bool digestMatches(AsyncWebServerRequest* r, const char* nonce) {
  return checkDigestAuthentication(r->authChallenge().c_str(), r->methodToString(), "admin", AP_PASSWORD, kRealm, false,
                                   nonce, nullptr, r->url().c_str());
}

// Verbraucht den Zähler, darf also je Anfrage nur einmal aufgerufen werden.
bool login(AsyncWebServerRequest* r) {
  String value, nc;
  if (!authField(r->authChallenge(), "nonce", value) || !authField(r->authChallenge(), "nc", nc)) return false;
  if (nc.length() != 8) return false;  // genau 8 Hex-Ziffern, sonst läse die Bibliothek evtl. einen anderen Wert
  for (const char c : nc) if (!isxdigit(static_cast<unsigned char>(c))) return false;
  const uint32_t count = strtoul(nc.c_str(), nullptr, 16);
  for (Nonce& n : nonces) {
    if (n.value.isEmpty() || n.value != value) continue;
    if (millis() - n.issued > kNonceLifeMs || count <= n.lastNc || !digestMatches(r, value.c_str())) return false;
    n.lastNc = count;
    return true;
  }
  return false;
}

// Schutz vor DNS-Rebinding: nur die eigenen Adressen gelten als Ziel.
bool knownHost(AsyncWebServerRequest* r) {
  String host = r->host();
  const int colon = host.indexOf(':');
  if (colon >= 0) host.remove(colon);
  host.toLowerCase();
  if (apMode) return host == WiFi.softAPIP().toString();
  return host == WiFi.localIP().toString() || host == cfg::kHostname || host == String(cfg::kHostname) + ".local";
}

// Der eigene Header verhindert, dass fremde Webseiten die Anmeldung im Browser missbrauchen.
// Im Einrichtungs-WLAN schützt bereits dessen Kennwort (gleich dem Admin-Kennwort).
bool sameSite(AsyncWebServerRequest* r) { return r->hasHeader("X-Gwon") && knownHost(r); }
bool allowed(AsyncWebServerRequest* r) { return sameSite(r) && (apMode || login(r)); }

bool deny(AsyncWebServerRequest* r) {
  if (!sameSite(r)) {
    r->send(403, "text/plain", "Nicht erlaubt");
    return true;
  }
  if (apMode || login(r)) return false;
  Nonce& n = nonces[nextNonce++ % 4];
  char hex[33];
  snprintf(hex, sizeof hex, "%08x%08x%08x%08x", unsigned(ESP.random()), unsigned(ESP.random()), unsigned(ESP.random()), unsigned(ESP.random()));
  n = {hex, millis(), 0};
  // stale: Kennwort war richtig, nur die Nonce nicht mehr gültig. Der Browser wiederholt dann ohne Nachfrage.
  const bool stale = !r->authChallenge().isEmpty() && digestMatches(r, nullptr);
  AsyncWebServerResponse* res = r->beginResponse(401, "text/plain", "Anmeldung erforderlich");
  res->addHeader("WWW-Authenticate", String("Digest realm=\"") + kRealm + "\", qop=\"auth\", algorithm=MD5, nonce=\"" + hex + "\"" + (stale ? ", stale=true" : ""));
  r->send(res);
  return true;
}

void sendJson(AsyncWebServerRequest* r, const JsonDocument& d) {
  AsyncResponseStream* res = r->beginResponseStream("application/json");
  res->addHeader("Cache-Control", "no-store");
  serializeJson(d, *res);
  r->send(res);
}

void onStatus(AsyncWebServerRequest* r) {
  JsonDocument d;
  fillState(d["state"].to<JsonObject>());
  fillStats(d["stats"].to<JsonObject>());
  fillTrial(d["trial"].to<JsonObject>());
  JsonArray recent = d["recent"].to<JsonArray>();
  for (uint8_t i = 0; i < stats.recentSize(); ++i) fillRecord(recent.add<JsonObject>(), stats.recentAt(i));
  JsonObject sys = d["system"].to<JsonObject>();
  sys["setup"] = apMode;
  sys["wifi_dbm"] = apMode ? 0 : WiFi.RSSI();
  sys["mqtt"] = settings.mqttHost.isEmpty() ? "off" : mqtt.connected() ? "connected" : "disconnected";
  sys["free_heap"] = ESP.getFreeHeap();
  sys["uptime"] = millis() / 1000;
  sys["max_loop_ms"] = max(loopMax, loopMaxPrevious);
  sys["build"] = __DATE__ " " __TIME__;
  sendJson(r, d);
}

void onGetConfig(AsyncWebServerRequest* r) {
  if (deny(r)) return;
  JsonDocument d;  // Kennwörter werden nie ausgegeben
  d["ssid"] = settings.ssid; d["wifiPassSet"] = !settings.wifiPass.isEmpty();
  d["mqttHost"] = settings.mqttHost; d["mqttPort"] = settings.mqttPort; d["mqttTopic"] = settings.mqttTopic;
  d["mqttUser"] = settings.mqttUser; d["mqttPassSet"] = !settings.mqttPass.isEmpty();
  sendJson(r, d);
}

void onSetConfig(AsyncWebServerRequest* r) {
  if (deny(r)) return;
  auto arg = [r](const char* name) { return r->hasParam(name, true) ? r->getParam(name, true)->value() : String(); };
  Settings s = settings;
  const String ssid = arg("ssid"), topic = arg("mqttTopic");
  const long port = arg("mqttPort").toInt();
  if (ssid.isEmpty() || ssid.length() > 32) return r->send(400, "text/plain", "WLAN-Name fehlt oder ist zu lang");
  if (arg("wifiPass").length() > 63) return r->send(400, "text/plain", "WLAN-Kennwort ist zu lang");
  if (port < 1 || port > 65535) return r->send(400, "text/plain", "MQTT-Port ist ungültig");
  if (topic.isEmpty() || topic.length() > 64 || topic.indexOf('#') >= 0 || topic.indexOf('+') >= 0)
    return r->send(400, "text/plain", "MQTT-Topic ist ungültig");
  // Leeres Kennwortfeld heißt: unverändert. Bei neuem WLAN oder Broker gilt das alte Kennwort nicht weiter.
  if (!arg("wifiPass").isEmpty() || ssid != s.ssid) s.wifiPass = arg("wifiPass");
  if (!arg("mqttPass").isEmpty() || arg("mqttHost") != s.mqttHost || arg("mqttUser") != s.mqttUser)
    s.mqttPass = arg("mqttPass");
  s.ssid = ssid; s.mqttHost = arg("mqttHost"); s.mqttPort = port;
  s.mqttTopic = topic; s.mqttUser = arg("mqttUser");
  pending = s;
  saveSettingsRequested = true;
  r->send(200, "text/plain", "Gespeichert, Neustart");
}

void onReset(AsyncWebServerRequest* r) {
  if (deny(r)) return;
  const String what = r->hasParam("what", true) ? r->getParam("what", true)->value() : String();
  if (what == "stats") resetStatsRequested = true;
  else if (what == "highscore") resetHighRequested = true;
  else return r->send(400, "text/plain", "Unbekannt");
  r->send(200, "text/plain", "Gelöscht");
}

void onUpload(AsyncWebServerRequest* r, const String&, size_t index, uint8_t* data, size_t len, bool final) {
  if (index == 0) {
    if (uploadOwner || !allowed(r)) return;
    uploadOwner = r;
    uploadOk = false;
    uploadDone = 0;
    uploadLast = millis();
    uploadTotal = r->contentLength() ? r->contentLength() : 1;
    r->onDisconnect([r] {
      if (uploadOwner != r) return;
      if (Update.isRunning()) Update.end();  // Abbruch: alte Firmware bleibt aktiv
      uploadOwner = nullptr;
    });
    Update.runAsync(true);
    Update.begin((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000, U_FLASH);
  }
  if (uploadOwner != r || Update.hasError()) return;
  if (Update.write(data, len) != len) return;
  uploadDone = index + len;
  uploadLast = millis();
  if (final) uploadOk = Update.end(true);
}

void onUploadDone(AsyncWebServerRequest* r) {
  if (uploadOwner != r) {  // sonst hat onUpload die Anmeldung schon geprüft
    if (!deny(r)) r->send(409, "text/plain", "Keine Datei oder es läuft bereits ein Update");
    return;
  }
  if (uploadOk) { restartRequested = true; r->send(200, "text/plain", "Aufgespielt, Neustart"); }
  else r->send(400, "text/plain", "Update fehlgeschlagen: " + Update.getErrorString());
}

void startServer() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
    AsyncWebServerResponse* res = r->beginResponse(200, "text/html; charset=utf-8",
                                                   reinterpret_cast<const uint8_t*>(kPage), sizeof(kPage) - 1);
    res->addHeader("Content-Security-Policy",
                   "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
                   "connect-src 'self'; img-src data:; frame-ancestors 'none'");
    r->send(res);
  });
  server.on("/api/status", HTTP_GET, onStatus);
  server.on("/api/config", HTTP_GET, onGetConfig);
  server.on("/api/config", HTTP_POST, onSetConfig);
  server.on("/api/reset", HTTP_POST, onReset);
  server.on("/api/update", HTTP_POST, onUploadDone, onUpload);
  server.onNotFound([](AsyncWebServerRequest* r) {
    if (apMode) r->redirect("http://192.168.4.1/"); else r->send(404, "text/plain", "Nicht gefunden");
  });
  server.begin();
}

// ------------------------------------------------------------ USB
// Zeile "config {json}": nur genannte Felder ändern sich. Kennwörter werden nie ausgegeben.
void runSerial() {
  static String line;
  while (Serial.available()) {
    const char c = Serial.read();
    if (c != '\n') {
      if (line.length() < 500) line += c;
      continue;
    }
    if (line.startsWith("config ")) {
      JsonDocument d;
      if (deserializeJson(d, line.c_str() + 7)) {
        Serial.println(F("config: ungueltig"));
      } else {
        pending = settings;
        auto take = [&d](const char* key, String& to) { if (d[key].is<const char*>()) to = d[key].as<const char*>(); };
        take("ssid", pending.ssid); take("wifiPass", pending.wifiPass);
        take("mqttHost", pending.mqttHost); take("mqttTopic", pending.mqttTopic);
        take("mqttUser", pending.mqttUser); take("mqttPass", pending.mqttPass);
        pending.mqttPort = d["mqttPort"] | pending.mqttPort;
        saveSettingsRequested = true;
        Serial.println(F("config: gespeichert, Neustart"));
      }
    }
    line = "";
  }
}

// ------------------------------------------------------------ Laufend
void runRequests() {
  if (saveSettingsRequested) {
    saveSettingsRequested = false;
    saveSettings(pending);
    restartRequested = true;
  }
  if (resetStatsRequested) {
    resetStatsRequested = false;
    stats.reset();
    saveStats();
    trial = Trial{};
    trial.start(cfg::kPaletteId, stats);
    saveTrial();
    publishStats();
  }
  // Funkabbruch mitten im Update: aufgeben, damit das Spiel nicht stehen bleibt. Die alte Firmware bleibt aktiv.
  if (uploadOwner && !restartRequested && millis() - uploadLast > kUploadStallMs) {
    AsyncWebServerRequest* r = uploadOwner;
    uploadOwner = nullptr;
    if (Update.isRunning()) Update.end();
    Serial.println(F("Update abgebrochen, keine Daten mehr"));
    // Nicht abort(): das löscht den Client sofort und greift danach noch auf ihn zu.
    // close() trennt erst beim nächsten Poll, danach räumt die Bibliothek die Anfrage selbst auf.
    r->client()->close();
  }
  if (restartRequested && !restartAt) restartAt = millis() + 1000;  // Antwort noch ausliefern
  if (restartAt && int32_t(millis() - restartAt) >= 0) ESP.restart();
}

void runMqtt() {
  if (settings.mqttHost.isEmpty()) return;
  mqtt.loop();
  if (mqttHello) {
    mqttHello = false;
    mqtt.publish(topicAvailability.c_str(), 0, true, "online");
    publishState();
    publishStats();
  }
  if (online && mqtt.disconnected() && millis() - lastMqttTry >= 10000) {
    lastMqttTry = millis();
    mqtt.connect();
  }
}
}  // namespace

void begin() {
  if (!LittleFS.begin()) Serial.println(F("Dateisystem fehlt"));  // formatiert bei Bedarf selbst
  loadSettings();
  loadStats();
  loadTrial();
  Serial.printf("Spiele %u, frei fuer Update %u, Heap %u\n", stats.games, ESP.getFreeSketchSpace(), ESP.getFreeHeap());
}

void startStation() {
  if (settings.ssid.isEmpty()) {
    Serial.println(F("WLAN nicht eingerichtet"));
    return;
  }
  WiFi.forceSleepWake();
  delay(1);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.hostname(cfg::kHostname);
  WiFi.setAutoReconnect(true);
  WiFi.begin(settings.ssid.c_str(), settings.wifiPass.c_str());
  configTime("CET-1CEST,M3.5.0,M10.5.0/3", "de.pool.ntp.org");
  startServer();
  if (!settings.mqttHost.isEmpty()) {
    topicAvailability = settings.mqttTopic + "/availability";
    mqtt.setServer(settings.mqttHost.c_str(), settings.mqttPort);
    if (!settings.mqttUser.isEmpty()) mqtt.setCredentials(settings.mqttUser.c_str(), settings.mqttPass.c_str());
    mqtt.setWill(topicAvailability.c_str(), 0, true, "offline");
    mqtt.onConnect([](bool) { mqttHello = true; Serial.println(F("MQTT verbunden")); });
    mqtt.onDisconnect([](espMqttClientTypes::DisconnectReason why) { Serial.printf("MQTT getrennt (%u)\n", unsigned(why)); });
  }
}

void runSetupAp() {
  apMode = true;
  WiFi.forceSleepWake();
  delay(1);
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(cfg::kApName, AP_PASSWORD);
  dns.start(53, "*", WiFi.softAPIP());  // Handys öffnen die Seite dadurch von selbst
  startServer();
  Serial.println(F("Einrichtung: http://192.168.4.1/"));
  const uint32_t start = millis();
  for (;;) {
    dns.processNextRequest();
    runRequests();
    if (!uploadOwner && millis() - start >= cfg::kApTimeoutMs) ESP.restart();
    delay(1);
  }
}

void loop() {
  static uint32_t last = millis(), window = millis();
  loopMax = max(loopMax, uint32_t(millis() - last));
  last = millis();
  if (last - window >= 10000) { window = last; loopMaxPrevious = loopMax; loopMax = 0; }
  runSerial();
  runRequests();
  if (settings.ssid.isEmpty()) return;
  const bool now = WiFi.status() == WL_CONNECTED;
  if (now != online) {
    online = now;
    if (online) {
      Serial.printf("WLAN verbunden: http://%s/ oder http://%s.local/\n", WiFi.localIP().toString().c_str(), cfg::kHostname);
      static bool mdnsStarted = false;
      if (!mdnsStarted) { mdnsStarted = MDNS.begin(cfg::kHostname); MDNS.addService("http", "tcp", 80); }
      lastMqttTry = millis() - 10000;
    } else {
      Serial.println(F("WLAN getrennt"));
    }
  }
  if (online) MDNS.update();
  runMqtt();
}

bool updating() { return uploadOwner != nullptr; }
uint8_t updateLeds() { return uploadDone * 16 / uploadTotal; }
bool takeHighscoreReset() { const bool r = resetHighRequested; resetHighRequested = false; return r; }

void publishState() {
  JsonDocument d;
  fillState(d.to<JsonObject>());
  publish("/state", true, d);
}

void gameEnded(uint32_t seconds) {
  const time_t t = time(nullptr);
  const GameRecord& r = stats.end(game.score, game.endReason, seconds, t > 1700000000 ? uint32_t(t) : 0);
  trial.end(game.target, game.endReason, game.wrongColor);
  saveStats();
  saveTrial();
  JsonDocument d;
  fillRecord(d.to<JsonObject>(), r);
  d["duration_s"] = seconds;
  d["new_record"] = game.newRecord;
  publish("/game", false, d);
  publishStats();
}
}  // namespace net
