#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""How people and vehicles get about: who stands in whom, who walks through cars, who jumps and who is stuck, second by second.

    python3 Benchmarks/navigation.py --name my-change --binary build/metrosim [--before results/other.json]

Simulation only, nothing is drawn. Each share is of all seconds that somebody was watched out of doors.
"""
import argparse
import json
import math
import random
import subprocess
import time
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SHOULDERS = 0.45  # metres between the middles of two people below which they are in one another
SIZE = {"patrol_car": (4.9, 1.9), "suv": (4.9, 2.0), "ambulance": (6.6, 2.2), "fire_engine": (8.8, 2.5), "city_bus": (12.2, 2.5)}


class City:
    def __init__(self, binary, seed):
        self.p = subprocess.Popen([binary, "serve", "--scenario", ROOT / "Simulation/Data/town12.json", "--seed", str(seed)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.spent = 0

    def ask(self, **q):
        t = time.perf_counter()
        self.p.stdin.write(json.dumps(q) + "\n")
        self.p.stdin.flush()
        r = json.loads(self.p.stdout.readline())
        if q["op"] == "advance":
            self.spent += time.perf_counter() - t
        return r


def watch(city, where, seconds, out):
    last, still = {}, Counter()
    for _ in range(seconds):
        city.ask(op="advance", seconds=1, watch=1)
        x, y = where
        e = city.ask(op="entities", x=x, y=y)
        people = [p for p in e["people"] if not p.get("on") and "vehicle" not in p]
        squares = defaultdict(list)
        for p in people:
            squares[int(p["x"] // 2), int(p["y"] // 2)].append(p)
        cars = [(v, *SIZE.get(v["kind"], (4.6, 1.8))) for v in e["vehicles"] if not v.get("moving")]
        out["person_seconds"] += len(people)
        for p in people:
            i, j = int(p["x"] // 2), int(p["y"] // 2)
            near = [q for a in (-1, 0, 1) for b in (-1, 0, 1) for q in squares.get((i + a, j + b), ()) if q["key"] != p["key"]]
            if any(math.hypot(q["x"] - p["x"], q["y"] - p["y"]) < SHOULDERS and abs(q.get("z", 0) - p.get("z", 0)) < 1.5 for q in near):
                out["in_others"] += 1
                out["in_others_moving"] += bool(p.get("moving"))
                out["in_others:" + str(p.get("doing") or ("walk" if p.get("moving") else "stand"))] += 1
            for v, length, width in cars:
                dx, dy = p["x"] - v["x"], p["y"] - v["y"]
                if abs(dx) < 7 and abs(dy) < 7:
                    c, s = math.cos(v["h"]), math.sin(v["h"])
                    if abs(dx * c + dy * s) < length / 2 - 0.15 and abs(dy * c - dx * s) < width / 2 - 0.15:
                        out["in_cars"] += 1
                        out["in_cars:" + str(p.get("doing") or ("walk" if p.get("moving") else "stand"))] += 1
                        break
            key = p["key"]
            if key in last:
                went = math.hypot(p["x"] - last[key][0], p["y"] - last[key][1])
                out["jumps"] += went > 9
                still[key] = still[key] + 1 if p.get("moving") and went < 0.02 else 0
                out["stuck"] += still[key] > 20
            last[key] = (p["x"], p["y"])
        moving = [(v, *SIZE.get(v["kind"], (4.6, 1.8))) for v in e["vehicles"] if v.get("moving") and "on" not in v]  # not the car on a recovery truck
        out["vehicle_seconds"] += len(moving)
        for n, (v, length, _) in enumerate(moving):
            for o, other, _ in moving[n + 1:]:
                out["cars_in_cars"] += math.hypot(v["x"] - o["x"], v["y"] - o["y"]) < 1.7 and abs(v.get("z", 0) - o.get("z", 0)) < 2


def city(binary, seed, seconds):
    out = Counter()
    c = City(binary, seed)
    places = json.loads((ROOT / "Simulation/Data/maps/town12.json").read_text())["junctions"]
    pick = random.Random(seed)
    c.ask(op="advance", seconds=30000 + 600 * seed)
    for _ in range(4):  # an ordinary day, where most people are
        q = max((pick.choice(places) for _ in range(12)), key=lambda q: len(c.ask(op="entities", x=q["x"], y=q["y"])["people"]))
        watch(c, (q["x"], q["y"]), seconds, out)
    fight = Counter()
    c.ask(op="new", seed=seed, operations=1, profile=2)
    for _ in range(200):  # an operation from its first shot
        e = (c.ask(op="state")["campaign"]["operations"] or [{}])[-1]
        if e.get("stage") in ("assault", "firefight", "fight", "contact") or e.get("shots"):
            watch(c, (e["x"], e["y"]), seconds, fight)
            break
        c.ask(op="advance", seconds=20)
    c.p.stdin.close()
    return {"seed": seed, "advance_ms": round(1000 * c.spent), "city": dict(out), "operation": dict(fight)}


def table(now, before):
    for part in ("city", "operation"):
        sides = [x for x in (before, now) if x]
        total = [sum((Counter(c[part]) for c in side), Counter()) for side in sides]
        print(f"\n{part}: " + " -> ".join(f"{t['person_seconds']} person seconds, {t['vehicle_seconds']} vehicle seconds" for t in total))
        for k in sorted(set().union(*total) - {"person_seconds", "vehicle_seconds"}):
            base = "vehicle_seconds" if k == "cars_in_cars" else "person_seconds"
            print(f"  {k:28}" + " -> ".join(f"{t[k]:7} {100 * t[k] / max(1, t[base]):7.3f}%" for t in total))


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--name", required=True)
    a.add_argument("--binary", type=Path, default=ROOT / "build/metrosim")
    a.add_argument("--before", type=Path)
    a.add_argument("--seeds", type=int, default=6)
    a.add_argument("--seconds", type=int, default=120)
    a.add_argument("--jobs", type=int, default=3)
    o = a.parse_args()
    with ThreadPoolExecutor(o.jobs) as pool:
        cities = list(pool.map(lambda s: city(o.binary, s, o.seconds), range(1, o.seeds + 1)))
    (ROOT / f"Benchmarks/results/navigation-{o.name}.json").write_text(json.dumps(cities, indent=1) + "\n")
    table(cities, json.loads(o.before.read_text()) if o.before else None)
