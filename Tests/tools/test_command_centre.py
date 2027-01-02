# SPDX-License-Identifier: Apache-2.0
"""End-to-end tests of the command centre server and the metrosim command line. They need a built metrosim."""
import gzip
import json
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

import pytest

ROOT = Path(__file__).parents[2]
sys.path.insert(0, str(ROOT / "Tools/command_centre"))
import server as centre  # noqa: E402

BINARY = centre.find_binary()
pytestmark = pytest.mark.skipif(not BINARY, reason="metrosim is not built")
SCENARIO = str(ROOT / "Simulation/Data/prototype_district.json")


@pytest.fixture(scope="module")
def url():
    p = subprocess.Popen([sys.executable, ROOT / "Tools/command_centre/server.py", "--port", "0", "--seed", "5"], stdout=subprocess.PIPE, text=True)
    yield p.stdout.readline().split()[2].rstrip("/")
    p.terminate()


def call(url, body=None, headers=None):
    q = urllib.request.Request(url, json.dumps(body).encode() if body is not None else None, {"Content-Type": "application/json", **(headers or {})})
    try:
        with urllib.request.urlopen(q) as r:
            return r.status, r.read()
    except urllib.error.HTTPError as e:
        return e.code, e.read()


def state(url):
    return json.loads(call(url + "/api/state")[1])


def test_clock_runs_without_a_client_and_stops_on_pause(url):
    assert call(url + "/api/speed", {"speed": 300})[0] == 200
    a = state(url)["state"]["now"]
    time.sleep(1)
    b = state(url)["state"]["now"]
    assert 150 < b - a < 600
    call(url + "/api/speed", {"speed": 0})
    c = state(url)["state"]["now"]
    time.sleep(0.3)
    assert state(url)["state"]["now"] == c
    assert call(url + "/api/speed", {"speed": 7})[0] == 400


def test_damage_is_drawn_from_the_simulation_and_survives_a_camera_change(url):
    """Leaving a district and returning shows the same damage, because the browser keeps none of its own."""
    building = json.loads(call(url + "/api/map")[1])["buildings"][7]
    x, y = building["x"], building["y"]
    assert call(url + "/api/command", {"type": "report_impact", "a": 1, "b": 7, "c": 1, "x": 45})[0] == 200
    here = json.loads(call(f"{url}/api/sites?x={x}&y={y}")[1])
    site = next(s for s in here if s["kind"] == "building" and s["target"] == 7)
    assert site["cells"] and site["pieces"] and site["debris"] == 1
    assert json.loads(call(url + "/api/sites?x=500000&y=500000")[1]) == []
    assert json.loads(call(f"{url}/api/sites?x={x}&y={y}")[1]) == here
    code, reply = call(url + "/api/command", {"type": "report_impact", "a": 1, "b": 7, "c": 1, "x": 0.2})
    assert code == 400 and b"slight" in reply
    assert call(url + "/api/sites?x=here&y=0")[0] == 400


def test_a_save_from_version_1_still_loads(tmp_path):
    """save_v1.json.gz was written by the last version 1 build. Its damaged places stay damaged, and are then repaired as usual."""
    old = json.loads(gzip.decompress((ROOT / "Tests/simulation/save_v1.json.gz").read_bytes()))
    assert old["save_version"] == 1
    (tmp_path / "old.json").write_text(json.dumps(old))
    subprocess.run([BINARY, "run", "--load", tmp_path / "old.json", "--days", "0", "--save", tmp_path / "new.json"], check=True, capture_output=True)
    new = json.loads((tmp_path / "new.json").read_text())
    before, after = old["damages"], new["damages"]
    assert new["save_version"] == 10 and new["migrated_from"] == 1 and len(before) == len(after) > 30
    for a, b in zip(before, after):
        assert (a["st"], a["tgt"], a["sev"], a["done"]) == (b["st"], b["tgt"], b["sev"], b["done"])
        assert bool(b["hits"]) == (b["st"] != 7)  # 7 is reopened, the last stage
    subprocess.run([BINARY, "run", "--load", tmp_path / "new.json", "--days", "30"], check=True, capture_output=True)


def test_commands_change_the_city_and_bad_ones_are_explained(url):
    assert call(url + "/api/command", {"type": "set_policy", "a": 0, "b": 0, "x": 0.9})[0] == 200
    assert state(url)["state"]["agencies"][0]["directive"][0] == 0.9
    code, reply = call(url + "/api/command", {"type": "set_policy", "a": 0, "b": 0, "x": 4})
    assert code == 400 and b"between 0 and 1" in reply
    assert call(url + "/api/command", {"type": "nonsense"})[0] == 400


def test_save_and_load_restore_the_same_moment(url):
    name = "automated test"
    file = centre.SAVES / f"{name}.save.json"
    try:
        assert call(url + "/api/save", {"name": name})[0] == 200
        before = state(url)["state"]
        call(url + "/api/skip", {"hours": 30})
        assert state(url)["state"]["now"] == before["now"] + 30 * 3600
        assert call(url + "/api/load", {"name": name})[0] == 200
        assert state(url)["state"] == before
    finally:
        file.unlink(missing_ok=True)


def test_only_the_local_page_may_talk_to_the_server(url):
    assert call(url + "/api/state", headers={"Host": "evil.example"})[0] == 403
    assert call(url + "/api/speed", {"speed": 0}, {"Origin": "https://evil.example"})[0] == 403
    assert call(url + "/api/speed", {"speed": 0}, {"Content-Type": "text/plain"})[0] == 403
    for path in ("/../server.py", "/%2e%2e/server.py", "/assets/../registry.json", "/api/nothing"):
        assert call(url + path)[0] == 404
    assert call(url + "/api/save", {"name": "../outside"})[0] == 400
    for path in ("/", "/app.js", "/style.css", "/observer.html", "/observer.js", "/destruction.js", "/vendor/three.min.js"):
        assert call(url + path)[0] == 200


def test_asset_packs_are_served_by_name_only(url):
    assert call(url + "/packs/town12/pack.json")[0] == 200
    assert call(url + "/packs/town12/models.bin.gz")[0] == 200
    for path in ("/packs/other/pack.json", "/packs/town12/../../registry.json", "/packs/town12/%2e%2e/registry.json", "/packs/town12/"):
        assert call(url + path)[0] == 404


def test_a_new_city_and_its_recordings():
    """Beginning again gives another city, the same number gives the same one, and recordings belong to the city they were made in."""
    p = subprocess.Popen([sys.executable, ROOT / "Tools/command_centre/server.py", "--port", "0", "--seed", "5"], stdout=subprocess.PIPE, text=True)
    try:
        url = p.stdout.readline().split()[2].rstrip("/")
        for wrong in ({}, {"seed": 0, "tension": 0}, {"seed": 3, "tension": 2}, {"seed": "3", "tension": 0}, {"seed": True, "tension": 0}, {"seed": 3, "tension": 0, "profile": "chaos"}):
            assert call(url + "/api/new", wrong)[0] == 400
        seen = []
        for seed in (8, 9, 8):
            assert call(url + "/api/new", {"seed": seed, "tension": 0.5})[0] == 200
            assert state(url)["state"]["now"] == 0 and state(url)["speed"] == 0
            assert call(url + "/api/skip", {"hours": 12})[0] == 200
            seen.append(json.dumps({k: v for k, v in state(url)["state"].items() if k != "load"}, sort_keys=True))
            assert json.loads(call(url + "/api/replays")[1]) == []
        assert seen[0] == seen[2] != seen[1]
        assert json.loads(call(url + "/api/replay?id=0&from=0")[1])["frames"] == []
        assert call(url + "/api/replay?id=x")[0] == 400
    finally:
        p.terminate()


def test_how_often_things_come_to_a_fight_is_a_setting():
    """The profile belongs to the city: it can be chosen at the start, changed later, and is no order that the minister gives."""
    p = subprocess.Popen([sys.executable, ROOT / "Tools/command_centre/server.py", "--town12", "--binary", BINARY, "--port", "0", "--seed", "5", "--profile", "action"], stdout=subprocess.PIPE, text=True)
    try:
        url = p.stdout.readline().split()[2].rstrip("/")
        assert state(url)["state"]["profile"] == "action"
        for wrong in ({}, {"profile": "chaos"}, {"profile": 1}):
            assert call(url + "/api/profile", wrong)[0] == 400
        assert call(url + "/api/profile", {"profile": "high_intensity"})[0] == 200
        assert state(url)["state"]["profile"] == "high_intensity"
        assert call(url + "/api/command", {"type": "set_profile", "a": 0})[0] == 400
        for profile in ("high_intensity", "realism"):  # a new city in the town that is on a map of its own, too
            assert call(url + "/api/new", {"seed": 6, "tension": 0, "profile": profile})[0] == 200
            assert state(url)["state"]["profile"] == profile and state(url)["state"]["now"] == 0
    finally:
        p.terminate()


def test_replay_reproduces_a_saved_city(tmp_path):
    orders = tmp_path / "orders.json"
    orders.write_text(json.dumps([{"day": 1, "type": "set_policy", "a": 0, "b": 1, "x": 0.8}, {"day": 2.4, "type": "report_physical_damage", "a": 1, "b": 12, "x": 0.7}]))
    save = tmp_path / "city.json"
    run = lambda *a: subprocess.run([BINARY, *a], capture_output=True, text=True, timeout=120)
    r = run("run", "--scenario", SCENARIO, "--seed", "11", "--days", "12", "--commands", str(orders), "--save", str(save))
    assert r.returncode == 0, r.stderr
    r = run("replay", "--load", str(save))
    assert r.returncode == 0, r.stdout + r.stderr
    city = json.loads(save.read_text())
    key = next(k for k in walk(city) if k == ("materials",))
    node = city
    for k in key[:-1]:
        node = node[k]
    node["materials"] += 1
    save.write_text(json.dumps(city))
    assert run("replay", "--load", str(save)).returncode == 2  # an altered state no longer matches its command log


def walk(node, path=()):
    if isinstance(node, dict):
        for k, v in node.items():
            yield (*path, k)
            yield from walk(v, (*path, k))


def test_yard_runs_without_a_simulation_core(tmp_path):
    """The physical demonstration must open on a fresh checkout: nothing built, only this server."""
    p = subprocess.Popen([sys.executable, ROOT / "Tools/command_centre/server.py", "--port", "0", "--yard", "--binary", tmp_path / "missing"], stdout=subprocess.PIPE, text=True)
    try:
        page = next(w for w in p.stdout.readline().split() if w.endswith("physical.html"))
        base = page.rsplit("/", 1)[0]
        with urllib.request.urlopen(page) as r:
            assert "'wasm-unsafe-eval'" in r.headers["Content-Security-Policy"] and "'unsafe-eval'" not in r.headers["Content-Security-Policy"]
        for f, kind in (("physical/yard.js", "javascript"), ("physical/clips.json", "json"), ("vendor/jolt-physics.js", "javascript")):
            with urllib.request.urlopen(f"{base}/{f}") as r:
                assert kind in r.headers["Content-Type"]
        assert call(base + "/api/state")[0] == 503 and call(base + "/api/command", {"type": "pause"})[0] == 503
        assert call(base + "/api/registry")[0] == 200
        assert call(base + "/physical/../../server.py")[0] == 404
    finally:
        p.terminate()


def detail(url, kind, i):
    return json.loads(call(f"{url}/api/detail?kind={kind}&id={i}")[1])


def test_the_director_searches_for_a_chief_and_appoints_one(url):
    assert call(url + "/api/command", {"type": "open_search", "a": 1})[0] == 200
    q = next(s for s in state(url)["state"]["establishment"]["searches"] if s["agency"] == 1)
    c = detail(url, "search", q["id"])["candidates"][-1]
    assert call(url + "/api/command", {"type": "interview_candidate", "a": q["id"], "b": c["official"], "c": 2})[0] == 200
    after = next(x for x in detail(url, "search", q["id"])["candidates"] if x["official"] == c["official"])
    assert len(after["evidence"]) == len(c["evidence"]) + 1
    assert not any(isinstance(v, float) for e in after["evidence"] for v in e.values())  # words, never the hidden numbers
    code, reply = call(url + "/api/command", {"type": "appoint_leader", "a": 1, "b": 1, "c": c["official"]})
    assert code == 400 and b"chooses deputies" in reply
    assert call(url + "/api/command", {"type": "appoint_leader", "a": 1, "b": 0, "c": c["official"]})[0] == 200
    assert detail(url, "organisation", 1)["positions"][0]["official"] == c["official"]


def test_every_screen_of_an_agency_has_data(url):
    for kind, key in {"organisation": "divisions", "results": "measures", "procurement": "suppliers", "inventory": "categories", "finance": "accounts"}.items():
        assert detail(url, kind, 0)[key], kind
    finance = detail(url, "finance", 0)
    assert abs(finance["total_cash"] - finance["balance"] - finance["earmarked_funds"]) <= 1
    current = state(url)["state"]
    assert len(current["road_obstructions"]) == len(current["roads"])
    assert all(len(lanes) == 2 and all(n >= 0 for n in lanes) for lanes in current["road_obstructions"])
    assert "cases" in detail(url, "complaints", 0)
    d = detail(url, "division", detail(url, "organisation", 0)["divisions"][0]["id"])
    officer = detail(url, "officer", d["staff"][0]["id"])
    assert officer["equipment"] and all(e["asset"] and e["socket"] for e in officer["equipment"])
    member = detail(url, "member", d["staff"][0]["id"])  # the same record, also served for cities without individual officers
    assert member["name"] == officer["officer"]["name"] and member["equipment"] == officer["equipment"]
    assert "error" in detail(url, "officer", 999999)


def test_road_clearance_matches_routing_index_without_advancing_city(url):
    assert call(url + "/api/speed", {"speed": 0})[0] == 200
    before = state(url)["state"]
    for i, counts in enumerate(before["road_obstructions"]):
        code, reply = call(url + f"/api/detail?kind=road_clearance&id={i}")
        assert code == 200
        scan = json.loads(reply)
        assert scan["backend"] in ("reference-swept-obb", "jolt-native-5.3.0")
        assert scan["edge"] == i and scan["now"] == before["now"]
        assert len(scan["directions"]) == 2
        for direction, expected in zip(scan["directions"], counts):
            assert direction["indexed"] == len(direction["contacts"]) == expected
            assert all(0 <= hit["distance"] <= direction["length"] and hit["vehicle"] >= 0
                       for hit in direction["contacts"])
    assert state(url)["state"]["now"] == before["now"]


def test_entities_are_individuals_that_can_be_looked_up(url):
    """Every person and vehicle that a viewer draws is one the simulation knows by the same number, in the same place."""
    call(url + "/api/speed", {"speed": 0})
    seen = json.loads(call(url + "/api/entities?x=450&y=350")[1])
    assert len(seen["vehicles"]) > 50 and len({v["id"] for v in seen["vehicles"]}) == len(seen["vehicles"])
    for v in seen["vehicles"][:20]:
        d = json.loads(call(f"{url}/api/detail?kind=vehicle&id={v['id']}")[1])
        assert d["kind"] == v["kind"] and abs(d["x"] - v["x"]) < 0.1 and abs(d["y"] - v["y"]) < 0.1
        assert (d["place"] == "moving") == bool(v.get("moving"))
    for p in seen["people"][:20]:
        d = json.loads(call(f"{url}/api/detail?kind={'member' if 'agency' in p else 'civilian'}&id={p['id']}")[1])
        assert d["name"] and abs(d["x"] - p["x"]) < 0.1
    assert json.loads(call(url + "/api/entities?x=450&y=350")[1]) == seen
    assert call(url + "/api/entities?x=nan&y=1")[0] == 400


def test_demonstrations_are_listed_and_unknown_ones_refused():
    listed = subprocess.run([BINARY, "demo"], capture_output=True, text=True, cwd=ROOT)
    assert listed.returncode == 0
    assert {line.split()[0] for line in listed.stdout.splitlines()[:8]} == {"response", "collision", "crime_scene", "missing_person", "fire", "medical", "recovery", "rescue"}
    assert subprocess.run([BINARY, "demo", "--name", "nonsense"], capture_output=True, cwd=ROOT).returncode


def test_server_begins_with_a_demonstration_and_shows_the_scene_without_secrets():
    p = subprocess.Popen([sys.executable, ROOT / "Tools/command_centre/server.py", "--port", "0", "--demo", "rescue"], stdout=subprocess.PIPE, text=True)
    try:
        base = p.stdout.readline().split()[2].rstrip("/")
        incident = int(p.stdout.readline().split("follow=scene:")[1].split()[0])
        with urllib.request.urlopen(base + "/api/state") as r:
            state = json.load(r)["state"]
        scene = next(s for s in state["scenes"] if s["incident"] == incident)
        assert scene["kind"] == "collapse" and len({s["agency"] for s in scene["services"]}) > 1
        assert "trapped" not in scene  # only those who have been found are reported
        with urllib.request.urlopen(f"{base}/api/entities?x={scene['x']}&y={scene['y']}") as r:
            near = json.load(r)
        assert any(s["incident"] == incident for s in near["scenes"])
    finally:
        p.terminate()


class Script(centre.City):
    """A clock without a simulation: `replies` says what the core answers to each step."""

    def __init__(self):
        self.control = threading.RLock()
        self.speed, self.clock_generation = 0, 0
        self.watch, self.resume, self.began, self.calm_since = False, None, None, None


def test_the_combat_observer_slows_the_clock_and_gives_the_speed_back():
    city = Script()
    city.set_speed(300)
    city.set_watch(True)
    city.watched({"now": 100, "dangers": 0})
    assert city.speed == 300
    city.watched({"now": 105, "dangers": 1, "began": 7})
    assert (city.speed, city.resume, city.began) == (1, 300, 7)
    city.watched({"now": 160, "dangers": 0})
    city.watched({"now": 170, "dangers": 0})
    assert city.speed == 1  # the place is still worth a look
    city.watched({"now": 175, "dangers": 1, "began": 8})  # and another one begins
    city.watched({"now": 200, "dangers": 0})
    assert (city.speed, city.resume) == (1, 300)
    city.watched({"now": 200 + centre.AFTERMATH, "dangers": 0})
    assert (city.speed, city.resume) == (300, None)


def test_whoever_chooses_a_speed_keeps_it():
    city = Script()
    city.set_speed(1200)
    city.set_watch(True)
    city.watched({"now": 5, "dangers": 1, "began": 1})
    city.set_speed(0)  # paused by hand
    city.watched({"now": 10, "dangers": 0})
    city.watched({"now": 500, "dangers": 0})
    assert city.speed == 0
    city.set_speed(60)
    city.watched({"now": 505, "dangers": 1, "began": 2})
    city.set_watch(False)
    assert (city.speed, city.watch) == (60, False)


def test_watching_does_not_change_the_course_of_the_city():
    ends = []
    for watch in (0, 1):
        lines = []
        p = subprocess.Popen([BINARY, "serve", "--scenario", ROOT / "Simulation/Data/town12.json", "--seed", "3", "--profile", "high_intensity"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        def ask(**q):
            p.stdin.write(json.dumps(q) + "\n")
            p.stdin.flush()
            return json.loads(p.stdout.readline())
        now, began = 0, 0
        while now < 2 * 86400:
            r = ask(op="advance", seconds=min(1800, 2 * 86400 - now), watch=watch)
            now, began = r["now"], began + ("began" in r)
        ends.append((ask(op="state"), began))
        p.stdin.close()
        p.wait()
    assert ends[0][0] == ends[1][0]
    assert ends[1][1] > 0
