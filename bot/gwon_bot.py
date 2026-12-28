"""Matrix-Bot für Gw/oN: beantwortet Befehle und meldet besondere Spiele.

Liest nur mit: MQTT anonym (Topics gwon/#), Matrix nur im eingestellten Raum. Der Bot kann am Spiel nichts ändern.
Auf dem Broker dürfen mehrere Konten in alle Topics schreiben, deshalb wird jede Nachricht geprüft.
"""
import collections
import json
import os
import queue
import re
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

MAX_SCORE = 99
DAY_BEST_FROM = 20          # darunter wird ein Tagesbestwert nicht gemeldet
ANNOUNCE_PER_HOUR = 12
MAX_COMMAND_AGE_S = 300     # nach einem Ausfall keine alten Befehle beantworten
RECORD_WAIT_S = 120         # so lange auf die Initialen warten
COLORS = {"red": "Rot", "blue": "Blau", "yellow": "Gelb", "green": "Grün"}
PHASES = ("idle", "ready", "playing", "over", "initials")   # kPhases in src/net.cpp
REASONS = {"wrong": "falscher Taster", "timeout": "Zeit abgelaufen", "won": "durchgespielt"}

HELP = """Befehle:
!highscore – Bestwerte
!statistik – alle Spiele zusammen
!heute – Spiele von heute
!letzte – die letzten 5 Spiele
!live – was gerade läuft
!farbtest – Vergleich der Farben"""


def number(d, key, low, high):
    v = d.get(key)
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not low <= v <= high:
        raise ValueError(key)
    return v


def day(ts):
    return time.strftime("%Y-%m-%d", time.localtime(ts))


def duration(seconds):
    h, m = divmod(int(seconds) // 60, 60)
    return f"{h} h {m} min" if h else f"{m} min"


def points(n):
    return "1 Punkt" if n == 1 else f"{n} Punkte"


def check_state(d):
    initials = d.get("initials", "")
    if not isinstance(initials, str) or not re.fullmatch(r"([A-Z]{2})?", initials):
        raise ValueError("initials")
    if d.get("phase") not in PHASES:
        raise ValueError("phase")
    out = {k: int(number(d, k, 0, MAX_SCORE)) for k in ("score", "session_high", "highscore")}
    return {**out, "round": int(number(d, "round", 0, MAX_SCORE + 1)), "phase": d["phase"], "initials": initials}


def check_game(d):
    if d.get("reason") not in REASONS:
        raise ValueError("reason")
    return {"score": int(number(d, "score", 0, MAX_SCORE)), "reason": d["reason"],
            "avg": int(number(d, "avg_reaction_ms", 0, 10000)), "ended_at": int(number(d, "ended_at", 0, 2 ** 32)),
            "record": d.get("new_record") is True}


def check_stats(d):
    big = 10 ** 9
    return {"games": int(number(d, "games", 0, big)), "avg_score": number(d, "avg_score", 0, MAX_SCORE),
            "play_seconds": int(number(d, "play_seconds", 0, big)),
            "avg": int(number(d, "avg_reaction_ms", 0, 10000)),
            "ended": {k: int(number(d["ended"], k, 0, big)) for k in REASONS},
            "colors": {k: int(number(d["reaction_by_color"], k, 0, 10000)) for k in COLORS}}


def check_trial(d):
    big = 10 ** 9
    colors = {}
    for k in COLORS:
        c = d["colors"][k]
        colors[k] = {n: int(number(c, n, 0, big)) for n in ("hits", "avg_ms", "avg_ms_before", "timeouts", "wrong")}
    return {"palette": int(number(d, "palette", 0, big)), "games": int(number(d, "games", 0, big)),
            "goal": int(number(d, "goal", 1, big)), "colors": colors}


class Bot:
    """Spielwissen und Texte, ohne Netzwerk. announce(text) verschickt eine Meldung."""

    def __init__(self, announce, data=None, clock=time.time):
        self.announce_raw, self.clock = announce, clock
        self.lock = threading.RLock()
        self.data = {"history": [], "best_win": None, "trial_done": None, "since": None,
                     "state": None, "stats": None, "trial": None, "online": None, **(data or {})}
        self.pending = None                       # Rekord, der noch auf die Initialen wartet
        self.sent = collections.deque()
        self.asked = collections.defaultdict(collections.deque)
        self.changed = False

    # --------------------------------------------------------- Daten vom Spiel
    def on_mqtt(self, sub, payload, retained):
        """sub: Topic ohne Anfang. Ungültiges wird verworfen."""
        with self.lock:
            try:
                if sub == "availability":
                    if payload in (b"online", b"offline"):
                        self.data["online"] = payload == b"online"
                        self.changed = True
                    return
                check = {"state": check_state, "stats": check_stats, "trial": check_trial, "game": check_game}.get(sub)
                if not check or len(payload) > 4096:
                    return
                d = check(json.loads(payload))
            except (ValueError, KeyError, TypeError, AttributeError, RecursionError):
                print(f"Ungültige Nachricht verworfen: {sub}", flush=True)
                return
            self.changed = True
            if sub == "game":
                if not retained:
                    self.on_game(d)
                return
            self.data[sub] = d
            if sub == "state":
                self.flush_record()
            elif sub == "trial" and not retained:
                self.on_trial(d)

    def on_game(self, g):
        history = self.data["history"]
        now = self.clock()
        if g["ended_at"] and any(h["ended_at"] == g["ended_at"] for h in history):
            return
        # Ohne gültige Uhrzeit vom Spiel gilt die Empfangszeit.
        at = g["ended_at"] if abs(g["ended_at"] - now) < 3600 else int(now)
        best_before = max((h["score"] for h in history if day(h["at"]) == day(now)), default=0)
        history.append({"at": at, "ended_at": g["ended_at"], "score": g["score"], "reason": g["reason"], "avg": g["avg"]})
        del history[:-1000]
        win = g["score"] == MAX_SCORE and g["reason"] == "won" and g["avg"] > 0
        fastest = win and (not self.data["best_win"] or g["avg"] < self.data["best_win"]["avg"])
        if fastest:
            self.data["best_win"] = {"avg": g["avg"], "at": at}
        if g["record"]:
            self.pending = (now, g)
        elif win:
            extra = "\nDas ist der schnellste komplette Durchlauf bisher!" if fastest else ""
            self.announce(f"🏆 Durchgespielt: {points(g['score'])}, im Schnitt {g['avg']} ms Reaktionszeit.{extra}")
        elif g["score"] >= DAY_BEST_FROM and g["score"] > best_before:
            self.announce(f"⭐ Neuer Tagesbestwert: {points(g['score'])}, im Schnitt {g['avg']} ms Reaktionszeit.")

    def flush_record(self):
        """Die Initialen werden erst nach dem Spiel eingegeben, danach meldet das Spiel wieder idle."""
        if not self.pending:
            return
        since, g = self.pending
        s = self.data["state"]
        done = bool(s) and s["phase"] == "idle" and s["highscore"] == g["score"]
        if not done and self.clock() - since < RECORD_WAIT_S:
            return
        self.pending = None
        who = f" von {s['initials']}" if done and s["initials"] else ""
        self.announce(f"🏆 Neuer Highscore{who}: {points(g['score'])}, im Schnitt {g['avg']} ms Reaktionszeit!")

    def on_trial(self, t):
        if t["games"] >= t["goal"] and self.data["trial_done"] != t["palette"]:
            self.data["trial_done"] = t["palette"]
            self.announce("🎨 " + self.trial_text())

    def announce(self, text):
        now = self.clock()
        while self.sent and now - self.sent[0] > 3600:
            self.sent.popleft()
        if len(self.sent) >= ANNOUNCE_PER_HOUR:
            print("Meldung unterdrückt, zu viele in einer Stunde", flush=True)
            return
        self.sent.append(now)
        self.announce_raw(text)

    # --------------------------------------------------------- Befehle
    def on_command(self, sender, text):
        """Antwort oder None. Unbekanntes bleibt unbeantwortet, es könnte anderen Bots gelten."""
        words = text.strip().lower().split()
        if not words or not words[0].startswith("!"):
            return None
        handler = {"!hilfe": lambda: HELP, "!help": lambda: HELP, "!highscore": self.high_text,
                   "!highscores": self.high_text, "!statistik": self.stats_text, "!stats": self.stats_text,
                   "!heute": self.today_text, "!letzte": self.recent_text, "!live": self.live_text,
                   "!status": self.live_text, "!farbtest": self.trial_text}.get(words[0])
        if not handler:
            return None
        with self.lock:
            now = self.clock()
            for key, limit in ((sender, 6), ("", 20)):   # je Person und insgesamt pro Minute
                q = self.asked[key]
                while q and now - q[0] > 60:
                    q.popleft()
                if len(q) >= limit:
                    return None
            self.asked[sender].append(now)
            self.asked[""].append(now)
            if len(self.asked) > 500:
                self.asked = collections.defaultdict(collections.deque, {"": self.asked[""]})
            return handler()

    def today(self):
        now = day(self.clock())
        return [h for h in self.data["history"] if day(h["at"]) == now]

    def high_text(self):
        s = self.data["state"]
        if not s:
            return "Das Spiel hat noch keine Daten geschickt."
        out = [f"Highscore: {points(s['highscore'])}" + (f" ({s['initials']})" if s["initials"] else ""),
               f"Seit dem Einschalten: {points(s['session_high'])}"]
        if self.today():
            out.append(f"Heute: {points(max(h['score'] for h in self.today()))}")
        w = self.data["best_win"]
        if w:
            out.append(f"Schnellster kompletter Durchlauf: {w['avg']} ms im Schnitt ({time.strftime('%d.%m.%Y', time.localtime(w['at']))})")
        return "\n".join(out)

    def stats_text(self):
        s = self.data["stats"]
        if not s:
            return "Das Spiel hat noch keine Daten geschickt."
        e = s["ended"]
        return "\n".join([
            f"Spiele: {s['games']}, Spielzeit {duration(s['play_seconds'])}",
            f"Im Schnitt: {str(s['avg_score']).replace('.', ',')} Punkte, {s['avg']} ms Reaktionszeit",
            f"Beendet durch: falscher Taster {e['wrong']}, Zeit abgelaufen {e['timeout']}, durchgespielt {e['won']}",
            "Reaktionszeit je Farbe: " + ", ".join(f"{COLORS[k]} {v} ms" for k, v in s["colors"].items())])

    def today_text(self):
        t = self.today()
        if not t:
            return "Heute wurde noch nicht gespielt."
        avg = sum(h["score"] for h in t) / len(t)
        return (f"Heute: {len(t)} {'Spiel' if len(t) == 1 else 'Spiele'}, Bestwert {points(max(h['score'] for h in t))}, "
                f"im Schnitt {avg:.1f}".replace(".", ",") + " Punkte")

    def recent_text(self):
        last = self.data["history"][-5:][::-1]
        if not last:
            return "Noch keine Spiele aufgezeichnet."
        return "\n".join(f"{time.strftime('%d.%m. %H:%M', time.localtime(h['at']))}: {points(h['score'])}, "
                         f"{REASONS[h['reason']]}, {h['avg']} ms" for h in last)

    def live_text(self):
        s = self.data["state"]
        if not s:
            return "Das Spiel hat noch keine Daten geschickt."
        if not self.data["online"]:
            return "Das Spiel ist gerade nicht verbunden."
        if s["phase"] == "playing":
            return f"Es wird gespielt: Runde {s['round']}, {points(s['score'])}."
        if s["phase"] == "idle":
            return f"Das Spiel ist frei. Letztes Ergebnis: {points(s['score'])}."
        return "Gerade beginnt oder endet ein Spiel."

    def trial_text(self):
        t = self.data["trial"]
        if not t:
            return "Zum Farbtest liegen noch keine Daten vor."
        head = "Farbtest abgeschlossen" if t["games"] >= t["goal"] else "Farbtest läuft"
        out = [f"{head}: {t['games']} von {t['goal']} Spielen. Reaktionszeit neu (vorher), Fehler:"]
        for k, c in t["colors"].items():
            now = f"{c['avg_ms']} ms" if c["hits"] else "–"
            out.append(f"{COLORS[k]}: {now} ({c['avg_ms_before']} ms), {c['wrong']}× falsch, {c['timeouts']}× zu spät")
        return "\n".join(out)


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):  # das Token darf nie zu einem anderen Server gehen
        return None


class Matrix:
    def __init__(self, server, room, token):
        if not server.startswith("https://"):
            raise SystemExit("MATRIX_SERVER muss mit https:// beginnen")
        self.base, self.room, self.token = server.rstrip("/") + "/_matrix/client/v3", room, token
        self.opener = urllib.request.build_opener(NoRedirect)
        self.outbox = queue.Queue(50)
        self.count = 0
        self.user = self.call("GET", "/account/whoami")["user_id"]

    def call(self, method, path, body=None, timeout=20):
        req = urllib.request.Request(self.base + path, method=method,
                                     data=None if body is None else json.dumps(body).encode(),
                                     headers={"Authorization": "Bearer " + self.token,
                                              "Content-Type": "application/json", "User-Agent": "gwon-bot"})
        with self.opener.open(req, timeout=timeout) as r:
            return json.load(r)

    def join(self):
        self.call("POST", "/join/" + urllib.parse.quote(self.room, safe=""), {})

    def say(self, text, kind="m.notice"):
        try:
            self.outbox.put_nowait((text, kind))
        except queue.Full:
            print("Nachricht verworfen, zu viele warten", flush=True)

    def send_loop(self):
        while True:
            text, kind = self.outbox.get()
            self.count += 1
            path = (f"/rooms/{urllib.parse.quote(self.room, safe='')}/send/m.room.message/"
                    f"gwon-{int(time.time() * 1000)}-{self.count}")
            for attempt in range(8):  # gleiche Kennung, also auch bei Wiederholung nur eine Nachricht
                try:
                    self.call("PUT", path, {"msgtype": kind, "body": text})
                    break
                except urllib.error.HTTPError as e:
                    if e.code != 429 and e.code < 500:
                        print(f"Matrix lehnt Nachricht ab: HTTP {e.code}", flush=True)
                        break
                except (OSError, ValueError):
                    pass
                time.sleep(min(300, 5 * 2 ** attempt))
            else:
                print("Nachricht nicht zustellbar", flush=True)

    def sync(self, since):
        query = {"timeout": 30000 if since else 0, "filter": json.dumps({
            "room": {"rooms": [self.room], "timeline": {"types": ["m.room.message"], "limit": 20},
                     "state": {"types": []}, "ephemeral": {"types": []}, "account_data": {"types": []}},
            "presence": {"types": []}, "account_data": {"types": []}})}
        if since:
            query["since"] = since
        return self.call("GET", "/sync?" + urllib.parse.urlencode(query), timeout=60)


def commands(sync, room, own_user, now):
    """(Absender, Text) der neuen Textnachrichten im eigenen Raum."""
    events = sync.get("rooms", {}).get("join", {}).get(room, {}).get("timeline", {}).get("events", [])
    for e in events:
        c = e.get("content", {})
        if (e.get("type") == "m.room.message" and e.get("sender") != own_user and c.get("msgtype") == "m.text"
                and isinstance(c.get("body"), str) and "m.new_content" not in c
                and now - e.get("origin_server_ts", 0) / 1000 < MAX_COMMAND_AGE_S):
            yield e["sender"], c["body"][:200]


def main():
    import paho.mqtt.client as mqtt
    env = os.environ
    path = env.get("DATA_FILE", "/data/bot.json")
    data = None
    if os.path.exists(path):
        with open(path) as f:
            data = json.load(f)
    matrix = Matrix(env["MATRIX_SERVER"], env["MATRIX_ROOM"], env["MATRIX_TOKEN"])
    matrix.join()
    bot = Bot(lambda text: matrix.say(text, "m.text"), data)
    topic = env.get("MQTT_TOPIC", "gwon") + "/"

    def save():
        with bot.lock:
            if not bot.changed:
                return
            with open(path + ".neu", "w") as f:
                json.dump(bot.data, f, ensure_ascii=False)
            os.replace(path + ".neu", path)
            bot.changed = False

    def on_message(_c, _u, m):
        sub = m.topic[len(topic):]
        bot.on_mqtt(sub, m.payload, m.retain)
        if sub == "game":  # sofort sichern, alles andere nach dem nächsten Matrix-Abruf
            try:
                save()
            except OSError as e:
                print(f"Speichern fehlgeschlagen: {e}", flush=True)

    def on_connect(client, _u, _f, code, _p):
        print(f"MQTT: {code}", flush=True)
        client.subscribe(topic + "#")

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)  # anonym: darf auf dem Broker nur lesen
    client.on_connect = on_connect
    client.on_message = on_message
    client.reconnect_delay_set(2, 120)
    client.connect_async(env["MQTT_SERVER"], int(env.get("MQTT_PORT", "1883")), 30)
    client.loop_start()
    threading.Thread(target=matrix.send_loop, daemon=True).start()
    print(f"Bereit als {matrix.user}", flush=True)

    wait = 0
    while True:
        try:
            since = bot.data["since"]
            result = matrix.sync(since)
            if since:  # beim allerersten Start nur den Startpunkt merken
                for sender, text in commands(result, matrix.room, matrix.user, time.time()):
                    answer = bot.on_command(sender, text)
                    if answer:
                        matrix.say(answer)
            with bot.lock:
                bot.data["since"] = result["next_batch"]
                bot.changed = True
                bot.flush_record()
            save()
            wait = 0
        except urllib.error.HTTPError as e:
            if e.code in (401, 403):
                raise SystemExit(f"Matrix-Anmeldung ungültig (HTTP {e.code})")
            wait = min(300, wait * 2 or 5)
            print(f"Matrix: HTTP {e.code}, neuer Versuch in {wait} s", flush=True)
        except (OSError, ValueError, KeyError) as e:
            wait = min(300, wait * 2 or 5)
            print(f"Matrix nicht erreichbar ({type(e).__name__}), neuer Versuch in {wait} s", flush=True)
        time.sleep(wait)


if __name__ == "__main__":
    main()
