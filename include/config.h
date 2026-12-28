// Alle Stellschrauben an einer Stelle.
#pragma once
#include <stdint.h>

namespace cfg {
// --- Pins (GPIO-Nummern) ---
constexpr uint8_t kLedPin = 2;                          // D4
constexpr uint8_t kButtonPins[4] = {14, 4, 5, 12};      // D5, D2, D1, D6 -> Taster 1..4, gegen GND

// --- Helligkeit und Strom ---
constexpr uint8_t kBrightness = 60;                     // 0..255
constexpr uint32_t kMaxMilliamps = 850;                 // Gesamtlimit, wie zuvor in WLED eingestellt
constexpr uint32_t kIdleMilliamps = 170 + 124;          // Controller + ca. 1 mA Ruhestrom je LED
constexpr uint32_t kChannelMilliamps = 20;              // je Farbkanal bei Vollaussteuerung

// --- Farben: Rot, Blau, Gelb, Grün (Reihenfolge wie enum Color) ---
// Bei jeder Änderung kPaletteId erhöhen, dann beginnt der Farbtest neu und die alten Werte dienen als Vergleich.
// 1: Grün {0, 255, 0}   2: Grün dunkler und mit Blauanteil, besser von Gelb zu unterscheiden
constexpr uint32_t kPaletteId = 2;
constexpr uint8_t kPalette[4][3] = {{255, 0, 0}, {0, 0, 255}, {255, 150, 0}, {0, 170, 60}};
constexpr uint32_t kTrialGames = 50;

// --- Spielregeln ---
constexpr uint16_t kUntimedRounds = 4;                  // Runden ohne Zeitlimit
constexpr uint32_t kFirstTimedMs = 4000;                // Dauer von Runde 5
constexpr uint32_t kSpeedPercent = 95;                  // jede Runde 5 % kürzer
constexpr uint32_t kMinRoundMs = 800;
constexpr uint8_t kMaxScore = 99;

// --- Abläufe ---
constexpr uint32_t kReadyMs = 800;                      // Pause zwischen Start und Runde 1
constexpr uint32_t kHitMs = 150;                        // kurze Dunkelphase nach einem Treffer
constexpr uint32_t kOverMs = 2500;                      // Anzeige des Spielendes
constexpr uint32_t kLastScoreMs = 5000;                 // letzter Punktestand in der Pause, danach Initialen
constexpr uint32_t kInitialsTimeoutMs = 60000;          // ohne Eingabe bleibt der Rekord vorerst ohne Initialen
constexpr uint32_t kDebounceMs = 10;

// --- Initialen-Eingabe (Leuchtring in der LED-Kette, ab 0) ---
// Am Gerät läuft die Kette von rechts nach links: 0 = ganz rechts, 3 = ganz links.
constexpr uint8_t kNextLetterButton = 3;                // ganz links: nächster Buchstabe
constexpr uint8_t kConfirmButton = 2;                   // rechts daneben: bestätigen

// --- Netzwerk ---
constexpr char kHostname[] = "gwon";                    // http://gwon.local/
constexpr char kApName[] = "GwoN-Setup";                // nur im Setup-Modus aktiv
constexpr uint32_t kApTimeoutMs = 10UL * 60 * 1000;     // danach Neustart ins Spiel
// Das Kennwort steht in include/secrets.h (nicht in Git, Vorlage: secrets.example.h).
}  // namespace cfg
