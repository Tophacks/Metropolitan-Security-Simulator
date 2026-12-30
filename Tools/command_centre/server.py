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
SPEEDS = (0, 1, 60, 300, 1200, 6000)
TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8", ".glb": "model/gltf-binary", ".svg": "image/svg+xml", ".json": "application/json", ".webp": "image/webp",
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
            if speed != self.speed:
                self.speed = speed
                self.clock_generation += 1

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
                    self.ask({"op": "advance", "seconds": step})
                    # When the machine cannot keep up, time slows down instead of piling up.
                    owed = min(owed - step, 1800)
                    self.load_factor = 0.9 * self.load_factor + 0.1 * (time.monotonic() - now) / 0.05


class Handler(BaseHTTPRequestHandler):
    experimental_adviser = False
    sandbox = False  # engagements may be staged and stepped through; for development and demonstration only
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
                snapshot = '{"speed":%d,"load":%.2f,"assets":%s,"sandbox":%s,"state":%s}' % (city.speed, city.load_factor, "true" if EXPORTS.is_dir() else "false", "true" if self.sandbox else "false", state or "null")
            return self.send(snapshot, status=200 if state else 503)
        if url.path == "/api/detail":
            return self.send(city.ask({"op": "detail", "kind": q.get("kind", ""), "id": int(q["id"]) if re.fullmatch(r"\d{1,9}", q.get("id", "")) else -1}))
        if url.path == "/api/interior":
            if not re.fullmatch(r"\d{1,7}", q.get("id", "")):
                return self.send({"error": "id must be the number of a building"}, status=400)
            return self.send(city.ask({"op": "interior", "id": int(q["id"])}, raw=True).strip())
        if url.path == "/api/engagement":
            if not re.fullmatch(r"\d{1,7}", q.get("id", "")):
                return self.send({"error": "id must be the number of an engagement"}, status=400)
            return self.send(city.ask({"op": "engagement", "id": int(q["id"]), "ground": int(q.get("ground") == "1")}, raw=True).strip())
        if url.path in ("/api/sites", "/api/entities", "/api/engagements"):
            at = {k: float(q[k]) for k in ("x", "y") if re.fullmatch(r"-?\d{1,6}(\.\d{1,3})?", q.get(k, ""))}
            if len(at) != 2:
                return self.send({"error": "x and y must be coordinates in metres"}, status=400)
            return self.send(city.ask({"op": url.path[5:], "ground": int(q.get("ground") == "1"), "all": int(q.get("all") == "1"), **at}, raw=True).strip())
        if url.path == "/api/replays":
            return self.send(city.ask({"op": "replays"}, raw=True).strip())
        if url.path == "/api/replay":
            if not all(re.fullmatch(r"\d{1,9}", q.get(k, "")) for k in ("id", "from")):
                return self.send({"error": "id and from must be numbers"}, status=400)
            return self.send(city.ask({"op": "replay", "id": int(q["id"]), "from": int(q["from"])}, raw=True).strip())
        if url.path == "/api/saves":
            return self.send(sorted(p.name.removesuffix(".save.json") for p in self.saves.glob("*.save.json")))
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
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length) if 0 <= length <= 65536 else b""
        if not self.trusted() or self.headers.get("Content-Type") != "application/json":
            return self.send({"error": "forbidden"}, status=403)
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

    def act(self, path, q):
        city = self.city
        if path == "/api/speed":
            if q.get("speed") not in SPEEDS:
                return {"error": f"speed must be one of {SPEEDS}"}
            city.set_speed(q["speed"])
            return {"ok": True}
        if path == "/api/skip":
            hours = q.get("hours")
            if not isinstance(hours, (int, float)) or not 0 < hours <= 24 * 31:
                return {"error": "can skip between 0 and 744 hours"}
            return city.ask({"op": "advance", "seconds": int(hours * 3600)})
        if path == "/api/new":
            seed, tension = q.get("seed"), q.get("tension")
            if type(seed) is not int or not 0 < seed < 10**9 or not isinstance(tension, (int, float)) or not 0 <= tension <= 1:
                return {"error": "a new city needs a number from 1 and a tension from 0 to 1"}
            city.set_speed(0)
            reply = city.ask({"op": "new", "seed": seed, "tension": tension})
            city.map = city.ask({"op": "map"}, raw=True)
            city.clock_generation += 1
            return reply
        if path == "/api/command":
            return city.ask({"op": "minister_command", **{k: q[k] for k in ("type", "a", "b", "c", "x") if k in q}})
        if path == "/api/adviser":
            if not self.experimental_adviser or q.get("type") != "advise_officer":
                return {"error": "experimental adviser is not enabled or command is not advice"}
            return city.ask({"op": "command", **{k: q[k] for k in ("type", "a", "b", "c", "x") if k in q}})
        if path in ("/api/engagement/stage", "/api/engagement/step"):
            return self.engagement(path, q)
        if path in ("/api/save", "/api/load"):
            name = q.get("name")
            if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 _-]{0,39}", name):
                return {"error": "use up to 40 letters, digits, spaces, hyphens or underscores"}
            file = Handler.saves / f"{name}.save.json"
            if path == "/api/save":
                Handler.saves.mkdir(parents=True, exist_ok=True)
                partial = file.with_suffix(".partial")
                partial.write_text(city.ask({"op": "save"}, raw=True), encoding="utf-8")
                partial.replace(file)
                return {"ok": True}
            if not file.is_file():
                return {"error": "no such save"}
            reply = city.ask({"op": "load", "text": file.read_text(encoding="utf-8")})
            if "error" not in reply:
                city.map = city.ask({"op": "map"}, raw=True)
                city.set_speed(0)
                city.clock_generation += 1
            return reply
        return {"error": "unknown action"}

    def engagement(self, path, q):
        """The sandbox: people who exist only there meet on the real ground of the city, and the page moves the clock itself."""
        if not self.sandbox:
            return {"error": "engagements can only be staged when the server was started with --sandbox"}
        def whole(name, low, high):
            v = q.get(name)
            return v if isinstance(v, int) and not isinstance(v, bool) and low <= v <= high else None
        if path.endswith("stage"):
            v = [whole("scenario", 0, 6), whole("officers", 1, 16), whole("opponents", 1, 16), whole("bystanders", 0, 16), whole("seed", 0, 999999)]
            if None in v:
                return {"error": "scenario 0-6, officers and opponents 1-16, bystanders 0-16 and seed 0-999999 are needed"}
            reply = self.city.ask({"op": "command", "type": "stage_engagement", "a": v[0], "b": v[1] + 100 * v[2] + 10000 * v[3], "c": v[4]})
            if "error" in reply:
                return reply
            if v[0] == 6:  # two groups of residents: the city itself goes on, in real time
                self.city.set_speed(1)
                return {"clash": True}
            number, ground = -1, 1
        else:
            number, ground = whole("id", 0, 9999999), int(q.get("ground") is True)
            if number is None or whole("seconds", 0, 10) is None:
                return {"error": "id and seconds 0-10 are needed"}
            for _ in range(q["seconds"]):  # one at a time: a view tells of the last second only
                self.city.ask({"op": "advance", "seconds": 1})
        return self.city.ask({"op": "engagement", "id": number, "ground": ground})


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
    ap.add_argument("--demo", help="begin with an emergency demonstration on the Town12 streets; `metrosim demo` lists them")
    ap.add_argument("--yard", action="store_true", help="serve only the training yard, which needs no simulation core")
    ap.add_argument("--saves", type=Path, default=SAVES, help="folder for saved cities")
    ap.add_argument("--open", action="store_true", help="show the page in the default browser once the city runs")
    ap.add_argument("--experimental-adviser", action="store_true", help="enable developer-only officer advice endpoint")
    ap.add_argument("--sandbox", action="store_true", help="allow engagements to be staged for demonstration (observer.html?camera=engagement)")
    a = ap.parse_args()
    if a.sandbox and not (a.scenario or a.region):
        a.town12 = True  # the city with legislation, streets and rooms
    Handler.experimental_adviser = a.experimental_adviser
    if not a.binary and not a.yard:
        sys.exit("metrosim is not built yet: cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build")
    scenario_file = a.scenario or str(ROOT / "Simulation/Data" / ("town12.json" if a.town12 or a.demo else "metropolitan_region.json" if a.region else "prototype_district.json"))
    arguments = ["--scenario", scenario_file, "--seed", a.seed] + (["--civilians", a.civilians] if a.civilians else []) + (["--tension", a.tension] if a.tension else []) + (["--demo", a.demo] if a.demo else [])
    if not a.yard:
        Handler.city = City(a.binary, arguments)
        Handler.sandbox = a.sandbox
        if a.sandbox:
            Handler.city.set_speed(0)
            Handler.city.ask({"op": "advance", "seconds": 10 * 3600})
    Handler.saves = a.saves
    server = ThreadingHTTPServer(("127.0.0.1", a.port), Handler)
    server.daemon_threads = True
    here = f"http://127.0.0.1:{server.server_port}/"  # by number: Windows tries IPv6 for "localhost" first, which costs seconds per request
    print(f"Training yard: {here}physical.html" if a.yard else f"Command centre: {here}   3D observer: {here}observer.html   Training yard: {here}physical.html", flush=True)
    page = "physical.html" if a.yard else ""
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
