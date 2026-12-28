#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include <NeoPixelBus.h>

#include "config.h"
#include "game.h"
#include "layout.h"
#include "net.h"

// ---------------------------------------------------------------- LEDs
struct Rgb { uint8_t r, g, b; };
constexpr Rgb kOff{0, 0, 0}, kWhite{150, 150, 150};
constexpr Rgb paletteColor(uint8_t i) { return {cfg::kPalette[i][0], cfg::kPalette[i][1], cfg::kPalette[i][2]}; }
constexpr Rgb kColors[4] = {paletteColor(0), paletteColor(1), paletteColor(2), paletteColor(3)};

// UART1 sendet ohne Interrupt-Sperre, damit WLAN und LEDs sich nicht stören. Fest an GPIO2 gebunden.
static_assert(cfg::kLedPin == 2, "UART1 kann nur GPIO2 (D4)");
NeoPixelBus<NeoRgbFeature, NeoEsp8266Uart1Ws2812xMethod> strip(layout::kTotal, cfg::kLedPin);
Rgb frame[layout::kTotal];

Rgb dim(Rgb c, uint8_t level) {
  return {uint8_t(c.r * level / 255), uint8_t(c.g * level / 255), uint8_t(c.b * level / 255)};
}

void clearFrame() { for (auto& p : frame) p = kOff; }

// Einzige Stelle, die auf die Kette schreibt: Helligkeit, Strombegrenzung, RGB/GRB.
void showFrame() {
  uint32_t sum = 0;
  for (const auto& p : frame) sum += p.r + p.g + p.b;
  const uint32_t budget = (cfg::kMaxMilliamps - cfg::kIdleMilliamps) * 255 / cfg::kChannelMilliamps;
  uint32_t scale = cfg::kBrightness;
  if (sum * scale / 255 > budget) scale = budget * 255 / sum;
  for (uint8_t i = 0; i < layout::kTotal; ++i) {
    const uint8_t r = frame[i].r * scale / 255, g = frame[i].g * scale / 255, b = frame[i].b * scale / 255;
    strip.SetPixelColor(i, layout::isGrb(i) ? RgbColor(g, r, b) : RgbColor(r, g, b));
  }
  strip.Show();
}

void drawNumber(uint8_t start, uint8_t value, Rgb c) {
  for (uint8_t col = 0; col < layout::kCols; ++col)
    for (uint8_t row = 0; row < layout::kRows; ++row)
      frame[layout::matrix(start, col, row)] = layout::numberPixel(value, col, row) ? c : kOff;
}

void drawLetter(uint8_t start, uint8_t slot, char letter, Rgb c) {
  for (uint8_t col = 0; col < 3; ++col)
    for (uint8_t row = 0; row < layout::kRows; ++row)
      frame[layout::matrix(start, slot * 3 + col, row)] = layout::letterPixel(letter, col, row) ? c : kOff;
}

void drawButton(uint8_t b, Rgb c) {
  for (uint8_t i = 0; i < layout::kButtonLeds; ++i) frame[layout::button(b, i)] = c;
}

// Die ersten off Positionen ab 12 Uhr im Uhrzeigersinn bleiben dunkel.
void drawRing(uint8_t off, Rgb c) {
  for (uint8_t p = off; p < layout::kRingLeds; ++p) frame[layout::ring(p)] = c;
}

// ---------------------------------------------------------------- Speicher
struct Saved {
  uint32_t magic;
  uint8_t high;
  uint8_t buttonMap[4];  // Pin-Eintrag n gehört zu Leuchtring buttonMap[n]
  uint8_t check;
};
constexpr uint32_t kMagic = 0x4C454431;
Saved saved;

// Eigener Datensatz, damit Highscore und Taster-Zuordnung älterer Versionen gültig bleiben.
struct SavedInitials {
  char c[2];
  uint8_t check;
};
constexpr int kInitialsAddr = 16;
static_assert(sizeof(Saved) <= kInitialsAddr, "Datensätze überlappen");
SavedInitials savedInitials;

uint8_t checksum(const SavedInitials& s) { return (0x5A ^ s.c[0]) * 31 + s.c[1]; }
bool isLetter(char c) { return c >= 'A' && c <= 'Z'; }

uint8_t checksum(const Saved& s) {
  uint8_t c = 0xA5 ^ s.high;
  for (uint8_t m : s.buttonMap) c = c * 31 + m;
  return c;
}

void save() {
  saved.magic = kMagic;
  saved.check = checksum(saved);
  EEPROM.put(0, saved);
  savedInitials.check = checksum(savedInitials);
  EEPROM.put(kInitialsAddr, savedInitials);
  if (!EEPROM.commit()) Serial.println(F("Speichern fehlgeschlagen"));
}

void load() {
  EEPROM.begin(kInitialsAddr + sizeof(SavedInitials));
  EEPROM.get(0, saved);
  uint8_t seen = 0;
  for (uint8_t m : saved.buttonMap) if (m < 4) seen |= 1 << m;
  if (saved.magic != kMagic || saved.check != checksum(saved) || seen != 15 || saved.high > cfg::kMaxScore)
    saved = {kMagic, 0, {0, 1, 2, 3}, 0};
  EEPROM.get(kInitialsAddr, savedInitials);
  if (savedInitials.check != checksum(savedInitials) || !isLetter(savedInitials.c[0]) || !isLetter(savedInitials.c[1]))
    savedInitials = {{0, 0}, 0};
}

// ---------------------------------------------------------------- Taster
bool stableDown[4], lastRaw[4];
uint32_t rawSince[4];

// Bitmaske neu gedrückter Taster, nach Pin-Eintrag sortiert
uint8_t pollPins() {
  uint8_t pressed = 0;
  const uint32_t now = millis();
  for (uint8_t i = 0; i < 4; ++i) {
    const bool raw = digitalRead(cfg::kButtonPins[i]) == LOW;
    if (raw != lastRaw[i]) { lastRaw[i] = raw; rawSince[i] = now; }
    if (raw != stableDown[i] && now - rawSince[i] >= cfg::kDebounceMs) {
      stableDown[i] = raw;
      if (raw) pressed |= 1 << i;
    }
  }
  return pressed;
}

// Bitmaske neu gedrückter Taster, nach Leuchtring sortiert
uint8_t pollButtons() {
  const uint8_t pins = pollPins();
  uint8_t rings = 0;
  for (uint8_t i = 0; i < 4; ++i) if (pins >> i & 1) rings |= 1 << saved.buttonMap[i];
  return rings;
}

template <typename Poll>
uint8_t waitPress(Poll poll) {
  for (;;) {
    if (const uint8_t p = poll()) return p;
    delay(1);
  }
}

uint8_t lowestBit(uint8_t m) { uint8_t i = 0; while (!(m >> i & 1)) ++i; return i; }

// ---------------------------------------------------------------- Setup-Modus
[[noreturn]] void runNetworkSetup() {
  clearFrame();
  drawRing(0, kColors[kBlue]);
  showFrame();
  net::runSetupAp();
}

void runSetup() {
  Serial.println(F("Setup-Modus"));
  // 1. Lauflicht durch die ganze Kette, dann alle Farben
  for (uint8_t i = 0; i < layout::kTotal; ++i) {
    clearFrame(); frame[i] = kWhite; showFrame(); delay(30);
  }
  for (const Rgb& c : kColors) {
    clearFrame();
    drawRing(0, c); drawNumber(layout::kHighStart, 88, c); drawNumber(layout::kScoreStart, 88, c);
    for (uint8_t b = 0; b < 4; ++b) drawButton(b, c);
    showFrame(); delay(700);
  }
  // 2. Taster anlernen: den jeweils weiß leuchtenden drücken
  while (pollPins(), stableDown[0] || stableDown[1] || stableDown[2] || stableDown[3]) delay(1);
  uint8_t used = 0;
  for (uint8_t ringNo = 0; ringNo < 4; ++ringNo) {
    clearFrame(); drawButton(ringNo, kWhite); showFrame();
    uint8_t pin;
    do pin = lowestBit(waitPress(pollPins)); while (used >> pin & 1);
    used |= 1 << pin;
    saved.buttonMap[pin] = ringNo;
  }
  save();
  // 3. Auswahl: grün = fertig, blau = Netzwerk einrichten, rot = Highscore löschen
  clearFrame();
  drawNumber(layout::kHighStart, saved.high, kColors[kGreen]);
  drawButton(0, kColors[kGreen]); drawButton(3, kColors[kRed]);
  drawButton(1, kColors[kBlue]);
  showFrame();
  for (;;) {
    const uint8_t b = lowestBit(waitPress(pollButtons));
    if (b == 0) return;
    if (b == 1) runNetworkSetup();
    if (b == 3) { saved.high = 0; savedInitials = {{0, 0}, 0}; save(); return; }
  }
}

// ---------------------------------------------------------------- Spiel
Game game;

uint32_t rng(uint32_t bound) { return random(bound); }

void draw(uint32_t now) {
  const uint32_t t = now - game.phaseStart;
  const bool blink = t / 200 % 2 == 0;
  clearFrame();
  const bool idleInitials = game.phase == Phase::Idle && game.allTimeHigh > 0 &&
                            (game.round == 0 || game.newRecord || t >= cfg::kLastScoreMs);
  if (game.phase == Phase::Initials) {
    // Die aktive Stelle blinkt; nach jedem Druck ist der Buchstabe sofort zu sehen.
    if (game.slot == 1) drawLetter(layout::kScoreStart, 0, game.entry[0], kColors[kYellow]);
    if (t % 800 < 600) drawLetter(layout::kScoreStart, game.slot, game.entry[game.slot], kColors[kYellow]);
  } else if (idleInitials) {
    for (uint8_t i = 0; i < 2; ++i) drawLetter(layout::kScoreStart, i, game.initials[i], kColors[kGreen]);
  } else {
    drawNumber(layout::kScoreStart, game.score, kColors[kYellow]);
  }

  const bool playing = game.phase == Phase::Ready || game.phase == Phase::Round || game.phase == Phase::Hit;
  if (playing) {
    drawNumber(layout::kHighStart, game.sessionHigh, kColors[kRed]);
  } else if (!(game.phase == Phase::Over && game.newRecord && !blink)) {  // neuer Rekord blinkt
    drawNumber(layout::kHighStart, game.allTimeHigh, kColors[kGreen]);
  }

  switch (game.phase) {
    case Phase::Idle: {  // Farben wandern um die Anzeige, Taster atmen
      const uint8_t shift = t / 120 % layout::kRingLeds;
      for (uint8_t p = 0; p < layout::kRingLeds; ++p)
        frame[layout::ring(p + shift)] = dim(kColors[p / 4], 120);
      const uint32_t w = t / 6 % 400;
      const uint8_t level = 40 + (w < 200 ? w : 400 - w);
      for (uint8_t b = 0; b < 4; ++b) drawButton(b, dim(kColors[b], level));
      break;
    }
    case Phase::Round:
      drawRing(layout::kRingLeds - game.ringLit(now), kColors[game.target]);
      for (uint8_t b = 0; b < 4; ++b) drawButton(b, kColors[game.buttons[b]]);
      break;
    case Phase::Over:
      if (blink) {
        drawRing(0, kColors[game.won ? kGreen : kRed]);
        drawButton(game.correctButton(), kColors[game.target]);  // zeigt den richtigen Taster
      }
      break;
    case Phase::Initials:
      drawButton(cfg::kNextLetterButton, kColors[kYellow]);
      drawButton(cfg::kConfirmButton, kColors[kGreen]);
      break;
    case Phase::Ready:
    case Phase::Hit:
      break;
  }
}

void setup() {
  Serial.setRxBufferSize(512);
  Serial.begin(115200);
  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);
  WiFi.forceSleepBegin();
  for (uint8_t pin : cfg::kButtonPins) pinMode(pin, INPUT_PULLUP);
  strip.Begin();
  clearFrame();
  showFrame();
  load();
  delay(50);
  Serial.printf("\nGw/oN, Highscore %u, Initialen %s, Taster-Zuordnung %u%u%u%u\n", saved.high,
                savedInitials.c[0] ? "vorhanden" : "fehlen",
                saved.buttonMap[0], saved.buttonMap[1], saved.buttonMap[2], saved.buttonMap[3]);
  net::begin();
  bool held = false;
  for (uint8_t pin : cfg::kButtonPins) held |= digitalRead(pin) == LOW;
  if (held) runSetup();
  net::startStation();
  game.allTimeHigh = saved.high;
  game.initials[0] = savedInitials.c[0];
  game.initials[1] = savedInitials.c[1];
  game.phaseStart = millis();
  if (saved.high > 0 && !savedInitials.c[0]) game.askInitials(millis());  // Rekord ohne Initialen: nachfragen
}

void loop() {
  static uint32_t lastFrame = 0;
  static uint32_t gameStart = 0;
  static Phase lastPhase = Phase::Idle;
  const uint8_t pressed = pollButtons();
  const uint32_t now = millis();
  if (pressed && game.phase == Phase::Idle) randomSeed(micros() ^ RANDOM_REG32);
  net::loop();
  if (net::updating()) {  // Spiel ruht, die runde Anzeige zeigt den Fortschritt
    if (now - lastFrame >= 100) {
      lastFrame = now;
      clearFrame();
      drawRing(layout::kRingLeds - net::updateLeds(), kColors[kBlue]);
      showFrame();
    }
    return;
  }
  if (game.phase == Phase::Idle && net::takeHighscoreReset()) {
    saved.high = game.allTimeHigh = game.sessionHigh = 0;
    savedInitials = {{0, 0}, 0};
    game.initials[0] = game.initials[1] = 0;
    game.newRecord = false;
    save();
    net::publishState();
  }
  const uint8_t scoreBefore = game.score;
  game.update(now, pressed, rng);
  if (game.score > scoreBefore) {
    stats.hit(game.target, game.correctButton(), game.lastReaction);
    trial.hit(game.target, game.lastReaction);
  }

  if (game.phase != lastPhase) {
    if (game.phase == Phase::Ready) gameStart = now;
    if (game.phase == Phase::Round)
      Serial.printf("Runde %u, Zeit %u ms, richtig: Taster %u\n", game.round,
                    unsigned(Game::roundMs(game.round)), game.correctButton() + 1);
    if (game.phase == Phase::Over) {
      Serial.printf("Ende, Punkte %u, Highscore %u\n", game.score, game.allTimeHigh);
      if (game.newRecord) { saved.high = game.allTimeHigh; savedInitials = {{0, 0}, 0}; save(); }
      net::gameEnded((now - gameStart) / 1000);
    }
    if (lastPhase == Phase::Initials && game.initials[0]) {
      savedInitials.c[0] = game.initials[0];
      savedInitials.c[1] = game.initials[1];
      save();
      Serial.printf("Initialen %c%c gespeichert\n", game.initials[0], game.initials[1]);
    }
    if (game.phase != Phase::Hit) net::publishState();
  }
  if (game.phase != lastPhase || now - lastFrame >= 20) {
    lastPhase = game.phase;
    lastFrame = now;
    draw(now);
    showFrame();
  }
  delay(0);
}
