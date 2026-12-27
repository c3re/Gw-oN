// Spielstatistik. Ohne Arduino-Abhängigkeit, damit am Rechner testbar.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "game.h"

struct GameRecord {
  uint32_t endedAt;       // Unixzeit, 0 = Uhrzeit war unbekannt
  uint16_t avgReaction;   // ms, 0 = kein gewerteter Treffer
  uint8_t score;
  uint8_t reason;         // EndReason
};

struct Stats {
  static constexpr uint32_t kMagic = 0x53544131;
  static constexpr uint8_t kRecent = 20;
  // Runde 1-4 haben kein Zeitlimit. Längere Pausen würden den Schnitt verfälschen und zählen nicht mit.
  static constexpr uint32_t kMaxReaction = 10000;

  struct Sum {
    uint32_t count, ms;
    uint32_t avg() const { return count ? (ms + count / 2) / count : 0; }
    void add(uint32_t v) { ++count; ms += v; }
  };

  uint32_t magic;
  uint32_t games, points, playSeconds;
  uint32_t reasons[3];    // nach EndReason
  Sum byColor[4];         // nach Color
  Sum byButton[4];        // nach Leuchtring
  GameRecord recent[kRecent];
  uint32_t recentCount;   // gespeicherte Spiele insgesamt, Position = recentCount % kRecent
  uint32_t check;

  void reset() { *this = Stats{}; magic = kMagic; }

  void hit(uint8_t color, uint8_t button, uint32_t ms) {
    if (ms > kMaxReaction) return;
    byColor[color].add(ms);
    byButton[button].add(ms);
    current.add(ms);
  }

  const GameRecord& end(uint8_t score, EndReason reason, uint32_t seconds, uint32_t now) {
    ++games;
    points += score;
    playSeconds += seconds;
    ++reasons[uint8_t(reason)];
    GameRecord& r = recent[recentCount++ % kRecent];
    r = {now, uint16_t(current.avg()), score, uint8_t(reason)};
    current = {};
    return r;
  }

  // i = 0: neuestes Spiel
  uint8_t recentSize() const { return recentCount < kRecent ? recentCount : kRecent; }
  const GameRecord& recentAt(uint8_t i) const { return recent[(recentCount - 1 - i) % kRecent]; }

  Sum total() const {
    Sum s{};
    for (const Sum& c : byColor) { s.count += c.count; s.ms += c.ms; }
    return s;
  }

  uint32_t checksum() const {  // FNV-1a über alle gespeicherten Felder vor check
    const uint8_t* p = reinterpret_cast<const uint8_t*>(this);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < offsetof(Stats, check); ++i) h = (h ^ p[i]) * 16777619u;
    return h;
  }
  bool valid() const { return magic == kMagic && check == checksum(); }
  static constexpr size_t storedSize() { return offsetof(Stats, check) + sizeof(uint32_t); }

  Sum current;            // laufendes Spiel, wird nicht gespeichert
};
