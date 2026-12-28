# SPDX-License-Identifier: Apache-2.0
"""Starts the installed preview with its own Python and checks that a city runs, can be steered, saved and loaded, and that every page and model is served.

    python Packaging/windows/try_installed.py %LOCALAPPDATA%\\Programs\\MetropolitanSecurityPreview
"""
import json
import re
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path


def main(home):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as saves:
        p = subprocess.Popen([str(home / "runtime/python.exe"), str(home / "Tools/command_centre/server.py"), "--port", "0", "--region", "--saves", saves], stdout=subprocess.PIPE, text=True, cwd=saves)
        try:
            address = re.search(r"http://127\.0\.0\.1:\d+/", p.stdout.readline())[0]
            get = lambda path: urllib.request.urlopen(address + path, timeout=60).read()
            post = lambda path, body: json.loads(urllib.request.urlopen(urllib.request.Request(address + path, json.dumps(body).encode(), {"Content-Type": "application/json"}), timeout=120).read())
            before = json.loads(get("api/state"))
            assert before["assets"], "the 3D models are missing"
            world = json.loads(get("api/map"))
            assert world["name"] == "Greater Harrowgate" and len(world["districts"]) == 6
            assert len(before["state"]["agencies"]) == 14
            assert sum(before["state"]["civilians"].values()) == 3000
            command = lambda type_, **fields: post("api/command", {"type": type_, **fields})
            assert command("open_search", a=0) == {"ok": True}
            search = json.loads(get("api/state"))["state"]["establishment"]["searches"][0]
            candidates = json.loads(get(f"api/detail?kind=search&id={search['id']}"))["candidates"]
            old = before["state"]["agencies"][0]["positions"][0]["holder"]["id"]
            candidate = next(c for c in candidates if not c["withdrawn"] and c["official"] != old)
            assert command("interview_candidate", a=search["id"], b=candidate["official"], c=0) == {"ok": True}
            assert command("appoint_leader", a=0, b=0, c=candidate["official"]) == {"ok": True}
            assert command("set_policy", a=0, b=1, x=0.8) == {"ok": True}
            assert command("set_budget_share", a=0, x=0.4) == {"ok": True}
            assert command("set_oversight_funding", x=0.65) == {"ok": True}
            for _ in range(7):
                assert "error" not in post("api/skip", {"hours": 24})
            assert post("api/save", {"name": "trial"}) == {"ok": True}
            after = json.loads(get("api/state"))["state"]
            assert after["now"] == before["state"]["now"] + 7 * 86400
            assert len(after["history"]) == 7 and sum(r[3] for r in after["history"]) > 0
            assert after["regional_brief"]["at"] == after["now"]
            assert after["regional_brief"]["reported"] > 0
            assert "regional" not in after  # hidden network membership must not appear in the minister's state
            assert after["agencies"][0]["positions"][0]["holder"]["id"] == candidate["official"]
            assert after["agencies"][0]["directive"][1] == 0.8
            post("api/speed", {"speed": 300})
            time.sleep(3)
            assert json.loads(get("api/state"))["state"]["now"] > after["now"]
            assert post("api/load", {"name": "trial"}) == {"ok": True}
            time.sleep(0.2)
            restored = json.loads(get("api/state"))
            assert restored["speed"] == 0 and restored["state"] == after
            for page in ("", "briefing.js", "observer.html", "physical.html", "observer.js", "physical/clips.json", "vendor/three.min.js"):
                assert len(get(page)) > 500, page
            models = json.loads(get("api/registry"))
            for m in models:
                for lod in range(3):
                    assert get(f"assets/{m['category']}/{m['id']}_LOD{lod}.glb")[:4] == b"glTF", m["id"]
            print(f"The installed regional preview works: 6 districts, 14 agencies; minister appointed a chief, set policy and budget, seven days simulated, saved and loaded, {len(models)} models served.")
        finally:
            p.kill()


if __name__ == "__main__":
    main(Path(sys.argv[1]))
