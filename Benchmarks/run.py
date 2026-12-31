# SPDX-License-Identifier: Apache-2.0
"""Measure the simulation core on this machine and write Benchmarks/results/<name>.json.

    python Benchmarks/run.py --name my-machine

Each case runs several times, one at a time; the median is reported with the spread. No figure is estimated.
"""
import argparse
import json
import os
import platform
import statistics
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CASES = [("prototype, 500 civilians", "prototype_district", 500, 60), ("prototype, 2000 civilians", "prototype_district", 2000, 20), ("prototype, 8000 civilians", "prototype_district", 8000, 5),
         ("region, 3000 civilians", "metropolitan_region", 3000, 10), ("region, 12000 civilians", "metropolitan_region", 12000, 3),
         *((f"town12, {p.replace('_', ' ')}", "town12", 3000, 5, "--profile", p) for p in ("realism", "action", "high_intensity"))]


def cpu():
    try:
        return next(line.split(":", 1)[1].strip() for line in open("/proc/cpuinfo") if line.startswith("model name"))
    except (OSError, StopIteration):
        return platform.processor()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--name", required=True)
    ap.add_argument("--binary", default=str(ROOT / "build/metrosim"))
    ap.add_argument("--repeat", type=int, default=3)
    ap.add_argument("--officers", choices=("on", "off"), default="on", help="off measures the rules of version 1 cities")
    a = ap.parse_args()
    rows = []
    for label, scenario, civilians, days, *more in CASES:
        runs = [json.loads(subprocess.run([a.binary, "bench", "--scenario", str(ROOT / f"Simulation/Data/{scenario}.json"), "--seed", "1", "--civilians", str(civilians), "--days", str(days), "--officers", a.officers, *more], capture_output=True, text=True, check=True).stdout) for _ in range(a.repeat)]
        t = [r["seconds"] for r in runs]
        row = {**sorted(runs, key=lambda r: r["seconds"])[len(runs) // 2], "case": label, "seconds": statistics.median(t), "seconds_min": min(t), "seconds_max": max(t)}
        rows.append(row)
        print(f"{label:28}{row['seconds'] / days * 1000:9.1f} ms per simulated day{row['times_real_time']:12,.0f}x real time{row['peak_mib']:8.0f} MiB peak")
    out = ROOT / "Benchmarks/results" / f"{a.name}.json"
    out.parent.mkdir(exist_ok=True)
    out.write_text(json.dumps({"cpu": cpu(), "cores": os.cpu_count(), "system": platform.system(), "threads_used": 1, "repeats": a.repeat, "cases": rows}, indent=1) + "\n")


if __name__ == "__main__":
    main()
