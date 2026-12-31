# SPDX-License-Identifier: Apache-2.0
"""Operations Mode through the server: the main menu, the pace of a campaign, and saves that never mix with those of the living city."""
import json
import re
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

import pytest

ROOT = Path(__file__).parents[2]
sys.path.insert(0, str(ROOT / "Tools/command_centre"))
import server as centre  # noqa: E402

pytestmark = pytest.mark.skipif(not centre.find_binary(), reason="metrosim is not built")


class Game:
    def __init__(self, saves, *more):
        self.process = subprocess.Popen([sys.executable, ROOT / "Tools/command_centre/server.py", "--port", "0", "--seed", "5", "--saves", saves, *more], stdout=subprocess.PIPE, text=True)
        self.url = re.search(r"http://127\.0\.0\.1:\d+", self.process.stdout.readline())[0]

    def get(self, path):
        with urllib.request.urlopen(self.url + path) as r:
            return json.loads(r.read())

    def post(self, path, **body):
        q = urllib.request.Request(self.url + path, json.dumps(body).encode(), {"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(q) as r:
                return json.loads(r.read())
        except urllib.error.HTTPError as e:
            return json.loads(e.read())

    def campaign(self):
        return self.get("/api/state")["state"].get("campaign")


@pytest.fixture
def game(tmp_path):
    g = Game(tmp_path, "--town12")
    g.saves = tmp_path
    yield g
    g.process.kill()


def until(check, seconds=40):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if found := check():
            return found
        time.sleep(0.2)
    raise AssertionError("it did not happen in time")


def test_a_campaign_runs_by_itself_and_saves_apart(game):
    assert game.get("/api/mode") == {"operations": False, "name": "Harrowgate Metropolitan Area", "possible": True}
    assert game.campaign() is None
    assert "error" in game.post("/api/pace", on=True) and "error" in game.post("/api/next")  # not in the living city
    assert "error" in game.post("/api/command", type="begin_campaign") and game.campaign() is None  # not an order of the minister
    assert game.post("/api/skip", hours=1).get("now")
    assert game.post("/api/save", name="town") == {"ok": True}

    assert game.post("/api/new", seed=3, tension=0.5, profile="action", operations=True) == {"ok": True}
    assert (game.saves / "Autosave.save.json").is_file()  # the city that was left
    state = game.get("/api/state")
    assert state["speed"] == 0 and state["state"]["campaign"]["operations"] == []
    assert game.post("/api/pace", on=True) == {"ok": True}
    first = until(lambda: game.campaign()["operations"])[0]
    assert first["stage"] == "approach" and first["task"] and first["name"]
    until(lambda: game.get("/api/state")["speed"] not in (0, 1))  # quicker on the way

    game.post("/api/speed", speed=0)
    assert game.get("/api/state")["pace"] is False  # who chooses a speed keeps it
    assert game.post("/api/save", name="first") == {"ok": True}
    assert game.get("/api/saves") == ["first"] and game.get("/api/saves?operations=0") == ["Autosave", "town"]
    for name, operations in (("first", False), ("town", True)):
        assert game.post("/api/load", name=name, operations=operations)["error"] == "no such save"
    (game.saves / "operations" / "mixed.save.json").write_bytes((game.saves / "town.save.json").read_bytes())
    assert "living city" in game.post("/api/load", name="mixed", operations=True)["error"]
    assert game.get("/api/mode")["operations"]  # a refused load changes nothing

    game.post("/api/skip", hours=5)
    before = game.campaign()
    assert before["total"]["operations"] >= 2
    game.post("/api/speed", speed=6000)
    until(lambda: (game.saves / "operations" / "Autosave.save.json").is_file())  # after an operation
    assert game.post("/api/load", name="town", operations=False) == {"ok": True}
    assert game.campaign() is None and not game.get("/api/mode")["operations"]
    assert game.post("/api/load", name="Autosave", operations=True) == {"ok": True}
    assert game.campaign()["total"]["operations"] >= before["total"]["operations"]


def test_only_the_town_has_operations(tmp_path):
    g = Game(tmp_path)
    try:
        now = g.get("/api/state")["state"]["now"]
        assert "Town12" in g.post("/api/new", seed=3, tension=0.5, operations=True)["error"]
        assert g.get("/api/state")["state"]["now"] == now and not g.get("/api/mode")["possible"]
    finally:
        g.process.kill()
