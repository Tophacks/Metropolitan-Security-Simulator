"""A city that is opened again is the city that was saved, as the command centre shows it."""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import test_alpha_playthrough as playthrough


def differences(a, b, path=""):
    """Where two states differ, as lines to read."""
    if isinstance(a, dict) and isinstance(b, dict):
        return [line for k in sorted(a.keys() | b.keys()) for line in differences(a.get(k), b.get(k), f"{path}/{k}")]
    if isinstance(a, list) and isinstance(b, list) and len(a) == len(b):
        return [line for k, (x, y) in enumerate(zip(a, b)) for line in differences(x, y, f"{path}/{k}")]
    return [] if a == b else [f"{path}: {json.dumps(a)[:80]} is not {json.dumps(b)[:80]}"]


class SavedCity(playthrough.CityTestCase):
    seed = 20
    scenario_args = ["--town12"]

    def test_opened_again(self):
        self.assertNotIn("error", self.call("api/skip", {"hours": 30}))
        saved = self.state()
        self.assertGreater(saved["tasking"]["stats"]["patrol"]["given"], 100)
        self.assertEqual(self.call("api/save", {"name": "city"}), {"ok": True})
        self.assertNotIn("error", self.call("api/skip", {"hours": 12}))
        later = self.state()
        self.assertEqual(self.call("api/load", {"name": "city"}), {"ok": True})
        self.assertEqual(differences(self.state(), saved)[:40], [], "right after opening it")
        self.assertNotIn("error", self.call("api/skip", {"hours": 12}))
        self.assertEqual(differences(self.state(), later)[:40], [], "twelve hours later")
