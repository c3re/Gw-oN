// Spielregeln als Zustandsautomat. Zeit und Zufall kommen von außen, damit am Rechner testbar.
#pragma once
#include <stdint.h>
#include "config.h"
#include "layout.h"

enum Color : uint8_t { kRed, kBlue, kYellow, kGreen };
enum class EndReason : uint8_t { Wrong, Timeout, Won };
enum class Phase : uint8_t { Idle, Ready, Round, Hit, Over, Initials };

class Game {
 public:
  using Rng = uint32_t (*)(uint32_t bound);  // liefert 0..bound-1

  Phase phase = Phase::Idle;
  uint8_t buttons[4] = {kRed, kBlue, kYellow, kGreen};  // Farbe je Taster, jede genau einmal
  uint8_t target = kRed;                                // Farbe der runden Anzeige
  uint16_t round = 0;
  uint8_t score = 0;
  uint8_t sessionHigh = 0;   // bester Wert seit dem Einschalten (rot)
  uint8_t allTimeHigh = 0;   // ewiger Highscore (grün)
  char initials[2] = {0, 0}; // zum ewigen Highscore, 0 = noch keine
  char entry[2] = {'A', 'A'};
  uint8_t slot = 0;          // Stelle, die gerade eingegeben wird
  bool newRecord = false;
  bool won = false;
  EndReason endReason = EndReason::Wrong;
  uint8_t wrongColor = 255;   // gedrückte Farbe bei falschem Taster, 255 = mehrere zugleich
  uint32_t lastReaction = 0;  // ms des letzten Treffers
  uint32_t phaseStart = 0;

  // 0 = kein Zeitlimit
  static uint32_t roundMs(uint16_t r) {
    if (r <= cfg::kUntimedRounds) return 0;
    uint32_t ms = cfg::kFirstTimedMs;
    for (uint16_t i = cfg::kUntimedRounds + 1; i < r && ms > cfg::kMinRoundMs; ++i)
      ms = ms * cfg::kSpeedPercent / 100;
    return ms < cfg::kMinRoundMs ? cfg::kMinRoundMs : ms;
  }

  // Noch leuchtende LEDs der runden Anzeige
  uint8_t ringLit(uint32_t now) const {
    const uint32_t total = roundMs(round);
    if (!total) return layout::kRingLeds;
    const uint32_t t = now - phaseStart;
    return t >= total ? 0 : layout::kRingLeds - t * layout::kRingLeds / total;
  }

  // pressed: Bitmaske der seit dem letzten Aufruf neu gedrückten Taster
  void update(uint32_t now, uint8_t pressed, Rng rng) {
    const uint32_t t = now - phaseStart;
    switch (phase) {
      case Phase::Idle:
        if (pressed) {
          score = 0;
          round = 0;
          newRecord = won = false;
          enter(Phase::Ready, now);
        }
        break;
      case Phase::Ready:
        if (t >= cfg::kReadyMs) nextRound(now, rng);
        break;
      case Phase::Round:
        if (ringLit(now) == 0) {
          finish(now, EndReason::Timeout);
        } else if (pressed) {
          // Werden mehrere Taster zugleich gedrückt, zählt das als falsch.
          if (pressed == 1 << correctButton()) hit(now); else {
            wrongColor = 255;
            for (uint8_t i = 0; i < 4; ++i) if (pressed == 1 << i) wrongColor = buttons[i];
            finish(now, EndReason::Wrong);
          }
        }
        break;
      case Phase::Hit:
        if (t >= cfg::kHitMs) nextRound(now, rng);
        break;
      case Phase::Over:
        if (t >= cfg::kOverMs) {
          if (newRecord) askInitials(now); else enter(Phase::Idle, now);
        }
        break;
      case Phase::Initials:
        if (pressed == 1 << cfg::kNextLetterButton) {
          entry[slot] = entry[slot] == 'Z' ? 'A' : entry[slot] + 1;
          phaseStart = now;
        } else if (pressed == 1 << cfg::kConfirmButton) {
          phaseStart = now;
          if (slot == 0) {
            slot = 1;
          } else {
            initials[0] = entry[0];
            initials[1] = entry[1];
            enter(Phase::Idle, now);
          }
        } else if (t >= cfg::kInitialsTimeoutMs) {
          enter(Phase::Idle, now);
        }
        break;
    }
  }

  void askInitials(uint32_t now) {
    entry[0] = entry[1] = 'A';
    slot = 0;
    enter(Phase::Initials, now);
  }

  uint8_t correctButton() const {
    for (uint8_t i = 0; i < 4; ++i)
      if (buttons[i] == target) return i;
    return 0;
  }

 private:
  void enter(Phase p, uint32_t now) { phase = p; phaseStart = now; }

  void nextRound(uint32_t now, Rng rng) {
    ++round;
    for (uint8_t i = 3; i > 0; --i) {  // Fisher-Yates: jede Farbe bleibt genau einmal vorhanden
      const uint8_t j = rng(i + 1), c = buttons[i];
      buttons[i] = buttons[j];
      buttons[j] = c;
    }
    target = rng(4);  // Wiederholungen erlaubt
    enter(Phase::Round, now);
  }

  void hit(uint32_t now) {
    lastReaction = now - phaseStart;
    ++score;
    if (score > sessionHigh) sessionHigh = score;
    if (score >= cfg::kMaxScore) { won = true; finish(now, EndReason::Won); } else enter(Phase::Hit, now);
  }

  void finish(uint32_t now, EndReason reason) {
    endReason = reason;
    if (score > allTimeHigh) {
      allTimeHigh = score;
      newRecord = true;
      initials[0] = initials[1] = 0;
    }
    enter(Phase::Over, now);
  }
};
