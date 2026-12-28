# Gw/oN – Game without Name

Reaktionsspiel mit 124 WS2812-LEDs und vier beleuchteten Tastern an einem Wemos D1 mini (ESP8266).

![Verdrahtungsplan](docs/verdrahtungsplan.png)

## Spielregeln
- Ein beliebiger Taster startet. Danach immer den Taster drücken, dessen Farbe die runde Anzeige zeigt.
- Rot, Blau, Gelb und Grün kommen pro Runde je einmal auf den Tastern vor. Die Zielfarbe darf sich wiederholen.
- Runde 1–4 ohne Zeitlimit. Ab Runde 5 erlöschen die 16 LEDs nacheinander ab 12 Uhr im Uhrzeigersinn: erst in 4 s, dann je Runde 5 % schneller, mindestens 0,8 s.
- Falscher Taster, mehrere Taster zugleich oder Zeit abgelaufen: Spielende. Bei 99 Punkten ist das Spiel gewonnen.
- Punkte: gelb. Highscore: im Spiel rot (bester Wert seit dem Einschalten), in den Pausen grün (ewiger, bleibt ohne Strom erhalten).

- Neuer ewiger Highscore: Initialen auf der linken Anzeige eingeben. Der linke Taster (gelb) schaltet A bis Z weiter, der rechts
  daneben (grün) bestätigt die Stelle. Nach 60 s ohne Eingabe bleibt der Rekord ohne Initialen, beim nächsten Einschalten wird erneut gefragt.
- In den Pausen: rechts der ewige Highscore, links dessen Initialen (grün). Nach einem Spiel steht links erst 5 s der Punktestand.

## Setup-Modus
Beim Einschalten einen Taster gedrückt halten.
1. Lauflicht durch die Kette, danach alles in Rot, Blau, Gelb, Grün. Taster loslassen.
2. Viermal den jeweils weiß leuchtenden Taster drücken (lernt die Zuordnung an).
3. Taster 1 grün = fertig, Taster 2 blau = Netzwerk einrichten, Taster 4 rot = ewigen Highscore löschen.

Taster 1 sitzt ganz rechts, Taster 4 ganz links.

## Netzwerk (optional)
Ohne eingerichtetes WLAN läuft das Spiel offline.

**Einrichten:** im Setup-Modus Blau drücken, mit dem WLAN `GwoN-Setup` verbinden (Kennwort aus `include/secrets.h`),
`http://192.168.4.1/` öffnen, WLAN und bei Bedarf den MQTT-Broker eintragen. Nach 10 Minuten startet das Gerät neu ins Spiel.

Alternativ per USB, ohne Setup-Modus (die Felder heißen wie in `/api/config`):
`echo '{"ssid":"…","wifiPass":"…"}' | uvx --with pyserial python tools/configure.py /dev/cu.usbserial-XXXX`

**Weboberfläche:** `http://gwon.local/` zeigt Spielstand, Highscore, Statistik und die letzten 20 Spiele. Lesen darf jeder im
Netz. Einstellungen, Löschen und Firmware-Update brauchen die Anmeldung `admin` mit dem Kennwort aus `include/secrets.h`.
Die Verbindung ist unverschlüsselt (HTTP, MQTT ohne TLS), also nur im eigenen Netz betreiben.

**MQTT** (Topic-Anfang einstellbar, Standard `gwon`):

| Topic | Retained | Inhalt |
|---|---|---|
| `gwon/availability` | ja | `online` / `offline` |
| `gwon/state` | ja | `phase`, `round`, `score`, `session_high`, `highscore`, `initials` |
| `gwon/game` | nein | nach jedem Spiel: `score`, `reason` (`wrong`, `timeout`, `won`), `avg_reaction_ms`, `duration_s`, `new_record`, `ended_at` |
| `gwon/stats` | ja | Gesamtstatistik, `reaction_by_button` von links nach rechts |
| `gwon/trial` | ja | Farbtest, wie `trial` in `/api/status` |

**Farbtest:** Nach einer Änderung der Farben (`kPalette` und `kPaletteId` in `include/config.h`) vergleicht die Weboberfläche
Reaktionszeiten und Fehler je Farbe mit der vorherigen Palette. `trial` in `/api/status` enthält auch, welche Farbe
stattdessen gedrückt wurde.

`GET /api/status` liefert dieselben Daten als JSON. Reaktionszeiten über 10 s zählen nicht in den Schnitt.

## Matrix-Bot
Raum `#gw-on:matrix.c3re.de` (öffentlich, unverschlüsselt, Verlauf für alle lesbar), Konto `@gw-on-bot:matrix.c3re.de`.
Befehle: `!hilfe`, `!highscore`, `!statistik`, `!heute`, `!letzte`, `!live`, `!farbtest`. Der Bot liest nur und kann am Spiel nichts ändern.

Von selbst meldet er: neuen Highscore (mit Initialen, sobald sie eingegeben sind), Tagesbestwert ab 20 Punkten, kompletten
Durchlauf mit 99 Punkten samt schnellstem Durchlauf und das Ende des Farbtests. Höchstens 12 Meldungen pro Stunde.

Weg der Daten: Spiel → MQTT `mqtt.c3re.de`, Topic `gwon/#` → Bot auf `wau04` → Matrix.
- **Bot:** `/opt/docker/gwon-bot` (Inhalt von `bot/`), Token in `.env` (nur root), Verlauf in `data/bot.json`. MQTT anonym, darf dort nur lesen.
  Neue Fassung: `gwon_bot.py` dorthin kopieren, dann `sudo docker compose up -d --build`. Meldungen: `sudo docker compose logs`.
- **Broker:** Benutzer `gwon` darf nur `gwon/#` schreiben. Kennwort nur im Gerät. Stand davor: `mosquitto_*.txt_vor-gwon-2026-12-28` in
  `/opt/docker/mosquitto/data/config`. Nach Änderungen `sudo docker kill -s HUP mosquitto-mosquitto-1`.
- **Test:** `python3 bot/test_bot.py`

## LED-Kette
| LED | Teil | Farbfolge | Verlauf |
|---|---|---|---|
| 1–16 | runde Anzeige | RGB | Start 5 LEDs nach 12 Uhr, im Uhrzeigersinn |
| 17–46 | Highscore | RGB | Start unten links, spaltenweise hoch/runter |
| 47–94 | Taster 1–4, je 12 | GRB | von rechts (Taster 1) nach links (Taster 4) |
| 95–124 | Punkte (links) | RGB | wie Highscore |

Anpassen: Belegung in `include/layout.h`, Pins, Helligkeit, Stromlimit (850 mA) und Tempo in `include/config.h`.

## Bauen, testen, aufspielen
Einmalig `include/secrets.example.h` nach `include/secrets.h` kopieren und ein eigenes Kennwort setzen.
```sh
./test/run.sh                              # Regeln und Belegung am Rechner testen
uvx --python 3.12 platformio run -t upload # bauen und per USB aufspielen
tools/flash.sh /dev/cu.usbserial-XXXX      # nur aufspielen und Startmeldung lesen
```

## Zurück zu WLED
Das vollständige WLED-Abbild liegt nur lokal (enthält das WLAN-Kennwort, daher nicht in Git):
```sh
uvx esptool --port /dev/cu.usbserial-XXXX write-flash 0 docs/wled-backup/wled-flash-1MB.bin
```
