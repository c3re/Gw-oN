"""Tests ohne Netzwerk: python3 bot/test_bot.py"""
import json
import os
import re
import unittest

import gwon_bot as g

NOW = 1798455000.0
STATE = {"phase": "idle", "round": 0, "score": 33, "session_high": 99, "highscore": 99, "initials": "AD"}
STATS = {"games": 288, "avg_score": 19.4, "play_seconds": 17913, "avg_reaction_ms": 765,
         "ended": {"wrong": 241, "timeout": 42, "won": 5},
         "reaction_by_color": {"red": 735, "blue": 748, "yellow": 799, "green": 780}}


def trial(games):
    c = {"hits": 9, "avg_ms": 700, "sd_ms": 1, "hits_before": 9, "avg_ms_before": 780, "timeouts": 1, "wrong": 2}
    return {"palette": 2, "games": games, "goal": 50, "games_before": 287, "colors": {k: c for k in g.COLORS}}


class BotTest(unittest.TestCase):
    def setUp(self):
        self.out, self.now = [], NOW
        self.bot = g.Bot(self.out.append, clock=lambda: self.now)

    def send(self, sub, d, retained=False):
        self.bot.on_mqtt(sub, d if isinstance(d, bytes) else json.dumps(d).encode(), retained)

    def game(self, score, reason="wrong", avg=700, record=False, **kw):
        self.now += 60
        self.send("game", {"score": score, "reason": reason, "avg_reaction_ms": avg, "ended_at": int(self.now),
                           "new_record": record, "duration_s": 5, **kw})

    def test_day_best(self):
        self.game(10); self.game(25); self.game(25); self.game(24); self.game(30)
        self.assertEqual(["25 Punkte" in self.out[0], "30 Punkte" in self.out[1], len(self.out)], [True, True, 2])
        self.now += 86400
        self.game(22)
        self.assertEqual(len(self.out), 3)

    def test_win_and_fastest(self):
        self.game(99, "won", 600); self.game(99, "won", 650); self.game(99, "won", 550)
        self.assertEqual(["schnellste" in t for t in self.out], [True, False, True])

    def test_record_waits_for_initials(self):
        self.game(45, record=True)
        self.send("state", {**STATE, "phase": "over", "highscore": 45, "initials": ""})
        self.send("state", {**STATE, "phase": "initials", "highscore": 45, "initials": ""})
        self.assertEqual(self.out, [])
        self.send("state", {**STATE, "highscore": 45, "initials": "KS"})
        self.send("state", {**STATE, "highscore": 45, "initials": "KS"})
        self.assertEqual(len(self.out), 1)
        self.assertIn("von KS: 45 Punkte", self.out[0])

    def test_record_without_initials(self):
        self.game(45, record=True)
        self.now += g.RECORD_WAIT_S + 1
        self.bot.flush_record()
        self.assertIn("Neuer Highscore: 45", self.out[0])

    def test_retained_and_duplicates(self):
        d = {"score": 50, "reason": "wrong", "avg_reaction_ms": 700, "ended_at": int(NOW), "new_record": False}
        self.send("game", d, retained=True)
        self.assertEqual(self.out, [])
        self.send("game", d); self.send("game", d)
        self.assertEqual([len(self.out), len(self.bot.data["history"])], [1, 1])

    def test_invalid_is_dropped(self):
        for sub, d in [("game", b"{"), ("game", b"[]"), ("game", b"null"), ("game", {"score": 1000, "reason": "won"}),
                       ("game", {"score": True, "reason": "won"}), ("state", {**STATE, "initials": "@room"}),
                       ("state", {**STATE, "phase": "x"}), ("stats", {}), ("trial", {"colors": 1}), ("stats", b"\xff"),
                       ("state", {**STATE, "score": float("nan")}), ("x", {}), ("game", b"[" * 4000)]:
            self.send(sub, d)
        self.assertEqual([self.out, self.bot.data["history"], self.bot.data["state"], self.bot.data["stats"]], [[], [], None, None])

    def test_announce_limit(self):
        for _ in range(30):
            self.game(99, "won", 700)
        self.assertEqual(len(self.out), g.ANNOUNCE_PER_HOUR)

    def test_trial_once(self):
        self.send("trial", trial(49)); self.send("trial", trial(50)); self.send("trial", trial(51))
        self.assertEqual(len(self.out), 1)
        self.assertIn("Grün: 700 ms (780 ms), 2× falsch", self.out[0])

    def test_commands(self):
        for c in ("!highscore", "!statistik", "!heute", "!letzte", "!live", "!farbtest"):
            self.assertTrue(self.bot.on_command(c, c))  # ohne Daten
        self.send("state", STATE); self.send("stats", STATS); self.send("trial", trial(3)); self.send("availability", b"online")
        self.game(33); self.game(99, "won", 598)
        ask = lambda c: self.bot.on_command("b" + c, c)
        self.assertIn("99 Punkte (AD)", ask("!highscore"))
        self.assertIn("598 ms", ask("!highscore"))
        self.assertIn("Spiele: 288, Spielzeit 4 h 58 min", ask("!Statistik"))
        self.assertIn("19,4 Punkte", ask("!stats"))
        self.assertIn("2 Spiele, Bestwert 99 Punkte, im Schnitt 66,0 Punkte", ask("!heute"))
        self.assertTrue(ask("!letzte").splitlines()[0].endswith("99 Punkte, durchgespielt, 598 ms"))
        self.assertIn("frei", ask("!live"))
        self.assertIn("3 von 50", ask("!farbtest"))
        self.send("availability", b"offline")
        self.assertIn("nicht verbunden", ask("!live"))
        self.assertEqual([ask("hallo"), ask("!flaschen"), ask(""), ask("   ")], [None] * 4)

    def test_names_match_firmware(self):
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "net.cpp")) as f:
            source = f.read()
        names = lambda k: set(re.findall(r'"(\w+)"', re.search(k + r"\[\] = \{(.*?)\}", source)[1]))
        self.assertEqual(names("kPhases"), set(g.PHASES))
        self.assertEqual(names("kReasons"), set(g.REASONS))
        self.assertEqual(names("kColorNames"), set(g.COLORS))

    def test_live_while_playing(self):
        self.send("availability", b"online")
        self.send("state", b'{"phase":"playing","round":29,"score":28,"session_high":33,"highscore":99,"initials":"AD"}')
        self.assertEqual(self.bot.on_command("a", "!live"), "Es wird gespielt: Runde 29, 28 Punkte.")

    def test_command_limits(self):
        self.assertEqual(sum(bool(self.bot.on_command("a", "!hilfe")) for _ in range(20)), 6)
        self.assertEqual(sum(bool(self.bot.on_command(f"p{i}", "!hilfe")) for i in range(40)), 14)
        self.now += 61
        self.assertTrue(self.bot.on_command("a", "!hilfe"))

    def test_event_filter(self):
        ev = lambda **k: {"type": "m.room.message", "sender": "@a:x", "origin_server_ts": NOW * 1000,
                          "content": {"msgtype": "m.text", "body": "!hilfe"}, **k}
        events = [ev(), ev(sender="@bot:x"), ev(origin_server_ts=(NOW - 999) * 1000), ev(content={}),
                  ev(content={"msgtype": "m.notice", "body": "!hilfe"}), ev(content={"msgtype": "m.text", "body": 5})]
        sync = {"rooms": {"join": {"!r": {"timeline": {"events": events}}, "!other": {"timeline": {"events": [ev()]}}}}}
        self.assertEqual(list(g.commands(sync, "!r", "@bot:x", NOW)), [("@a:x", "!hilfe")])
        self.assertEqual(list(g.commands({}, "!r", "@bot:x", NOW)), [])


if __name__ == "__main__":
    unittest.main()
