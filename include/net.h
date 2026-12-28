// WLAN, Weboberfläche, MQTT und dauerhafte Statistik.
#pragma once
#include "game.h"
#include "stats.h"
#include "trial.h"

extern Game game;    // main.cpp
extern Stats stats;  // net.cpp
extern Trial trial;  // net.cpp

namespace net {
void begin();                       // Dateisystem, Einstellungen, Statistik
void startStation();                // WLAN, Weboberfläche und MQTT, falls eingerichtet
[[noreturn]] void runSetupAp();     // eigenes WLAN zum Einrichten, endet mit Neustart
void loop();
bool updating();                    // Firmware wird gerade hochgeladen
uint8_t updateLeds();               // Fortschritt 0..16
bool takeHighscoreReset();          // einmalig true, wenn im Browser angefordert
void publishState();
void gameEnded(uint32_t seconds);   // Statistik fortschreiben, speichern, melden
}  // namespace net
