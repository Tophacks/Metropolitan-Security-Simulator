# SPDX-License-Identifier: Apache-2.0
"""Measure how officers behave and decide, and what each part of the model contributes.

    python Benchmarks/evaluate_officers.py --name my-machine

Every variant runs on the same seeds. Differences are paired by seed and given with a 95% interval, because one city proves
nothing. Timing is not measured here, since the runs share the machine; see run.py for that.
"""
import argparse
import json
import math
import os
import statistics
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VARIANTS = ["", "planning", "learning", "uncertainty", "deliberation"]
SHOWN = ["best_choice_share", "regret", "belief_error", "tension_relief", "help_recall", "help_precision", "consistency_self", "consistency_others", "rule_proportionate_response", "contacts_per_day", "stress", "misconduct", "casualties", "confidence"]
#: two-sided 95% points of Student's t by degrees of freedom
T95 = {1: 12.71, 2: 4.30, 3: 3.18, 4: 2.78, 5: 2.57, 6: 2.45, 7: 2.36, 8: 2.31, 9: 2.26, 11: 2.20, 15: 2.13, 19: 2.09}


def interval(values):
    """Mean and half the width of its 95% interval."""
    n = len(values)
    t = next(v for k, v in sorted(T95.items(), reverse=True) if k <= n - 1)
    return statistics.mean(values), t * statistics.stdev(values) / math.sqrt(n)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--name", required=True)
    ap.add_argument("--binary", default=str(ROOT / "build/metrosim"))
    ap.add_argument("--seeds", type=int, default=8)
    ap.add_argument("--days", type=int, default=180)
    a = ap.parse_args()
    if a.seeds < 2:
        ap.error("needs at least two seeds")

    def run(job):
        without, seed = job
        extra = ["--without", without] if without else []
        r = json.loads(subprocess.run([a.binary, "officers", "--scenario", str(ROOT / "Simulation/Data/prototype_district.json"), "--days", str(a.days), "--seed", str(seed), *extra], capture_output=True, text=True, check=True).stdout)
        r.pop("seconds")
        return r

    jobs = [(v, s) for v in VARIANTS for s in range(1, a.seeds + 1)]
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        results = dict(zip(jobs, pool.map(run, jobs)))
    full = [results["", s] for s in range(1, a.seeds + 1)]
    summary = {k: dict(zip(("mean", "plus_minus"), (round(v, 5) for v in interval([r[k] for r in full])))) for k in full[0]}
    changes = {}
    for v in VARIANTS[1:]:
        pairs = [(results[v, s], results["", s]) for s in range(1, a.seeds + 1)]
        changes[v] = {k: dict(zip(("change", "plus_minus"), (round(x, 5) for x in interval([p[k] - q[k] for p, q in pairs])))) for k in SHOWN}

    print(f"{'':30}{'full model':>20}" + "".join(f"{'no ' + v:>22}" for v in VARIANTS[1:]))
    for k in SHOWN:
        cells = "".join(f"{changes[v][k]['change']:>+12.3g} ±{changes[v][k]['plus_minus']:<6.2g}{'*' if abs(changes[v][k]['change']) > changes[v][k]['plus_minus'] else ' '} " for v in changes)
        print(f"{k:30}{summary[k]['mean']:>11.3g} ±{summary[k]['plus_minus']:<7.2g}{cells}")
    print("* the 95% interval of the change excludes zero")
    out = ROOT / "Benchmarks/results" / f"officers-{a.name}.json"
    out.parent.mkdir(exist_ok=True)
    out.write_text(json.dumps({"scenario": "prototype_district", "days": a.days, "seeds": a.seeds, "full_model": summary, "change_without": changes}, indent=1) + "\n")


if __name__ == "__main__":
    main()
