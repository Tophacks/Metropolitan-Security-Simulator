# SPDX-License-Identifier: Apache-2.0
"""The officer adviser against a running command centre, and officers in the command centre itself."""
import json
import shlex
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).parents[2]
sys.path[:0] = [str(ROOT / "Tools/command_centre"), str(ROOT / "Tools/officer_adviser")]
import adviser  # noqa: E402
import server as centre  # noqa: E402

BINARY = centre.find_binary()
pytestmark = pytest.mark.skipif(not BINARY, reason="metrosim is not built")


@pytest.fixture
def city():
    p = subprocess.Popen([sys.executable, ROOT / "Tools/command_centre/server.py", "--port", "0", "--seed", "5", "--experimental-adviser"], stdout=subprocess.PIPE, text=True)
    yield adviser.Centre(p.stdout.readline().split()[2])
    p.terminate()


def program(tmp_path, body):
    file = tmp_path / "model.py"
    file.write_text(body)
    return lambda q: adviser.ask_program(shlex.split(f"{shlex.quote(sys.executable)} {shlex.quote(str(file))}"), q, 5)


def test_the_dashboard_can_show_and_follow_officers(city):
    city.call("/api/skip", {"hours": 72})
    everybody = city.call("/api/detail?kind=roster&id=0")["officers"]
    officers = [o for o in everybody if not o["leads"]]
    assert len(everybody) == 44 and len(officers) == 41 and any(o["mode"] != "off_duty" for o in officers)
    assert "error" in city.call("/api/command", {"type": "focus_officer", "a": next(o["id"] for o in everybody if o["leads"]), "b": 1})
    assert city.call("/api/state")["state"]["followed"] == []
    assert city.call("/api/command", {"type": "focus_officer", "a": officers[0]["id"], "b": 1}) == {"ok": True}
    assert [o["id"] for o in city.call("/api/state")["state"]["followed"]] == [officers[0]["id"]]
    person = city.call(f"/api/detail?kind=officer&id={officers[0]['id']}")
    assert set(person["traits"]) == {"openness", "conscientiousness", "extraversion", "agreeableness", "neuroticism"}
    assert person["memories"] or person["relationships"]


def test_advice_reaches_only_followed_officers_and_replays_without_the_adviser(city, tmp_path):
    assert adviser.round_of_advice(city, adviser.rules, {}, 3600) == 0  # nobody is followed
    for person in (3, 5):
        city.call("/api/command", {"type": "focus_officer", "a": person, "b": 1})
    last = {}
    assert adviser.round_of_advice(city, adviser.rules, last, 8 * 3600) == 2
    assert adviser.round_of_advice(city, adviser.rules, last, 8 * 3600) == 0  # not again until time has passed
    seen = tmp_path / "question.json"
    model = program(tmp_path, f"import json,sys\nq=json.load(sys.stdin)\nopen({str(seen)!r},'w').write(json.dumps(q))\nprint(json.dumps({{'activity':'study','strength':1}}))")
    for _ in range(4):
        city.call("/api/skip", {"hours": 9})
        assert adviser.round_of_advice(city, model, last, 8 * 3600) == 2
    question = json.loads(seen.read_text())
    assert "study" in question["activities"] and "firm" in question["approaches"] and question["officer"]["id"] == 5
    save = tmp_path / "city.json"
    name = "adviser test"
    file = centre.SAVES / f"{name}.save.json"
    try:
        assert city.call("/api/save", {"name": name}) == {"ok": True}
        save.write_bytes(file.read_bytes())
    finally:
        file.unlink(missing_ok=True)
    kinds = [c["type"] for c in json.loads(save.read_text())["commands"]]
    assert len(kinds) == 12
    replay = subprocess.run([BINARY, "replay", "--load", str(save)], capture_output=True, text=True)
    assert replay.returncode == 0, replay.stdout + replay.stderr


@pytest.mark.parametrize("body", ["raise SystemExit(3)", "print('no idea')", "print('[1]')", "print('{\"activity\":\"fly\"}')", "print('{\"approach\":\"dialogue\",\"strength\":7}')", "print('{}')"])
def test_a_confused_model_is_ignored(city, tmp_path, body):
    city.call("/api/command", {"type": "focus_officer", "a": 3, "b": 1})
    assert adviser.round_of_advice(city, program(tmp_path, body), {}, 3600, report=lambda _: None) == 0


def test_only_this_computer_is_asked():
    with pytest.raises(SystemExit):
        adviser.Centre("http://example.com:8710")
