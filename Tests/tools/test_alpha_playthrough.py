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

ROOT = Path(__file__).resolve().parents[2]
BINARY = next((p for p in [Path(os.environ["METROSIM"])] if p.is_file()), None) if os.environ.get("METROSIM") else next(
    (p for p in [ROOT / "build/metrosim", ROOT / "build/Release/metrosim.exe"] if p.is_file()), None
)


@unittest.skipUnless(BINARY, "build metrosim first")
class CityTestCase(unittest.TestCase):
    scenario_args = []

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.server = subprocess.Popen(
            [sys.executable, str(ROOT / "Tools/command_centre/server.py"), "--binary", str(BINARY),
             "--port", "0", "--seed", "7", "--saves", self.temp.name, *self.scenario_args],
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
        with urllib.request.urlopen(req, timeout=120) as reply:
            return json.loads(reply.read())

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


if __name__ == "__main__":
    unittest.main()
