// Farbtest: vergleicht die aktuelle Farbpalette mit der vorherigen. Am Rechner testbar.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "stats.h"

struct Trial {
  static constexpr uint32_t kMagic = 0x54524C31;

  struct PerColor {
    uint64_t squares;      // Summe der quadrierten Reaktionszeiten, für die Streuung
    Stats::Sum hits;
    uint32_t timeouts;
    uint32_t pressed[4];   // statt dieser Farbe gedrückt
    uint32_t wrong() const { return pressed[0] + pressed[1] + pressed[2] + pressed[3]; }
  };

  PerColor color[4];       // nach gesuchter Farbe
  Stats::Sum before[4];    // Reaktionszeiten mit der vorherigen Palette
  uint32_t gamesBefore;
  uint32_t games;
  uint32_t palette;
  uint32_t magic;
  uint32_t check;

  // Neue Palette: bisherige Werte werden zum Vergleichswert.
  void start(uint32_t id, const Stats& all) {
    Trial next{};
    const bool known = valid();
    for (uint8_t i = 0; i < 4; ++i) next.before[i] = known ? color[i].hits : all.byColor[i];
    next.gamesBefore = known ? games : all.games;
    next.palette = id;
    next.magic = kMagic;
    *this = next;
  }

  void hit(uint8_t target, uint32_t ms) {
    if (ms > Stats::kMaxReaction) return;
    color[target].hits.add(ms);
    color[target].squares += uint64_t(ms) * ms;
  }

  // pressedColor: 0..3, sonst mehrere Taster zugleich (zählt bei keiner Farbe)
  void end(uint8_t target, EndReason reason, uint8_t pressedColor) {
    ++games;
    if (reason == EndReason::Timeout) ++color[target].timeouts;
    if (reason == EndReason::Wrong && pressedColor < 4) ++color[target].pressed[pressedColor];
  }

  uint32_t checksum() const {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(this);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < offsetof(Trial, check); ++i) h = (h ^ p[i]) * 16777619u;
    return h;
  }
  bool valid() const { return magic == kMagic && check == checksum(); }
};
