// Verlauf der LED-Kette (Indizes ab 0). Ohne Arduino-Abhängigkeit, damit am Rechner testbar.
#pragma once
#include <stdint.h>

namespace layout {
constexpr uint8_t kRingStart = 0, kRingLeds = 16;       // LED   1-16   RGB
constexpr uint8_t kHighStart = 16, kMatrixLeds = 30;    // LED  17-46   RGB
constexpr uint8_t kButtonStart = 46, kButtonLeds = 12;  // LED  47-94   GRB, 4 x 12
constexpr uint8_t kScoreStart = 94;                     // LED  95-124  RGB
constexpr uint8_t kTotal = 124;
constexpr uint8_t kCols = 6, kRows = 5;

// Die Kette beginnt 5 LEDs im Uhrzeigersinn nach 12 Uhr und läuft im Uhrzeigersinn
// (am Gerät beobachtet: mit umgekehrter Richtung lag "12 Uhr" auf der 11. LED).
constexpr uint8_t kRingFirstPos = 5;

constexpr bool isGrb(uint8_t i) { return i >= kButtonStart && i < kScoreStart; }

// pos: 0 = 12 Uhr, dann im Uhrzeigersinn bis 15
constexpr uint8_t ring(uint8_t pos) {
  return kRingStart + (pos % kRingLeds + kRingLeds - kRingFirstPos) % kRingLeds;
}

// Start unten links, dann spaltenweise hoch, runter, hoch ... (row 0 = oben)
constexpr uint8_t matrix(uint8_t start, uint8_t col, uint8_t row) {
  return start + col * kRows + (col % 2 == 0 ? kRows - 1 - row : row);
}

constexpr uint8_t button(uint8_t b, uint8_t led) { return kButtonStart + b * kButtonLeds + led; }

// 3x5-Ziffern, je Zeile 3 Bit, links = höchstes Bit
constexpr uint8_t kDigits[10][kRows] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}};

constexpr uint8_t kLetters[26][kRows] = {
    {2, 5, 7, 5, 5}, {6, 5, 6, 5, 6}, {3, 4, 4, 4, 3}, {6, 5, 5, 5, 6}, {7, 4, 6, 4, 7},  // A-E
    {7, 4, 6, 4, 4}, {3, 4, 5, 5, 3}, {5, 5, 7, 5, 5}, {7, 2, 2, 2, 7}, {1, 1, 1, 5, 2},  // F-J
    {5, 5, 6, 5, 5}, {4, 4, 4, 4, 7}, {5, 7, 7, 5, 5}, {6, 5, 5, 5, 5}, {2, 5, 5, 5, 2},  // K-O
    {6, 5, 6, 4, 4}, {2, 5, 5, 7, 3}, {6, 5, 6, 5, 5}, {3, 4, 2, 1, 6}, {7, 2, 2, 2, 2},  // P-T
    {5, 5, 5, 5, 7}, {5, 5, 5, 5, 2}, {5, 5, 7, 7, 5}, {5, 5, 2, 5, 5}, {5, 5, 2, 2, 2},  // U-Y
    {7, 1, 2, 4, 7}};                                                                     // Z

// Leuchtet dieser Punkt beim Zeichen c (A-Z, 0 = Strich, sonst leer)? col 0..2
inline bool letterPixel(char c, uint8_t col, uint8_t row) {
  if (c == 0) return row == 2;
  if (c < 'A' || c > 'Z') return false;
  return kLetters[c - 'A'][row] >> (2 - col) & 1;
}

// Leuchtet dieser Punkt bei der Zahl value (0..99)? Einstellige Zahlen ohne führende Null.
inline bool numberPixel(uint8_t value, uint8_t col, uint8_t row) {
  if (value > 99) value = 99;
  if (col < 3 && value < 10) return false;
  const uint8_t digit = col < 3 ? value / 10 : value % 10;
  return kDigits[digit][row] >> (2 - col % 3) & 1;
}
}  // namespace layout
