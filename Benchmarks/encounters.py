#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""How much danger there is to see in cities that nobody touches, for each profile, and what the specialist teams did.

    python3 Benchmarks/encounters.py --name my-change --binary build/metrosim [--before results/other.json]

Violent crimes that are only reported are kept apart from encounters that somebody could watch.
"""
import argparse
import json
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROFILES = ("realism", "action", "high_intensity")
ROWS = ("violent_reports", "crimes_reported", "standoffs", "armed", "indoors", "meetings", "open_clashes", "finished", "discharges", "hits", "gave_up", "response_teams", "treated", "deaths")


def city(binary, seed, profile, days):
    r = subprocess.run([binary, "encounters", "--scenario", ROOT / "Simulation/Data/town12.json", "--seed", str(seed), "--profile", profile, "--days", str(days)], capture_output=True, text=True, check=True)
    return json.loads(r.stdout)


def table(cities, before=()):
    for profile in PROFILES:
        now, old = ([c for c in x if c["profile"] == profile] for x in (cities, before))
        if not now:
            continue
        weeks = [sum(c["days"] for c in x) / 7 for x in (now, old)]
        print(f"\n{profile}, {len(now)} cities, per city and week" + (" (before, after)" if old else ""))
        for k in ROWS:
            print(f"  {k:18}" + (f"{sum(c[k] for c in old) / weeks[1]:9.2f}" if old else "") + f"{sum(c[k] for c in now) / weeks[0]:9.2f}")
        for team in now[0]["teams"]:
            x = [[c["teams"][team] for c in side] for side in (old, now) if side]
            print(f"  {team:20}" + " -> ".join(f"on duty {sum(t['on_duty_share'] for t in s) / len(s):.0%}, asked {sum(t['asked'] for t in s)}, arrived {sum(t['arrived'] for t in s)}, helped {sum(t['helped'] for t in s)}" for s in x))


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--name", required=True)
    a.add_argument("--binary", type=Path, default=ROOT / "build/metrosim")
    a.add_argument("--before", type=Path)
    a.add_argument("--days", type=int, default=20)
    a.add_argument("--seeds", type=int, default=6)
    a.add_argument("--jobs", type=int, default=4)
    o = a.parse_args()
    with ThreadPoolExecutor(o.jobs) as pool:
        cities = list(pool.map(lambda c: city(o.binary, *c, o.days), [(s, p) for p in PROFILES for s in range(1, o.seeds + 1)]))
    (ROOT / f"Benchmarks/results/encounters-{o.name}.json").write_text(json.dumps(cities, indent=1) + "\n")
    table(cities, json.loads(o.before.read_text()) if o.before else ())
