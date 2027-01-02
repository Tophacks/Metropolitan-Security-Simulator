# SPDX-License-Identifier: Apache-2.0
"""Command centre server: keeps one `metrosim serve` process running and offers it to a browser on this computer.

    python Tools/command_centre/server.py --scenario Simulation/Data/prototype_district.json --seed 7

Only the Python standard library is needed. The server owns the clock, so the city keeps running when no browser is open.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import tempfile
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlparse

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
STATIC, EXPORTS, SAVES = HERE / "static", ROOT / "CityAssets" / "Exports", ROOT / "saves"
#: Asset packs of imported cities, by the name that the map gives.
PACKS = {"town12": ROOT / "CityAssets" / "Town12"}
#: simulated seconds per real second. The dashboard calls 60 "1x": one simulated hour per real minute.
SPEEDS = (0, 1, 4, 10, 20, 30, 60, 300, 1200, 6000)
#: seconds for which the observer still looks at the place where an encounter has ended
AFTERMATH = 20
#: the save that the game writes itself: a campaign after each operation, either kind of city when the other one is opened
AUTOSAVE = "Autosave"
PROFILES = ("realism", "action", "high_intensity")
#: what can be chosen for a campaign, in the order of the simulation (CampaignSetting in Simulation/World/Campaign.h)
SETTINGS = ("control", "intensity", "size", "difficulty", "arms", "kind", "ground", "hour", "sky", "faction")
TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8", ".glb": "model/gltf-binary", ".svg": "image/svg+xml", ".json": "application/json", ".webp": "image/webp", ".png": "image/png",
         ".gz": "application/octet-stream"}


class City:
    def __init__(self, binary, arguments):
        self.process = subprocess.Popen([str(binary), "serve", *arguments], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8")
        self.lock = threading.Lock()
        # A clock tick and a player action must be ordered as a whole, not
        # merely as separate protocol writes. Especially pause/load and saves.
        self.control = threading.RLock()
        self.speed = 0
        self.clock_generation = 0
        # The combat observer: real time while something dangerous goes on, and the chosen speed again afterwards.
        self.watch = False
        self.resume = None  # the speed to go back to
        self.began = None  # the encounter that began last
        self.calm_since = None  # city time since when nothing dangerous has gone on
        # Operations Mode: the city is a campaign, and with `pace` the simulation says how fast its time should pass.
        self.operations = False
        self.pace = False
        self.lived = False  # whether time has passed in this city
        self.over = None  # operations that are over; one more is a reason to save
        self.on_over = lambda: None
        self.load_factor = 0.0  # share of real time spent simulating
        self.map = self.ask({"op": "map"}, raw=True)
        if not self.map:
            raise SystemExit("metrosim did not start; see the message above")
        threading.Thread(target=self.clock, daemon=True).start()

    def ask(self, request, raw=False):
        with self.lock:
            try:
                self.process.stdin.write(json.dumps(request) + "\n")
                self.process.stdin.flush()
                reply = self.process.stdout.readline()
            except OSError:
                reply = ""
        return reply if raw else json.loads(reply or '{"error": "the simulation has stopped"}')

    def set_speed(self, speed):
        # Caller may already hold control (the successful load path does).
        with self.control:
            self.resume = None  # whoever chooses a speed keeps it
            if speed != self.speed:
                self.speed = speed
                self.clock_generation += 1

    def set_watch(self, on):
        with self.control:
            if not on and self.resume:
                self.set_speed(self.resume)
            self.watch, self.resume, self.began, self.calm_since = on, None, None, None

    def set_pace(self, on):
        with self.control:
            self.pace = on and self.operations
            if self.pace and not self.speed:
                self.set_speed(1)  # the next step says what is right

    def opened(self, operations):
        """Another city has taken the place of the one before. It stands still until somebody looks at it."""
        with self.control:
            self.map = self.ask({"op": "map"}, raw=True)
            self.set_speed(0)
            self.clock_generation += 1
            self.operations, self.pace, self.over = operations, False, None

    def paced(self, reply):
        if self.pace and self.speed and reply.get("pace", self.speed) != self.speed:
            self.set_speed(reply["pace"])
        if "over" in reply:
            if self.over is not None and reply["over"] > self.over:
                self.on_over()
            self.over = reply["over"]

    def watched(self, reply):
        """After a step while somebody watches: slow down when a danger begins, and speed up again once it has been over for a while."""
        if "began" in reply:
            self.began = reply["began"]
            if self.speed > 1:
                before = self.speed
                self.set_speed(1)
                self.resume = before
        if reply.get("dangers"):
            self.calm_since = None
        elif self.calm_since is None:
            self.calm_since = reply["now"]
        elif self.resume and reply["now"] - self.calm_since >= AFTERMATH:
            self.set_speed(self.resume)

    def clock(self):
        last, owed, generation = time.monotonic(), 0.0, self.clock_generation
        while self.process.poll() is None:
            time.sleep(0.05)
            with self.control:
                now = time.monotonic()
                if generation != self.clock_generation:
                    # No debt carried across a pause, speed change or restored
                    # save. A suspended clock must not advance a restored city.
                    generation = self.clock_generation
                    owed, last = 0.0, now
                    continue
                owed += (now - last) * self.speed
                last = now
                if self.speed and owed >= 1:
                    step = min(int(owed), 1800)
                    self.lived = True
                    if self.watch or self.operations:
                        reply = self.ask({"op": "advance", "seconds": step, "watch": 1})
                        if "now" in reply:
                            if self.watch and not self.pace:
                                self.watched(reply)
                            self.paced(reply)
                    else:
                        self.ask({"op": "advance", "seconds": step})
                    # When the machine cannot keep up, time slows down instead of piling up.
                    owed = min(owed - step, 1800)
                    self.load_factor = 0.9 * self.load_factor + 0.1 * (time.monotonic() - now) / 0.05


class Handler(BaseHTTPRequestHandler):
    experimental_adviser = False
    city: City | None = None  # None when only the training yard is served
    saves = SAVES
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def send(self, body, kind="application/json", status=200):
        data = body if isinstance(body, bytes) else (body if isinstance(body, str) else json.dumps(body)).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store" if kind == "application/json" else "no-cache")
        self.send_header("Content-Security-Policy", "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; connect-src 'self' blob:")
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(data)

    def trusted(self):
        """Refuse other sites and rebound names: this server is for the local user only."""
        host = self.headers.get("Host", "").rsplit(":", 1)[0]
        origin = self.headers.get("Origin")
        return host in ("localhost", "127.0.0.1") and (origin is None or urlparse(origin).netloc == self.headers.get("Host"))

    def do_GET(self):
        if not self.trusted():
            return self.send({"error": "forbidden"}, status=403)
        url = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        city = self.city
        if url.path == "/api/registry":
            return self.send((ROOT / "CityAssets" / "registry.json").read_bytes())
        if city is None and url.path.startswith("/api/"):
            return self.send({"error": "no city is running: this server was started with --yard"}, status=503)
        if url.path == "/api/map":
            return self.send(city.map)
        if url.path == "/api/state":
            with city.control:
                state = city.ask({"op": "state"}, raw=True).strip()
                snapshot = '{"speed":%d,"pace":%s,"watch":%s,"resume":%d,"load":%.2f,"assets":%s,"state":%s}' % (city.speed, "true" if city.pace else "false", "true" if city.watch else "false", city.resume or 0, city.load_factor, "true" if EXPORTS.is_dir() else "false", state or "null")
            return self.send(snapshot, status=200 if state else 503)
        if url.path == "/api/detail":
            return self.send(city.ask({"op": "detail", "kind": q.get("kind", ""), "id": int(q["id"]) if re.fullmatch(r"\d{1,9}", q.get("id", "")) else -1}))
        if url.path == "/api/interior":
            if not re.fullmatch(r"\d{1,7}", q.get("id", "")):
                return self.send({"error": "id must be the number of a building"}, status=400)
            return self.send(city.ask({"op": "interior", "id": int(q["id"])}, raw=True).strip())
        if url.path in ("/api/sites", "/api/entities"):
            at = {k: float(q[k]) for k in ("x", "y") if re.fullmatch(r"-?\d{1,6}(\.\d{1,3})?", q.get(k, ""))}
            if len(at) != 2:
                return self.send({"error": "x and y must be coordinates in metres"}, status=400)
            return self.send(city.ask({"op": url.path[5:], **at}, raw=True).strip())
        if url.path == "/api/replays":
            return self.send(city.ask({"op": "replays"}, raw=True).strip())
        if url.path == "/api/replay":
            if not all(re.fullmatch(r"\d{1,9}", q.get(k, "")) for k in ("id", "from")):
                return self.send({"error": "id and from must be numbers"}, status=400)
            return self.send(city.ask({"op": "replay", "id": int(q["id"]), "from": int(q["from"])}, raw=True).strip())
        if url.path == "/api/saves":
            folder = self.folder(q["operations"] == "1" if "operations" in q else city.operations)
            return self.send(sorted(p.name.removesuffix(".save.json") for p in folder.glob("*.save.json")))
        if url.path == "/api/mode":  # for the main menu
            world = json.loads(city.map)
            return self.send({"operations": city.operations, "name": world["name"], "possible": world.get("map") == "town12"})
        if url.path == "/clips.json":  # movements that the player has brought along (clips.py); usually there are none
            own = self.saves / "clips.json"
            return self.send(own.read_bytes() if own.is_file() else b"null", "application/json")
        path = unquote(url.path)
        pack = re.fullmatch(r"/packs/([a-z0-9]{1,20})/(.+)", path)
        if pack and pack[1] not in PACKS:
            return self.send({"error": "not found"}, status=404)
        base, rel = (PACKS[pack[1]], pack[2]) if pack else (EXPORTS, path[len("/assets/"):]) if path.startswith("/assets/") else (STATIC, "index.html" if path == "/" else path.lstrip("/"))
        target = (base / rel).resolve()
        if target.is_relative_to(base.resolve()) and target.is_file() and target.suffix in TYPES:
            return self.send(target.read_bytes(), TYPES[target.suffix])
        self.send({"error": "not found"}, status=404)

    def do_HEAD(self):
        self.do_GET()

    def do_POST(self):
        if not self.trusted() or self.headers.get("Content-Type") != "application/json":
            self.close_connection = True
            return self.send({"error": "forbidden"}, status=403)
        try:
            length = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            self.close_connection = True
            return self.send({"error": "invalid request length"}, status=400)
        if not 0 <= length <= 65536:
            self.close_connection = True
            return self.send({"error": "invalid request length"}, status=400)
        body = self.rfile.read(length)
        if self.city is None:
            return self.send({"error": "no city is running: this server was started with --yard"}, status=503)
        try:
            q = json.loads(body)
            assert isinstance(q, dict)
        except (ValueError, AssertionError):
            return self.send({"error": "expected a JSON object"}, status=400)
        with self.city.control:
            reply = self.act(urlparse(self.path).path, q)
        self.send(reply, status=400 if "error" in reply else 200)

    @classmethod
    def folder(cls, operations):
        """Campaigns are kept apart from the saves of the living city."""
        return cls.saves / "operations" if operations else cls.saves

    @classmethod
    def keep(cls):
        """Saves the running city by itself, in the folder of its kind."""
        city = cls.city
        return store_save(cls.folder(city.operations) / f"{AUTOSAVE}.save.json", city.ask({"op": "save"}, raw=True))

    def leave(self, operations):
        """Before a city of the other kind opens, the present one is saved, unless nothing has happened in it."""
        if operations != self.city.operations and (self.city.operations or self.city.lived):
            return self.keep()
        return {"ok": True}

    def act(self, path, q):
        city = self.city
        if path == "/api/pace":
            if not isinstance(q.get("on"), bool):
                return {"error": "on must be true or false"}
            if not city.operations:
                return {"error": "only a campaign has a pace of its own"}
            city.set_pace(q["on"])
            return {"ok": True}
        if path == "/api/next":
            return city.ask({"op": "next"})
        if path == "/api/speed":
            if q.get("speed") not in SPEEDS:
                return {"error": f"speed must be one of {SPEEDS}"}
            city.pace = False
            city.set_speed(q["speed"])
            return {"ok": True}
        if path == "/api/watch":
            if not isinstance(q.get("on"), bool):
                return {"error": "on must be true or false"}
            city.set_watch(q["on"])
            return {"ok": True}
        if path == "/api/skip":
            hours = q.get("hours")
            if not isinstance(hours, (int, float)) or not 0 < hours <= 24 * 31:
                return {"error": "can skip between 0 and 744 hours"}
            city.lived = True
            return city.ask({"op": "advance", "seconds": int(hours * 3600)})
        if path == "/api/new":
            seed, tension, profile = q.get("seed"), q.get("tension"), q.get("profile", "realism")
            if profile not in PROFILES:
                return {"error": f"profile must be one of {PROFILES}"}
            if type(seed) is not int or not 0 < seed < 10**9 or not isinstance(tension, (int, float)) or not 0 <= tension <= 1:
                return {"error": "a new city needs a number from 1 and a tension from 0 to 1"}
            operations = q.get("operations", False)
            if not isinstance(operations, bool):
                return {"error": "operations must be true or false"}
            wanted = q.get("settings", {})
            if not isinstance(wanted, dict) or any(k not in SETTINGS or type(v) not in (int, float) or v != v for k, v in wanted.items()):
                return {"error": f"settings must be numbers for some of {', '.join(SETTINGS)}"}
            if wanted and not operations:
                return {"error": "only a campaign has these settings"}
            if operations and json.loads(city.map).get("map") != "town12":
                return {"error": "Operations Mode needs the streets of Town12: start the server with --town12"}
            left = self.leave(operations)
            if "error" in left:
                return left
            city.set_speed(0)
            reply = city.ask({"op": "new", "seed": seed, "tension": tension, "profile": PROFILES.index(profile), "operations": int(operations)})
            for name, value in wanted.items() if "error" not in reply else ():
                refused = city.ask({"op": "minister_command", "type": "operations_setting", "a": SETTINGS.index(name), "x": value})
                if "error" in refused:
                    return refused
            city.opened(operations and "error" not in reply)
            city.lived = False
            return reply
        if path == "/api/profile":  # a setting of the game, not an order of the minister
            if q.get("profile") not in PROFILES:
                return {"error": f"profile must be one of {PROFILES}"}
            return city.ask({"op": "command", "type": "set_profile", "a": PROFILES.index(q["profile"])})
        if path == "/api/command":
            return city.ask({"op": "minister_command", **{k: q[k] for k in ("type", "a", "b", "c", "x") if k in q}})
        if path == "/api/adviser":
            if not self.experimental_adviser or q.get("type") != "advise_officer":
                return {"error": "experimental adviser is not enabled or command is not advice"}
            return city.ask({"op": "command", **{k: q[k] for k in ("type", "a", "b", "c", "x") if k in q}})
        if path in ("/api/save", "/api/load"):
            name = q.get("name")
            if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 _-]{0,39}", name):
                return {"error": "use up to 40 letters, digits, spaces, hyphens or underscores"}
            operations = q.get("operations", city.operations)
            if not isinstance(operations, bool):
                return {"error": "operations must be true or false"}
            file = self.folder(city.operations if path == "/api/save" else operations) / f"{name}.save.json"
            if path == "/api/save":
                return store_save(file, city.ask({"op": "save"}, raw=True))
            if not file.is_file():
                return {"error": "no such save"}
            try:
                saved = file.read_text(encoding="utf-8")
                campaign = bool((json.loads(saved).get("campaign") or {}).get("on"))
            except (OSError, UnicodeError):
                return {"error": "could not read the saved city"}
            except (ValueError, AttributeError, RecursionError):
                campaign = operations  # the simulation says what is wrong with it
            if campaign != operations:
                return {"error": "this save is a campaign of Operations Mode" if campaign else "this save is a living city, not a campaign"}
            left = self.leave(operations)
            if "error" in left:
                return left
            reply = city.ask({"op": "load", "text": saved})
            if "error" in reply:
                return reply
            city.opened(reply.pop("operations"))
            city.lived = True
            return reply
        return {"error": "unknown action"}


def store_save(file: Path, raw: str):
    """Never replace a good save with an incomplete simulation reply.

    The core returns a single, newline-terminated JSON world. Keep its exact
    bytes rather than reserializing, and use a uniquely named temporary file
    so simultaneous local game instances cannot share a partial file.
    """
    try:
        world = json.loads(raw)
    except (ValueError, TypeError, RecursionError):
        world = None
    if (not isinstance(raw, str) or not isinstance(world, dict) or not raw.endswith("\n")
            or type(world.get("save_version")) is not int or world["save_version"] < 1
            or not isinstance(world.get("scenario"), dict) or type(world.get("now")) is not int
            or any(not isinstance(world.get(key), list) for key in ("events", "vehicles", "people"))):
        return {"error": "the simulation did not return a complete save; existing saves were not changed"}
    del world
    partial = None
    try:
        file.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", newline="", dir=file.parent,
                                         prefix=file.name + ".", suffix=".partial", delete=False) as stream:
            partial = Path(stream.name)
            stream.write(raw)
        partial.replace(file)
    except (OSError, UnicodeError):
        return {"error": "could not write the saved city; existing saves were not changed"}
    finally:
        if partial is not None:
            try:
                partial.unlink(missing_ok=True)
            except OSError:
                pass
    return {"ok": True}


def find_binary():
    names = [ROOT / d / (n + e) for d in ("build", "build/Release", "build/Debug") for n in ("metrosim",) for e in ("", ".exe")]
    return next((p for p in names if p.is_file()), None)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=int, default=8710)
    ap.add_argument("--binary", type=Path, default=find_binary())
    scenario = ap.add_mutually_exclusive_group()
    scenario.add_argument("--scenario", help="load a specific scenario file")
    scenario.add_argument("--region", action="store_true", help="play Greater Harrowgate (six districts, fourteen agencies)")
    scenario.add_argument("--town12", action="store_true", help="play Harrowgate on the streets of CARLA's Town12 (656 junctions, 7,544 buildings)")
    ap.add_argument("--seed", default="7")
    ap.add_argument("--civilians")
    ap.add_argument("--tension", help="0 calm to 1 troubled: temper of the residents of a new city")
    ap.add_argument("--profile", choices=PROFILES, help="how often things come to a fight in a new city")
    ap.add_argument("--demo", help="begin with an emergency demonstration on the Town12 streets; `metrosim demo` lists them")
    ap.add_argument("--yard", action="store_true", help="serve only the training yard, which needs no simulation core")
    ap.add_argument("--saves", type=Path, default=SAVES, help="folder for saved cities")
    ap.add_argument("--open", action="store_true", help="show the page in the default browser once the city runs")
    ap.add_argument("--experimental-adviser", action="store_true", help="enable developer-only officer advice endpoint")
    a = ap.parse_args()
    Handler.experimental_adviser = a.experimental_adviser
    if not a.binary and not a.yard:
        sys.exit("metrosim is not built yet: cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build")
    scenario_file = a.scenario or str(ROOT / "Simulation/Data" / ("town12.json" if a.town12 or a.demo else "metropolitan_region.json" if a.region else "prototype_district.json"))
    arguments = ["--scenario", scenario_file, "--seed", a.seed] + (["--civilians", a.civilians] if a.civilians else []) + (["--tension", a.tension] if a.tension else []) + (["--profile", a.profile] if a.profile else []) + (["--demo", a.demo] if a.demo else [])
    if not a.yard:
        Handler.city = City(a.binary, arguments)
    Handler.saves = a.saves
    if Handler.city:
        Handler.city.on_over = Handler.keep
    server = ThreadingHTTPServer(("127.0.0.1", a.port), Handler)
    server.daemon_threads = True
    here = f"http://127.0.0.1:{server.server_port}/"  # by number: Windows tries IPv6 for "localhost" first, which costs seconds per request
    print(f"Training yard: {here}physical.html" if a.yard else f"Command centre: {here}   3D observer: {here}observer.html   Training yard: {here}physical.html", flush=True)
    page = "physical.html" if a.yard else "menu.html"
    if a.demo and Handler.city:
        page = "observer.html?follow=" + Handler.city.ask({"op": "demo"})["follow"]
        print(f"Demonstration: {here}{page}   (choose Real time to watch it)", flush=True)
    if a.open:
        print("Close this window to stop the city.", flush=True)
        webbrowser.open(here + page)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        if Handler.city:
            Handler.city.process.kill()


if __name__ == "__main__":
    main()
