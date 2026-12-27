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
3. Taster 1 grün = fertig, Taster 2 blau = WLAN-Update, Taster 4 rot = ewigen Highscore löschen.

**WLAN-Update:** mit dem WLAN `LED-Spiel-Setup` verbinden (Kennwort in `include/secrets.h`), `http://192.168.4.1/update`
öffnen und `.pio/build/d1_mini/firmware.bin` als Firmware hochladen. Nach 10 Minuten startet das Gerät neu ins Spiel.
Ohne `include/secrets.h` (Vorlage: `secrets.example.h`) wird die Update-Funktion nicht eingebaut.

## LED-Kette
| LED | Teil | Farbfolge | Verlauf |
|---|---|---|---|
| 1–16 | runde Anzeige | RGB | Start 5 LEDs nach 12 Uhr, im Uhrzeigersinn |
| 17–46 | Highscore | RGB | Start unten links, spaltenweise hoch/runter |
| 47–94 | Taster 1–4, je 12 | GRB | von rechts (Taster 1) nach links (Taster 4) |
| 95–124 | Punkte (links) | RGB | wie Highscore |

Anpassen: Belegung in `include/layout.h`, Pins, Helligkeit, Stromlimit (850 mA) und Tempo in `include/config.h`.

## Bauen, testen, aufspielen
```sh
./test/run.sh                              # Regeln und Belegung am Rechner testen
uvx --python 3.12 platformio run -t upload # bauen und per USB aufspielen
```

## Zurück zu WLED
Das vollständige WLED-Abbild liegt nur lokal (enthält das WLAN-Kennwort, daher nicht in Git):
```sh
uvx esptool --port /dev/cu.usbserial-XXXX write-flash 0 docs/wled-backup/wled-flash-1MB.bin
```
