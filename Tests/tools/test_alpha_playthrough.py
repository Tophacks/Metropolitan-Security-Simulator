# SPDX-License-Identifier: Apache-2.0
"""Run the actual district and region through a minister's first week over HTTP.

The standalone form is also useful when pytest is unavailable:
METROSIM=/absolute/path/to/metrosim python Tests/tools/test_alpha_playthrough.py
"""
import concurrent.futures
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.request
import urllib.error

ROOT = Path(__file__).resolve().parents[2]
BINARY = next((p for p in [Path(os.environ["METROSIM"])] if p.is_file()), None) if os.environ.get("METROSIM") else next(
    (p for p in [ROOT / "build/metrosim", ROOT / "build/Release/metrosim.exe"] if p.is_file()), None
)


@unittest.skipUnless(BINARY, "build metrosim first")
class CityTestCase(unittest.TestCase):
    scenario_args = []
    seed = 7

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.server = subprocess.Popen(
            [sys.executable, str(ROOT / "Tools/command_centre/server.py"), "--binary", str(BINARY),
             "--port", "0", "--seed", str(self.seed), "--saves", self.temp.name, *self.scenario_args],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        )
        self.addCleanup(self.stop_server)
        self.url = self.server.stdout.readline().split()[2]

    def stop_server(self):
        self.server.terminate()
        self.server.communicate(timeout=10)

    def call(self, path, body=None):
        req = urllib.request.Request(self.url + path, None if body is None else json.dumps(body).encode(),
                                     {"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(req, timeout=120) as reply:
                return json.loads(reply.read())
        except urllib.error.HTTPError as exc:
            if exc.code != 400:
                raise
            return json.loads(exc.read())

    def command(self, type_, **fields):
        self.assertEqual(self.call("api/command", {"type": type_, **fields}), {"ok": True})

    def state(self):
        return self.call("api/state")["state"]


class AlphaPlaythrough(CityTestCase):
    def test_first_week(self):
        before = self.state()
        self.assertEqual(before["now"], 0)
        self.assertEqual(len(before["agencies"]), 3)
        self.assertEqual(len(before["history"]), 0)

        # Investigate a candidate, then appoint one through the same command
        # endpoints the interface uses. The scenario and seed are the default.
        self.command("open_search", a=0)
        search = self.state()["establishment"]["searches"][0]
        candidates = self.call(f"api/detail?kind=search&id={search['id']}")["candidates"]
        old = before["agencies"][0]["positions"][0]["holder"]
        candidate = next(c for c in candidates if not c["withdrawn"] and c["official"] != old["id"])
        self.command("interview_candidate", a=search["id"], b=candidate["official"], c=0)
        evidence = self.call(f"api/detail?kind=search&id={search['id']}")["candidates"]
        self.assertTrue(next(c for c in evidence if c["official"] == candidate["official"])["evidence"])
        self.command("appoint_leader", a=0, b=0, c=candidate["official"])
        self.assertEqual(self.state()["agencies"][0]["positions"][0]["holder"]["id"], candidate["official"])

        self.command("set_policy", a=0, b=1, x=0.8)
        self.command("set_budget_share", a=0, x=0.4)
        self.command("set_oversight_funding", x=0.65)
        updated = self.state()
        self.assertAlmostEqual(updated["agencies"][0]["directive"][1], 0.8)
        self.assertAlmostEqual(updated["agencies"][0]["share"], 0.4)
        self.assertAlmostEqual(sum(a["share"] for a in updated["agencies"]), 1, places=2)
        self.assertAlmostEqual(updated["oversight"]["funding"], 0.65)

        for _ in range(7):
            self.assertNotIn("error", self.call("api/skip", {"hours": 24}))
        week = self.state()
        self.assertEqual(week["now"], 7 * 86400)
        self.assertEqual([row[0] for row in week["history"]], list(range(7)))
        self.assertGreater(sum(row[3] for row in week["history"]), 0)
        self.assertGreater(sum(a["resolved"] for a in week["agencies"]), 0)
        # Neutral confidence is a legitimate outcome; do not force a change.
        self.assertTrue(0 <= week["confidence"] <= 1)
        self.assertGreater(len({tuple(row[1:]) for row in week["history"]}), 1)
        self.assertEqual(self.call("api/save", {"name": "first week"}), {"ok": True})

        # Start the clock before restoring, to exercise an in-flight simulation.
        self.assertEqual(self.call("api/speed", {"speed": 6000}), {"ok": True})
        time.sleep(0.25)
        self.assertEqual(self.call("api/load", {"name": "first week"}), {"ok": True})
        self.assertEqual(self.call("api/state")["speed"], 0)
        time.sleep(0.2)
        self.assertEqual(self.state(), week)
        print(f"ALPHA: seven days, {sum(row[3] for row in week['history'])} incidents, "
              f"{sum(a['resolved'] for a in week['agencies'])} resolved, exact save restoration")

    def test_personal_board_commitment(self):
        self.command("open_search", a=0)
        board = self.state()["establishment"]["searches"][0]
        self.command("attend_board", a=board["id"])
        attended = self.state()
        self.assertEqual(attended["establishment"]["minister_board"], board["id"])
        self.assertEqual(attended["establishment"]["minister_busy_until"], 7200)
        # An unrelated decision is refused, not queued or silently applied.
        refused = self.call("api/command", {"type": "set_budget_share", "a": 1, "x": 0.2})
        self.assertIn("attending", refused["error"])
        self.assertEqual(self.state(), attended)
        candidate = self.call(f"api/detail?kind=search&id={board['id']}")["candidates"][0]
        self.command("interview_candidate", a=board["id"], b=candidate["official"], c=0)
        self.assertEqual(self.call("api/save", {"name": "board"}), {"ok": True})
        self.assertNotIn("error", self.call("api/skip", {"hours": 1}))
        self.assertIn("error", self.call("api/command", {"type": "set_budget_share", "a": 1, "x": 0.2}))
        self.assertEqual(self.call("api/load", {"name": "board"}), {"ok": True})
        self.assertEqual(self.state()["establishment"]["minister_busy_until"], 7200)
        self.assertNotIn("error", self.call("api/skip", {"hours": 2}))
        self.assertEqual(self.state()["establishment"]["minister_board"], -1)
        self.command("set_budget_share", a=1, x=0.2)

    def test_simultaneous_saves_and_pause(self):
        self.call("api/speed", {"speed": 6000})
        time.sleep(0.2)
        self.call("api/speed", {"speed": 0})
        paused = self.state()
        time.sleep(0.2)
        self.assertEqual(self.state(), paused)
        # Same-name writes from two tabs must not race on the temporary file.
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            replies = list(pool.map(lambda _: self.call("api/save", {"name": "checkpoint"}), range(8)))
        self.assertTrue(all(reply == {"ok": True} for reply in replies))
        self.assertEqual(self.call("api/saves"), ["checkpoint"])
        self.assertEqual(self.call("api/load", {"name": "checkpoint"}), {"ok": True})
        self.assertEqual(self.state(), paused)
        self.assertEqual(len(list(Path(self.temp.name).glob("*.partial"))), 0)


class Town12AlphaPlaythrough(CityTestCase):
    """The alpha scenario in Town12. Nobody has to do anything for a week to happen. In this city a protest turns, too."""
    # Crewing and groups changed the deterministic event sequence. Seed 20
    # exercises both peaceful and disorderly gatherings with the new motion
    # model; retain the original coverage assertions rather than weaken them.
    seed = 20
    scenario_args = ["--town12"]

    def week(self, hook=None):
        types, gatherings, disorder, doing, seen = {}, set(), set(), set(), set()
        # Much begins on the hour and is over before the next, so the city is looked at twenty minutes past.
        self.assertNotIn("error", self.call("api/skip", {"hours": 1 / 3}))
        for step in range(7 * 24):
            s = self.state()
            for i in s["incidents"]:
                if i["id"] not in seen:
                    seen.add(i["id"])
                    types[i["type"]] = types.get(i["type"], 0) + 1
                    doing |= {p["doing"] for p in self.call(f"api/entities?x={i['x']}&y={i['y']}")["people"] if "doing" in p}
            for a in s["public_safety"]["assemblies"]:
                gatherings.add(a["incident"])
                if a["disorder"]:
                    disorder.add(a["incident"])
            if hook:
                hook(step, s)
            self.assertNotIn("error", self.call("api/skip", {"hours": 1 if step < 7 * 24 - 1 else 2 / 3}))
        return self.state(), types, gatherings, disorder, doing

    def test_a_week_without_the_minister(self):
        commuting, briefed = [], []

        def watch(step, s):
            commuting.append(s["civilians"]["working"])
            if s.get("regional_brief", {}).get("at"):
                briefed.append(s["regional_brief"]["at"])
            if step == 100:
                self.assertEqual(self.call("api/save", {"name": "underway"}), {"ok": True})

        world = self.call("api/map")
        self.assertEqual(world["map"], "town12")
        week, types, gatherings, disorder, doing = self.week(watch)
        self.assertEqual(week["now"], 7 * 86400)
        self.assertGreater(max(commuting), 500)  # people go to work and come home
        self.assertLess(min(commuting), 50)
        for kind in ("property crime", "assault", "fire", "medical emergency", "traffic collision", "peaceful demonstration"):
            self.assertIn(kind, types)
        self.assertGreater(len(gatherings), len(disorder))
        self.assertGreaterEqual(len(disorder), 1)
        p = week["public_safety"]
        for key in ("reported", "files", "arrests", "charged", "admitted"):
            self.assertGreater(p[key], 0, key)
        self.assertGreater(p["remanded"], 0)
        self.assertGreater(week["reroutes"], 0)  # closed roads send traffic elsewhere
        self.assertTrue(week["damages"])
        self.assertGreater(len(set(briefed)), 3)  # the vice-minister keeps reporting
        self.assertTrue({"lie", "attend", "talk"} <= doing, doing)  # an hourly look; treatment takes minutes and is followed in society.contact
        self.assertGreater(sum(a["resolved"] for a in week["agencies"]), 50)
        # The same week again from a save made in the middle of it.
        self.assertEqual(self.call("api/load", {"name": "underway"}), {"ok": True})
        for hours in (67, 2 / 3):
            self.assertNotIn("error", self.call("api/skip", {"hours": hours}))
        self.assertEqual(self.state(), week)
        print(f"TOWN12: seven days without a command; {sum(types.values())} incidents, {len(gatherings)} assemblies of which {len(disorder)} "
              f"with disorder, {p['arrests']} arrests, {p['admitted']} admitted, {p['deaths']} died")

    def test_decisions_have_consequences(self):
        # Three cities, each with and without the decisions. What the dismissal costs at once shows in their sum after a week;
        # in a single one a wrecked vehicle can cost more. test_budget.py looks at each decision alone, and at the monthly payment.
        balance = {"cut": 0, "left": 0}
        for seed in (20, 21, 22):
            after = {}
            for what in ("cut", "left"):
                self.stop_server()
                self.seed = seed
                self.setUp()
                if what == "cut":
                    self.command("set_budget_share", a=0, x=0.02)
                    self.command("dismiss_leader", a=0, b=0)
                for _ in range(7):
                    self.assertNotIn("error", self.call("api/skip", {"hours": 24}))
                after[what] = self.state()
                balance[what] += after[what]["agencies"][0]["balance"]
            cut, left = after["cut"], after["left"]
            self.assertTrue(cut["agencies"][0]["positions"][0]["acting"])
            self.assertTrue([q for q in cut["establishment"]["searches"] if q["agency"] == 0])
            self.assertLess(cut["agencies"][0]["command"], left["agencies"][0]["command"])
            self.assertNotEqual(cut["public_safety"], left["public_safety"])
        self.assertLess(balance["cut"], balance["left"])


class RegionalAlphaPlaythrough(CityTestCase):
    scenario_args = ["--region"]

    def test_regional_government(self):
        initial = self.state()
        world = self.call("api/map")
        self.assertEqual(world["name"], "Greater Harrowgate")
        self.assertEqual(len(world["districts"]), 6)
        self.assertEqual(len(initial["agencies"]), 14)
        self.assertEqual(sum(initial["civilians"].values()), 3000)
        self.assertIn("federal", {a["tier"] for a in initial["agencies"]})
        self.assertIn("emergency", {a["tier"] for a in initial["agencies"]})
        self.assertAlmostEqual(sum(a["share"] for a in initial["agencies"]), 1, places=2)

        # An unfilled vacancy is advertised and resolved by the delegated
        # office. No minister interview or appointment command is submitted.
        self.command("dismiss_leader", a=1, b=0)
        for _ in range(7):
            self.assertNotIn("error", self.call("api/skip", {"hours": 24}))
        week = self.state()
        self.assertEqual(week["now"], 7 * 86400)
        self.assertEqual(len(week["history"]), 7)
        self.assertGreater(sum(r[3] for r in week["history"]), 0)
        self.assertGreater(sum(a["resolved"] for a in week["agencies"]), 0)
        self.assertTrue(week["agencies"][1]["positions"][0]["acting"])
        board = next(q for q in week["establishment"]["searches"] if q["agency"] == 1)
        detail = self.call(f"api/detail?kind=search&id={board['id']}")
        self.assertTrue(detail["open"])
        self.assertTrue(detail["candidates"])

        self.assertEqual(self.call("api/save", {"name": "region week"}), {"ok": True})
        self.assertNotIn("error", self.call("api/skip", {"hours": 24}))
        self.assertEqual(self.call("api/load", {"name": "region week"}), {"ok": True})
        self.assertEqual(self.state(), week)
        self.assertEqual(self.call("api/map"), world)

        # Continue past the existing 60-day delegation deadline.
        for days in (31, 31, 7):
            self.assertNotIn("error", self.call("api/skip", {"hours": days * 24}))
        later = self.state()
        self.assertEqual(later["now"], 76 * 86400)
        self.assertFalse(later["agencies"][1]["positions"][0]["acting"])
        self.assertIsNotNone(later["agencies"][1]["positions"][0]["holder"])
        self.assertFalse(self.call(f"api/detail?kind=search&id={board['id']}")["open"])
        print(f"REGION: 6 districts, 14 agencies, day 76; first week "
              f"{sum(r[3] for r in week['history'])} incidents, "
              f"{sum(a['resolved'] for a in week['agencies'])} resolved; exact reload and delegated appointment")


class NaturalRegionalWeek(CityTestCase):
    scenario_args = ["--region"]
    seed = 9

    def test_natural_week_and_minister_scope(self):
        start = self.state()
        self.assertEqual(start["now"], 0)
        for agency in (a for a in start["agencies"] if a["tier"] in ("federal", "emergency")):
            self.assertFalse(agency["minister_managed"])
            for cmd in ("open_search", "dismiss_leader", "set_policy"):
                refused = self.call("api/command", {"type": cmd, "a": agency["id"], "b": 0, "x": 0.8})
                self.assertIn("authority", refused["error"])
        for cmd in ("set_staffing", "set_strength", "advise_officer", "trigger_incident"):
            self.assertIn("authority", self.call("api/command", {"type": cmd, "a": 0, "b": 0, "x": 1})["error"])
        self.assertIn("error", self.call("api/adviser", {"type": "advise_officer", "a": 0, "b": 0, "x": 1}))
        self.assertEqual(start, self.state())

        # A fixed natural seed, without commands that create incidents.
        self.assertEqual(self.call("api/save", {"name": "day zero"}), {"ok": True})
        for _ in range(7):
            self.assertNotIn("error", self.call("api/skip", {"hours": 24}))
        week = self.state()
        self.assertEqual(week["now"], 7 * 86400)
        self.assertEqual(self.call("api/save", {"name": "natural week"}), {"ok": True})
        world = json.loads((Path(self.temp.name) / "natural week.save.json").read_text())
        types = world["scenario"]["incident_types"]
        incidents = world["incidents"]
        kinds = {types[i["ty"]]["key"] for i in incidents}
        self.assertTrue({"peaceful_demonstration", "civil_disturbance", "property_crime",
                         "medical_emergency", "fire", "traffic_collision"} <= kinds)
        peaceful = [i for i in incidents if types[i["ty"]]["key"] == "peaceful_demonstration"]
        self.assertTrue(any(i["out"] == "concluded peacefully" for i in peaceful))
        self.assertTrue(all(types[i["ty"]]["lawful"] for i in peaceful))
        self.assertTrue(world["investigations"])
        self.assertTrue(world["damages"])
        self.assertTrue(any(types[i["ty"]]["blocks_road"] and i["sev"] > 0.25 for i in incidents))
        self.assertEqual(len(world["civilians"]), 3000)
        regional = world["regional"]
        self.assertTrue(regional["enabled"])
        self.assertTrue({"financial_crime", "false_alarm"} <= kinds)
        self.assertGreaterEqual(len(regional["networks"]), 2)
        members = [m for group in regional["networks"] for m in group["members"]]
        self.assertEqual(len(members), len(set(members)))
        self.assertTrue(all(0 <= m < len(world["civilians"]) for m in members))
        self.assertGreater(len(regional["links"]), len(regional["networks"]))
        self.assertTrue(any(types[incidents[link["incident"]]["ty"]]["key"] == "financial_crime"
                            for link in regional["links"]))
        self.assertTrue(all(len({m["intent"] for m in g["members"]}) >= 2 for g in regional["gatherings"]))
        self.assertTrue(any(g["closed"] and all(m["departed"] for m in g["members"]) for g in regional["gatherings"]))
        self.assertTrue(any(c["injured"] and c["admitted"] and c["treated"] > incidents[c["incident"]]["t0"]
                            for c in regional["collisions"]))
        for c in regional["collisions"]:
            self.assertEqual(world["vehicles"][c["vehicle"]]["own"], c["driver"])
            self.assertTrue(any(d["k"] == 2 and d["tgt"] == c["vehicle"] and d["inc"] == c["incident"] for d in world["damages"]))
        self.assertTrue(any(r["initial_type"] != r["type"] for r in regional["reports"]))
        self.assertTrue(all(incidents[r["incident"]]["tr"] <= r["received"] <= r["updated"] <= world["now"]
                            for r in regional["reports"]))
        self.assertEqual(week["regional_brief"], regional["brief"])
        self.assertNotIn("networks", week)
        self.assertNotIn("regional", week)
        reported = next(i for i in incidents if types[i["ty"]]["key"] == "false_alarm")
        brief = self.call(f"api/detail?kind=incident_brief&id={reported['id']}")
        self.assertTrue(any(r["initial_type"] == "medical emergency" and r["type"] == "false alarm"
                            for r in brief["reports"]))
        self.assertEqual(self.call("api/load", {"name": "day zero"}), {"ok": True})
        self.assertNotIn("error", self.call("api/skip", {"hours": 168}))
        self.assertEqual(self.state(), week)
        self.assertEqual(self.call("api/save", {"name": "week fast"}), {"ok": True})
        self.assertEqual((Path(self.temp.name) / "natural week.save.json").read_bytes(),
                         (Path(self.temp.name) / "week fast.save.json").read_bytes())
        print(f"NATURAL WEEK: seed 9, {len(incidents)} incidents, {len(peaceful)} peaceful demonstrations, "
              f"{len(world['investigations'])} investigations, {len(world['damages'])} damage records; "
              "identical complete saves for daily and seven-day advances")


if __name__ == "__main__":
    unittest.main()
