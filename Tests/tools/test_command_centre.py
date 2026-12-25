# SPDX-License-Identifier: Apache-2.0
"""End-to-end tests of the command centre server and the metrosim command line. They need a built metrosim."""
import json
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
    for path in ("/", "/app.js", "/style.css", "/observer.html", "/observer.js", "/vendor/three.min.js"):
        assert call(url + path)[0] == 200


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
    key = next(k for k in walk(city) if k[-1] == "materials")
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
    assert "cases" in detail(url, "complaints", 0)
    d = detail(url, "division", detail(url, "organisation", 0)["divisions"][0]["id"])
    officer = detail(url, "officer", d["staff"][0]["id"])
    assert officer["equipment"] and all(e["asset"] and e["socket"] for e in officer["equipment"])
    assert "error" in detail(url, "officer", 999999)
