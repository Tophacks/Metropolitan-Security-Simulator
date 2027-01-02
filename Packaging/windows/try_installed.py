# SPDX-License-Identifier: Apache-2.0
"""Starts the installed preview with its own Python and checks that a city runs, can be steered, saved and loaded, and that every page and model is served.

    python Packaging/windows/try_installed.py %LOCALAPPDATA%\\Programs\\MetropolitanSecurityPreview
"""
import json
import os
import re
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path


def branding(home):
    """Check the actual installed Windows branding, including after an upgrade."""
    import winreg

    icon = home / "branding" / "MetropolitanSecurity.ico"
    assert icon.is_file() and icon.read_bytes()[:6] == b"\0\0\1\0\7\0"
    key = r"Software\Microsoft\Windows\CurrentVersion\Uninstall\MetropolitanSecurityPreview"
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key) as registry:
        assert winreg.QueryValueEx(registry, "DisplayIcon")[0] == f"{icon},0"
        assert winreg.QueryValueEx(registry, "Publisher")[0] == "TopHacks"
    # Resolve Windows special folders (including redirected desktops), rather
    # than assuming their names or ignoring the real .lnk icon metadata.
    script = r"""
$ErrorActionPreference = 'Stop'
$wshell = New-Object -ComObject WScript.Shell
$name = 'Metropolitan Security Simulator Preview'
$menu = Join-Path ([Environment]::GetFolderPath('Programs')) $name
$links = @(Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) "$name.lnk")
foreach ($file in 'Command centre.lnk','Greater Harrowgate (generated city).lnk','First district.lnk','Training yard.lnk','Uninstall.lnk') {
    $links += Join-Path $menu $file
}
foreach ($link in $links) {
    if (-not (Test-Path -LiteralPath $link -PathType Leaf)) { throw "Missing shortcut: $link" }
    $location = $wshell.CreateShortcut($link).IconLocation
    $path, $index = $location -split ',(?=[^,]*$)'
    $actual = [Environment]::ExpandEnvironmentVariables($path.Trim().Trim('"'))
    if ($actual -ine $env:METRO_EXPECTED_ICON -or $index.Trim() -ne '0') {
        throw "Wrong shortcut icon for ${link}: $location"
    }
}
"""
    subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", script],
                   env={**os.environ, "METRO_EXPECTED_ICON": str(icon)}, check=True)
    print("Verified Metropolitan branding on all six shortcuts and installed-app registration.")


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


def town(home):
    """The imported city: the map, its asset pack, two days of life and a save."""
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as saves:
        p = subprocess.Popen([str(home / "runtime/python.exe"), str(home / "Tools/command_centre/server.py"), "--port", "0", "--town12", "--saves", saves], stdout=subprocess.PIPE, text=True, cwd=saves)
        try:
            address = re.search(r"http://127\.0\.0\.1:\d+/", p.stdout.readline())[0]
            get = lambda path: urllib.request.urlopen(address + path, timeout=60).read()
            post = lambda path, body: json.loads(urllib.request.urlopen(urllib.request.Request(address + path, json.dumps(body).encode(), {"Content-Type": "application/json"}), timeout=120).read())
            world, pack = json.loads(get("api/map")), json.loads(get("packs/town12/pack.json"))
            assert world["map"] == "town12" and len(world["buildings"]) == len(pack["buildings"]) == 7544
            for name in ("models.bin.gz", "far.bin.gz", "trees.bin.gz", *(f"cells/{c['x']}_{c['z']}.bin.gz" for c in pack["cells"])):
                assert get(f"packs/town12/{name}")[:2] == b"\x1f\x8b", name
            for name in {m[k] for m in pack["materials"] for k in ("map", "normal", "light") if k in m}:
                assert get(f"packs/town12/textures/{name}")[:4] == b"RIFF", name
            for _ in range(2):
                assert "error" not in post("api/skip", {"hours": 24})
            after = json.loads(get("api/state"))["state"]
            assert sum(r[3] for r in after["history"]) > 0
            assert post("api/save", {"name": "town"}) == {"ok": True} and post("api/skip", {"hours": 1}) and post("api/load", {"name": "town"}) == {"ok": True}
            assert json.loads(get("api/state"))["state"] == after
            for page in ("menu.html", "menu.js", "menu.css", "operations.js"):
                assert len(get(page)) > 500, page
            assert post("api/new", {"seed": 3, "tension": 0.5, "profile": "action", "operations": True}) == {"ok": True}
            for _ in range(5):
                assert "error" not in post("api/skip", {"hours": 1})
            campaign = json.loads(get("api/state"))["state"]["campaign"]
            assert campaign["total"]["operations"] > 1 and campaign["services"]
            assert post("api/save", {"name": "campaign"}) == {"ok": True}
            assert (Path(saves) / "operations" / "campaign.save.json").is_file() and "campaign" not in json.loads(get("api/saves?operations=0"))
            assert post("api/load", {"name": "town", "operations": False}) == {"ok": True}
            assert json.loads(get("api/state"))["state"] == after
            print(f"Operations Mode works: {campaign['total']['operations']} operations in five hours, saved apart from the city.")
            print(f"The installed Town12 works: {len(world['edges'])} roads, {len(pack['cells'])} cells and all textures served, two days simulated, saved and loaded.")
        finally:
            p.kill()


if __name__ == "__main__":
    branding(Path(sys.argv[1]))
    main(Path(sys.argv[1]))
    town(Path(sys.argv[1]))
