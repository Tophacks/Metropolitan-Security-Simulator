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
        p = subprocess.Popen([str(home / "runtime/python.exe"), str(home / "Tools/command_centre/server.py"), "--port", "0", "--saves", saves], stdout=subprocess.PIPE, text=True, cwd=saves)
        try:
            address = re.search(r"http://127\.0\.0\.1:\d+/", p.stdout.readline())[0]
            get = lambda path: urllib.request.urlopen(address + path, timeout=60).read()
            post = lambda path, body: json.loads(urllib.request.urlopen(urllib.request.Request(address + path, json.dumps(body).encode(), {"Content-Type": "application/json"}), timeout=120).read())
            before = json.loads(get("api/state"))
            assert before["assets"], "the 3D models are missing"
            assert "error" not in post("api/skip", {"hours": 24})
            assert post("api/save", {"name": "trial"}) == {"ok": True}
            after = json.loads(get("api/state"))["state"]
            assert after["now"] == before["state"]["now"] + 86400
            post("api/skip", {"hours": 6})
            assert "error" not in post("api/load", {"name": "trial"})
            assert json.loads(get("api/state"))["state"]["now"] == after["now"]
            post("api/speed", {"speed": 300})
            time.sleep(3)
            assert json.loads(get("api/state"))["state"]["now"] > after["now"]
            for page in ("", "observer.html", "physical.html", "observer.js", "physical/clips.json", "vendor/three.min.js"):
                assert len(get(page)) > 500, page
            models = json.loads(get("api/registry"))
            for m in models:
                for lod in range(3):
                    assert get(f"assets/{m['category']}/{m['id']}_LOD{lod}.glb")[:4] == b"glTF", m["id"]
            print(f"The installed preview works: day simulated, saved and loaded, {len(models)} models served.")
        finally:
            p.kill()


if __name__ == "__main__":
    main(Path(sys.argv[1]))
