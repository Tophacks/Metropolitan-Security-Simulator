#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Counts real exchanges of fire in Operations Mode, apart from encounters that were only dangerous.

A firefight is one in which people of at least two sides shoot at each other: six shots or more, two or more of them at somebody
who has fired as well. A sustained one lasts thirty seconds or longer with four or more shooters. Everything is taken from the
shots on record, not from what an operation was meant to be.

    python3 Benchmarks/firefights.py build/metrosim --seeds 10 --output Benchmarks/results/firefights.json
"""

import argparse
import collections
import json
import statistics
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROFILES = ("realism", "action", "high_intensity")


def play(binary, scenario, profile, seed, count):
    command = [binary, "operations", "--scenario", scenario, "--seed", str(seed), "--profile", profile, "--count", str(count)]
    return json.loads(subprocess.run(command, capture_output=True, text=True, check=True).stdout)


def summary(rows):
    fights = [x for _, x in rows if x["fight"]]
    people = sum(o["others_hurt"] + o["detained"] + o["officers_hurt"] for o, _ in rows)
    middle = lambda key: statistics.median(x[key] for x in fights) if fights else None
    share = lambda test: round(sum(map(test, rows)) / len(rows), 3)
    return {
        "operations": len(rows),
        "dangerous": share(lambda r: r[0]["danger"] > 0),
        "firefight": share(lambda r: r[1]["fight"]),
        "sustained_firefight": share(lambda r: r[1]["sustained"]),
        "seconds_until_first_shot": middle("until"),
        "seconds_of_fire": middle("lasted"),
        "participants": middle("part"),
        "specialists_present": share(lambda r: r[0]["specialists"] > 0),
        "ended_without_a_shot": share(lambda r: r[0]["shots"] == 0),
        "somebody_surrendered": share(lambda r: r[0]["surrendered"] > 0),
        "surrendered": sum(o["surrendered"] for o, _ in rows),
        "hurt_or_detained": people,
        "outcomes": dict(collections.Counter(o["outcome"] for o, _ in rows).most_common()),
    }


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("binary")
    a.add_argument("--scenario", default=str(ROOT / "Simulation/Data/town12.json"))
    a.add_argument("--seeds", type=int, default=4)
    a.add_argument("--count", type=int, default=10, help="operations for each seed")
    a.add_argument("--output")
    a = a.parse_args()
    jobs = [(p, s) for p in PROFILES for s in range(1, a.seeds + 1)]
    with ThreadPoolExecutor(3) as pool:
        played = list(pool.map(lambda j: play(a.binary, a.scenario, *j, a.count), jobs))
    result = {"seeds": a.seeds, "operations_each": a.count, "profiles": {}}
    for profile in PROFILES:
        rows = []
        for (p, _), data in zip(jobs, played):
            if p == profile:
                rows += [(o, x) for o, x in zip(data["operations"], data["exchanges"]) if o["stage"] == "over"]
        kinds = sorted({o["kind"] for o, _ in rows})
        by = {k: summary([r for r in rows if r[0]["kind"] == k]) for k in kinds}
        result["profiles"][profile] = {"all": summary(rows), "by_kind": by}
        for name, s in [("all", result["profiles"][profile]["all"]), *by.items()]:
            print(f"{profile:15}{name:15}{s['operations']:4}  danger {s['dangerous']:.0%}  firefight {s['firefight']:.0%}"
                  f"  sustained {s['sustained_firefight']:.0%}  first shot {s['seconds_until_first_shot']} s  fire"
                  f" {s['seconds_of_fire']} s  people {s['participants']}  specialists {s['specialists_present']:.0%}"
                  f"  surrender {s['somebody_surrendered']:.0%}")
    if a.output:
        Path(a.output).write_text(json.dumps(result, indent=1) + "\n")


if __name__ == "__main__":
    main()
