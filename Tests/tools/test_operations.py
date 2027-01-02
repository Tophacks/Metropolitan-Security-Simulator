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


def test_a_player_commands_a_sandbox(game):
    new = lambda **settings: game.post("/api/new", seed=4, tension=0.5, profile="action", operations=True, settings=settings)
    assert "error" in new(nonsense=1) and "error" in new(kind="3") and "error" in new(hour=99)
    assert "error" in game.post("/api/new", seed=4, tension=0.5, settings={"control": 1})  # not for a living city
    assert new(control=1, kind=3, ground=4, hour=13, sky=0) == {"ok": True}
    order = lambda type, **more: game.post("/api/command", type=type, **more)
    assert "error" in order("operations_request", a=1)  # nothing has happened yet
    while game.campaign()["next"]:
        assert game.post("/api/next") == {"ok": True}

    def ready():
        game.post("/api/skip", hours=0.005)
        e = game.campaign().get("engagement")
        return e if e and e["reported"] else None
    e = until(ready)
    c = game.campaign()
    assert c["operations"][-1]["kind"] == "stronghold" and c["settings"]["ground"] == 4 and e["stage"] == "planning" and not e["delegated"]
    assert int(game.get("/api/state")["state"]["now"] % 86400 // 3600) == 13
    team = min((t for t in c["ready"] if t["kind"] == "response" and not t["sent"]), key=lambda t: t["away"])
    for t in c["ready"]:  # a crew that was close by may have gone there by itself
        assert not t["sent"] or "already" in order("operations_deploy", a=t["unit"], b=1)["error"]
    assert order("operations_deploy", a=team["unit"], b=1) == {"ok": True} and "error" in order("operations_deploy", a=team["unit"], b=0)
    assert order("operations_request", a=2) == {"ok": True}
    now = game.campaign()
    assert now["funds"] < c["funds"] and now["engagement"]["cost"] > 0 and sum(t["sent"] for t in now["ready"]) >= 2  # the first crews go by themselves
    assert next(t for t in now["ready"] if t["unit"] == team["unit"])["reserve"]
    assert order("operations_deploy", a=team["unit"], b=3) == {"ok": True} and order("operations_order", a=2) == {"ok": True}
    assert game.campaign()["engagement"]["will"] == "hold"
    assert order("operations_order", a=4) == {"ok": True} and game.campaign()["engagement"]["delegated"]


def test_nobody_waits_a_day_for_a_chosen_hour(game):
    assert game.post("/api/new", seed=21, tension=0.5, profile="action", operations=True, settings={"kind": 3, "hour": 12}) == {"ok": True}
    began = time.monotonic()
    assert game.post("/api/pace", on=True) == {"ok": True}
    until(lambda: game.campaign()["operations"])
    assert time.monotonic() - began < 45  # most of a day at the ordinary pace takes minutes
    assert int(game.get("/api/state")["state"]["now"] % 86400 // 3600) == 12
    assert game.get("/api/state")["speed"] < 100  # and from there on it can be watched


def test_only_the_town_has_operations(tmp_path):
    g = Game(tmp_path)
    try:
        now = g.get("/api/state")["state"]["now"]
        assert "Town12" in g.post("/api/new", seed=3, tension=0.5, operations=True)["error"]
        assert g.get("/api/state")["state"]["now"] == now and not g.get("/api/mode")["possible"]
    finally:
        g.process.kill()
