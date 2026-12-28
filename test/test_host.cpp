// Läuft am Rechner: ./test/run.sh
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include "../include/game.h"
#include "../include/stats.h"
#include "../include/trial.h"
#define CHECK(c) do { if (!(c)) { printf("FEHLER %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static uint32_t rnd(uint32_t n) { return rand() % n; }

static void toRound(Game& g, uint32_t& now) {
  while (g.phase != Phase::Round) g.update(now += 10, g.phase == Phase::Idle ? 1 : 0, rnd);
}
static void play(Game& g, uint32_t& now, int hits) {
  for (int i = 0; i < hits; ++i) { toRound(g, now); g.update(now += 1, 1 << g.correctButton(), rnd); }
}

static void testLayout() {
  std::set<int> all;
  for (int p = 0; p < 16; ++p) all.insert(layout::ring(p));
  for (int s : {layout::kHighStart, layout::kScoreStart})
    for (int c = 0; c < 6; ++c) for (int r = 0; r < 5; ++r) all.insert(layout::matrix(s, c, r));
  for (int b = 0; b < 4; ++b) for (int l = 0; l < 12; ++l) all.insert(layout::button(b, l));
  CHECK(all.size() == 124 && *all.begin() == 0 && *all.rbegin() == 123);
  CHECK(layout::ring(5) == 0);    // Kettenanfang: 5 LEDs nach 12 Uhr
  CHECK(layout::ring(6) == 1);    // dann im Uhrzeigersinn
  CHECK(layout::ring(0) == 11);   // 12 Uhr: hier erlischt die erste LED
  CHECK(layout::ring(4) == 15);
  const int want[5][6] = {{4,5,14,15,24,25},{3,6,13,16,23,26},{2,7,12,17,22,27},{1,8,11,18,21,28},{0,9,10,19,20,29}};
  for (int r = 0; r < 5; ++r) for (int c = 0; c < 6; ++c) {
    CHECK(layout::matrix(16, c, r) == 16 + want[r][c]);
    CHECK(layout::matrix(94, c, r) == 94 + want[r][c]);
  }
  CHECK(!layout::isGrb(45) && layout::isGrb(46) && layout::isGrb(93) && !layout::isGrb(94));
}

static void testRounds() {
  std::set<int> targets; int repeats = 0, last = -1;
  Game g; uint32_t now = 0;
  for (int i = 0; i < 90; ++i) {
    toRound(g, now);
    std::set<int> c(g.buttons, g.buttons + 4);
    CHECK(c.size() == 4 && *c.begin() == 0 && *c.rbegin() == 3);
    CHECK(g.buttons[g.correctButton()] == g.target);
    repeats += g.target == last; last = g.target; targets.insert(last);
    g.update(++now, 1 << g.correctButton(), rnd);
    CHECK(g.score == i + 1);
  }
  CHECK(targets.size() == 4 && repeats > 0);
}

static void testTiming() {
  for (int r = 1; r <= 4; ++r) CHECK(Game::roundMs(r) == 0);
  CHECK(Game::roundMs(5) == 4000);
  for (int r = 6; r < 99; ++r) {
    CHECK(Game::roundMs(r) <= Game::roundMs(r - 1));
    CHECK(Game::roundMs(r) < Game::roundMs(r - 1) || Game::roundMs(r) == cfg::kMinRoundMs);
  }
  Game g; uint32_t now = 0;
  play(g, now, 3); toRound(g, now);
  CHECK(g.round == 4);
  g.update(now += 3600000, 0, rnd);                       // Runde 4: eine Stunde warten ist erlaubt
  CHECK(g.phase == Phase::Round && g.ringLit(now) == 16);
  play(g, now, 1); toRound(g, now);
  CHECK(g.round == 5);
  const uint32_t s = g.phaseStart;
  CHECK(g.ringLit(s) == 16 && g.ringLit(s + 250) == 15 && g.ringLit(s + 3999) == 1 && g.ringLit(s + 4000) == 0);
  g.update(s + 3999, 0, rnd); CHECK(g.phase == Phase::Round);
  g.update(s + 4000, 1 << g.correctButton(), rnd); CHECK(g.phase == Phase::Over && g.score == 4);
}

static void testEndings() {
  Game g; uint32_t now = 0; g.allTimeHigh = 5;
  play(g, now, 3); toRound(g, now);
  g.update(++now, 1 << ((g.correctButton() + 1) % 4), rnd);  // falsche Taste
  CHECK(g.phase == Phase::Over && g.score == 3 && g.sessionHigh == 3 && g.allTimeHigh == 5 && !g.newRecord);
  g.update(++now, 1, rnd); CHECK(g.phase == Phase::Over);     // Eingaben am Spielende werden ignoriert
  g.update(now += 2500, 0, rnd); CHECK(g.phase == Phase::Idle);
  play(g, now, 6); toRound(g, now);
  CHECK(g.sessionHigh == 6 && g.allTimeHigh == 5);
  g.update(++now, 15, rnd);                                   // alle Tasten zugleich = falsch
  CHECK(g.phase == Phase::Over && g.allTimeHigh == 6 && g.newRecord);
  Game w; play(w, now, 99);
  CHECK(w.phase == Phase::Over && w.won && w.score == 99 && w.allTimeHigh == 99);
}

static void testInitials() {
  std::set<std::string> glyphs;
  for (char c = 'A'; c <= 'Z'; ++c) {
    std::string s;
    for (int r = 0; r < 5; ++r) for (int k = 0; k < 3; ++k) s += layout::letterPixel(c, k, r) ? '#' : '.';
    glyphs.insert(s);
  }
  CHECK(glyphs.size() == 26);  // alle Buchstaben unterscheidbar

  const int next = 1 << cfg::kNextLetterButton, ok = 1 << cfg::kConfirmButton;
  Game g; uint32_t now = 0;
  auto lose = [&] { toRound(g, now); g.update(++now, 1 << ((g.correctButton() + 1) % 4), rnd); g.update(now += 2500, 0, rnd); };
  play(g, now, 3); lose();
  CHECK(g.phase == Phase::Initials && g.entry[0] == 'A' && g.slot == 0);
  CHECK(next == 8 && ok == 4);  // ganz links und rechts daneben
  g.update(++now, 1, rnd); g.update(++now, 2, rnd); g.update(++now, next | ok, rnd);  // andere Taster zählen nicht
  CHECK(g.entry[0] == 'A' && g.slot == 0);
  for (int i = 0; i < 10; ++i) g.update(++now, next, rnd);
  CHECK(g.entry[0] == 'K');
  g.update(++now, ok, rnd); CHECK(g.slot == 1 && g.entry[1] == 'A' && g.phase == Phase::Initials);
  for (int i = 0; i < 25; ++i) g.update(++now, next, rnd);
  CHECK(g.entry[1] == 'Z');
  g.update(++now, next, rnd); CHECK(g.entry[1] == 'A');      // nach Z wieder A
  g.update(++now, next, rnd);
  CHECK(g.initials[0] == 0);
  g.update(++now, ok, rnd);
  CHECK(g.phase == Phase::Idle && g.initials[0] == 'K' && g.initials[1] == 'B');
  play(g, now, 3); lose();                                    // eingestellt, aber nicht überboten
  CHECK(g.phase == Phase::Idle && g.initials[0] == 'K' && g.allTimeHigh == 3);
  play(g, now, 4); lose();                                    // neuer Rekord: alte Initialen weg
  CHECK(g.phase == Phase::Initials && g.initials[0] == 0 && g.entry[0] == 'A');
  g.update(now += 59999, 0, rnd); CHECK(g.phase == Phase::Initials);
  g.update(++now, 0, rnd); CHECK(g.phase == Phase::Idle && g.initials[0] == 0 && g.allTimeHigh == 4);
}

static void testStats() {
  Game g; uint32_t now = 0; toRound(g, now);
  g.update(g.phaseStart + 420, 1 << g.correctButton(), rnd); CHECK(g.lastReaction == 420);
  now = g.phaseStart; toRound(g, now);
  g.update(++now, 15, rnd); CHECK(g.endReason == EndReason::Wrong);
  Game t; now = 0; play(t, now, 4); toRound(t, now);
  t.update(now += 4000, 0, rnd); CHECK(t.endReason == EndReason::Timeout);
  Game w; now = 0; play(w, now, 99); CHECK(w.endReason == EndReason::Won);

  Stats s; s.reset();
  CHECK(s.recentSize() == 0 && s.total().avg() == 0);
  s.hit(kRed, 0, 400); s.hit(kBlue, 3, 600); s.hit(kBlue, 3, 60000);  // Pause zählt nicht als Reaktion
  const GameRecord r = s.end(3, EndReason::Timeout, 30, 1000);
  CHECK(r.avgReaction == 500 && r.score == 3 && r.endedAt == 1000);
  CHECK(s.byColor[kBlue].avg() == 600 && s.byButton[0].avg() == 400 && s.total().count == 2);
  CHECK(s.end(0, EndReason::Wrong, 5, 0).avgReaction == 0);           // neues Spiel beginnt bei null
  CHECK(s.games == 2 && s.points == 3 && s.playSeconds == 35 && s.reasons[1] == 1 && s.reasons[0] == 1);
  for (int i = 0; i < 25; ++i) s.end(i, EndReason::Wrong, 1, i);
  CHECK(s.recentSize() == 20 && s.recentAt(0).score == 24 && s.recentAt(19).score == 5);
  s.check = s.checksum(); CHECK(s.valid());
  ++s.points; CHECK(!s.valid());
}

static void testTrial() {
  Game g; uint32_t now = 0; toRound(g, now);
  const int other = (g.correctButton() + 1) % 4;
  g.update(++now, 1 << other, rnd); CHECK(g.wrongColor == g.buttons[other] && g.wrongColor != g.target);
  Game m; now = 0; toRound(m, now); m.update(++now, 15, rnd); CHECK(m.wrongColor == 255);

  Stats s; s.reset(); s.hit(kGreen, 0, 700); s.hit(kGreen, 0, 800); s.games = 30;
  Trial t{}; CHECK(!t.valid());
  t.start(2, s);
  CHECK(t.gamesBefore == 30 && t.before[kGreen].avg() == 750 && t.games == 0 && t.palette == 2);
  t.hit(kGreen, 600); t.hit(kGreen, 60000);
  t.end(kGreen, EndReason::Wrong, kYellow); t.end(kGreen, EndReason::Wrong, 255); t.end(kRed, EndReason::Timeout, kBlue);
  CHECK(t.games == 3 && t.color[kGreen].hits.count == 1 && t.color[kGreen].pressed[kYellow] == 1);
  CHECK(t.color[kGreen].wrong() == 1 && t.color[kRed].timeouts == 1 && t.color[kRed].wrong() == 0);
  t.check = t.checksum(); CHECK(t.valid());
  t.start(3, s);  // nächste Palette vergleicht mit dem letzten Test, nicht mit der Gesamtstatistik
  CHECK(t.before[kGreen].avg() == 600 && t.gamesBefore == 3 && t.color[kGreen].hits.count == 0);
}

static void testClockWrap() {  // millis() läuft nach 49 Tagen über
  Game g; uint32_t now = 0; play(g, now, 4); toRound(g, now);
  g.phaseStart = 0xFFFFFF00u;
  CHECK(g.ringLit(0xFFFFFF00u + 250) == 15 && g.ringLit(3000) > 0);
}

int main() {
  srand(1);
  testLayout(); testRounds(); testTiming(); testEndings(); testInitials(); testStats(); testTrial(); testClockWrap();
  puts("Highscore 42 / Punkte 7, von vorn:");
  for (int r = 0; r < 5; ++r) {
    for (int v : {42, 7}) { for (int c = 0; c < 6; ++c) { if (c == 3) putchar(' '); putchar(layout::numberPixel(v, c, r) ? '#' : '.'); } printf("    "); }
    puts("");
  }
  for (int from = 0; from < 26; from += 13)
    for (int r = 0; r < 6; ++r) {
      for (int i = from; i < from + 13; ++i) { for (int c = 0; c < 3; ++c) putchar(r < 5 && layout::letterPixel('A' + i, c, r) ? '#' : ' '); printf("   "); }
      puts("");
    }
  puts("Alle Tests bestanden.");
}
