# SPDX-License-Identifier: Apache-2.0
"""Compares leadership personalities from identical starting conditions.

    python Tools/experiments/leadership.py --days 30 90 365 1800 --seeds 6 --out Documentation/experiments/leadership.json

Only the first chief of one agency differs between two runs with the same seed; city, staff, equipment and budget are the same.
There is no player; --cut makes one decision for the Director.
"""
from __future__ import annotations

import argparse
import json
import os
import statistics as st
import subprocess
import tempfile
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "Simulation/Data"
PHILOSOPHIES = ["steward", "expansionist", "community_guardian", "reformer", "traditionalist", "operator"]
EVEN = dict.fromkeys(["operational_competence", "strategic_judgment", "financial_management", "leadership_ability", "crisis_management", "adaptability", "emotional_stability", "communication", "community_relations", "political_awareness"], 0.55) | {"integrity": 0.78, "risk_tolerance": 0.5, "institutional_loyalty": 0.55, "personal_ambition": 0.4}


def subject(style, **changes):
    return {"chief_philosophy": style, "chief_attributes": EVEN | changes}


#: personality -> description of the first chief. The six schools share all abilities, so only the way of thinking differs.
SUBJECTS = {p: subject(p) for p in PHILOSOPHIES} | {
    "poor_leader": subject("traditionalist", leadership_ability=0.15, strategic_judgment=0.15, financial_management=0.15, operational_competence=0.2, emotional_stability=0.2, integrity=0.45, crisis_management=0.2, adaptability=0.15),
    "strong_leader": subject("operator", leadership_ability=0.9, strategic_judgment=0.9, financial_management=0.85, operational_competence=0.85, emotional_stability=0.85, integrity=0.92, crisis_management=0.85, adaptability=0.85),
}

def run(binary, folder, name, seed, days, commands=()):
    args = [str(binary), "metrics", "--scenario", str(folder / f"{name}.json"), "--seed", str(seed), "--days", str(days)]
    if commands:
        file = folder / f"{name}-{seed}-{days}-commands.json"
        file.write_text(json.dumps(commands))
        args += ["--commands", str(file)]
    done = subprocess.run(args, capture_output=True, text=True)
    if done.returncode:
        raise SystemExit(f"{name} seed {seed}: {done.stderr}")
    return json.loads(done.stdout)


def prepare(folder, agency):
    base = json.loads((DATA / "prototype_district.json").read_text())
    (folder / "incident_types.json").write_text((DATA / "incident_types.json").read_text())
    for name, who in SUBJECTS.items():
        s = json.loads(json.dumps(base))
        s["agencies"][agency] |= who
        (folder / f"{name}.json").write_text(json.dumps(s))


def summary(results, agency):
    rows = {}
    for (name, days), runs in results.items():
        a = [r["agencies"][agency] for r in runs]
        plans = Counter()
        for x in a:
            plans.update(x["decisions"])
        total = sum(plans.values()) or 1
        rows[f"{name}@{days}"] = {
            "scores": {k: round(st.mean(x["scores"][k] for x in a), 3) for k in a[0]["scores"]},
            "decisions": {k: round(v / total, 3) for k, v in plans.most_common()},
            "divisions": round(st.mean(len(x["divisions"]) for x in a), 2), "dissolved": round(st.mean(x["dissolved"] for x in a), 2),
            "bought_quality": round(st.mean(x["bought_quality"] for x in a), 3), "bought_cost": round(st.mean(x["bought_cost"] for x in a)),
            "shortage": round(st.mean(x["shortage"] for x in a), 3), "balance": round(st.mean(x["balance"] for x in a)), "training_standard": round(st.mean(x["training_standard"] for x in a), 3),
            "spent": {k: round(st.mean(x["spent"][k] for x in a)) for k in a[0]["spent"]}, "chiefs": round(st.mean(sum(not c["acting"] for c in x["chiefs"]) for x in a), 2),
            "first_chief_stays": round(st.mean(x["chiefs"][0]["to"] == -1 for x in a), 2), "cases_upheld": round(st.mean(x["cases_upheld"] for x in a), 2), "left": round(st.mean(x["left"] for x in a), 1),
            "resolved": round(st.mean(x["resolved"] for x in a), 1), "expired": round(st.mean(x["expired"] for x in a), 1),
        }
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--binary", type=Path, default=ROOT / "build/metrosim")
    ap.add_argument("--days", type=int, nargs="+", default=[30, 90, 365])
    ap.add_argument("--seeds", type=int, default=4)
    ap.add_argument("--agency", type=int, default=0)
    ap.add_argument("--only", nargs="+", choices=list(SUBJECTS), default=list(SUBJECTS))
    ap.add_argument("--jobs", type=int, default=os.cpu_count())
    ap.add_argument("--cut", type=float, help="set the agency's budget share to this value on day 60")
    ap.add_argument("--out", type=Path)
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as t, ThreadPoolExecutor(a.jobs) as pool:
        folder = Path(t)
        prepare(folder, a.agency)
        commands = [{"day": 60, "type": "set_budget_share", "a": a.agency, "x": a.cut}] if a.cut is not None else []
        work = {(n, d): [pool.submit(run, a.binary, folder, n, s, d, commands) for s in range(1, a.seeds + 1)] for d in sorted(a.days, reverse=True) for n in a.only}
        results = {k: [f.result() for f in v] for k, v in work.items()}
    rows = summary(results, a.agency)
    for d in a.days:
        print(f"\n{d} days, {a.seeds} seeds")
        print(f"{'':20}{'conf':>6}{'moral':>6}{'budg':>6}{'train':>6}{'avail':>6}{'outc':>6}{'cond':>6}{'equip':>6}{'stab':>6}{'divs':>6}{'qual':>6}{'maint k':>8}{'equip k':>8}  most frequent decisions")
        for n in a.only:
            r = rows[f"{n}@{d}"]
            s = r["scores"]
            cells = "".join(f"{s[k]:6.2f}" for k in ("public_confidence", "personnel_morale", "budget_utilisation", "training_effectiveness", "operational_availability", "incident_outcomes", "professional_conduct", "equipment_readiness", "organisational_stability"))
            top = ", ".join(f"{k} {v:.0%}" for k, v in list(r["decisions"].items())[:4])
            print(f"{n:20}{cells}{r['divisions']:6.1f}{r['bought_quality']:6.2f}{r['spent']['maintenance'] / 1000:8.0f}{r['spent']['equipment'] / 1000:8.0f}  {top}")
    if a.out:
        a.out.parent.mkdir(parents=True, exist_ok=True)
        a.out.write_text(json.dumps({"days": a.days, "seeds": a.seeds, "agency": a.agency, "budget_cut": a.cut, "results": rows}, indent=1) + "\n")


if __name__ == "__main__":
    main()
