# SPDX-License-Identifier: Apache-2.0
"""What there is to see in Operations Mode: runs campaigns without a view and sums up what `metrosim operations` measured in them.

    python Benchmarks/operations.py --binary build/metrosim --cities 12 --operations 12 --output Benchmarks/results/operations.json
"""
import argparse
import json
import os
import statistics
import subprocess
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).parents[1]
KINDS = ("armed_person", "groups", "planned_arrest")


def campaign(binary, profile, seed, count):
    began = time.perf_counter()
    r = subprocess.run([binary, "operations", "--scenario", ROOT / "Simulation/Data/town12.json", "--seed", str(seed), "--profile", profile, "--count", str(count)], capture_output=True, text=True, check=True)
    return json.loads(r.stdout), time.perf_counter() - began


def summary(ops):
    n, total = len(ops), lambda key: sum(o[key] for o in ops)
    danger = [o["danger"] for o in ops if o["danger"]]
    ends = {}
    for o in ops:
        ends[o["outcome"]] = ends.get(o["outcome"], 0) + 1
    return {"operations": n, "with_danger": round(len(danger) / n, 2), "median_danger_seconds": statistics.median(danger) if danger else 0,
            "median_minutes": round(statistics.median(o["ended"] - o["began"] for o in ops) / 60, 1), "with_shots": round(sum(o["shots"] > 0 for o in ops) / n, 2),
            **{k: round(total(k) / n, 2) for k in ("crews", "specialists", "services")}, **{k: total(k) for k in ("shots", "hits", "detained", "surrendered", "officers_hurt", "others_hurt", "treated", "deaths")},
            "outcomes": dict(sorted(ends.items(), key=lambda e: -e[1]))}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--binary", default=str(ROOT / "build/metrosim"))
    ap.add_argument("--cities", type=int, default=12)
    ap.add_argument("--operations", type=int, default=12)
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument("--output", type=Path)
    a = ap.parse_args()
    out = {"cities": a.cities, "operations_each": a.operations, "profiles": {}}
    for profile in ("realism", "action", "high_intensity"):
        with ThreadPoolExecutor(a.jobs) as pool:
            runs = list(pool.map(lambda s: campaign(a.binary, profile, s, a.operations), range(1, a.cities + 1)))
        ops = [o for r, _ in runs for o in r["operations"] if o["stage"] == "over"]
        out["profiles"][profile] = {"seconds_per_campaign": round(statistics.mean(t for _, t in runs), 2), **{k: summary(x) for k in KINDS if (x := [o for o in ops if o["kind"] == k])}}
        for k in KINDS:
            r = out["profiles"][profile].get(k)
            if r:
                print(f"{profile:15} {k:15} {r['operations']:4} operations, {r['with_danger']:.0%} with danger ({r['median_danger_seconds']} s), {r['with_shots']:.0%} with shots, {r['detained']} detained ({r['surrendered']} without force), {r['officers_hurt']} officers and {r['others_hurt']} others hurt, {r['deaths']} deaths")
    if a.output:
        a.output.write_text(json.dumps(out, indent=1) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
