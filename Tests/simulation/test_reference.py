# SPDX-License-Identifier: Apache-2.0
"""Compares whole-city hashes with stored ones, so that a compiler, platform or refactoring that changes any outcome is noticed.

When you change outcomes on purpose, update the file and say so in the pull request:  python Tests/simulation/test_reference.py
"""
import json
import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).parents[2]
FILE = Path(__file__).with_name("reference_hashes.json")
BINARY = os.environ.get("METROSIM", str(ROOT / "build/metrosim"))
CASES = {f"{scenario} seed {seed} days {days}": (scenario, seed, days) for scenario, seed, days in [("prototype_district", 1, 200), ("prototype_district", 2, 200), ("prototype_district", 3, 200), ("metropolitan_region", 1, 25)]}


def hashes():
    running = {name: subprocess.Popen([BINARY, "run", "--scenario", str(ROOT / f"Simulation/Data/{s}.json"), "--seed", str(seed), "--days", str(days)], stdout=subprocess.PIPE, text=True) for name, (s, seed, days) in CASES.items()}
    return {name: re.search(r"state hash (\w+)", p.communicate()[0])[1] for name, p in running.items()}


def test_cities_match_the_reference():
    assert hashes() == json.loads(FILE.read_text())


if __name__ == "__main__":
    FILE.write_text(json.dumps(hashes(), indent=1) + "\n")
