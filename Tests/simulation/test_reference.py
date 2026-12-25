# SPDX-License-Identifier: Apache-2.0
"""Compares whole-city hashes with stored ones, so that a compiler, platform or refactoring that changes any outcome is noticed.

When you change outcomes on purpose, update the file and say so in the pull request:  python Tests/simulation/test_reference.py

The cases without officers are cities as version 1 saves know them. Those must never change, or old saves stop continuing as they were.
"""
import json
import os
import re
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).parents[2]
FILE = Path(__file__).with_name("reference_hashes.json")
BINARY = os.environ.get("METROSIM", str(ROOT / "build/metrosim"))
CITIES = [("prototype_district", 1, 200), ("prototype_district", 2, 200), ("prototype_district", 3, 200), ("metropolitan_region", 1, 25)]
CASES = {f"{scenario} seed {seed} days {days}{'' if officers == 'off' else ' officers'}": (scenario, seed, days, officers) for officers in ("off", "on") for scenario, seed, days in CITIES}


def run(case):
    scenario, seed, days, officers = case
    out = subprocess.run([BINARY, "run", "--scenario", str(ROOT / f"Simulation/Data/{scenario}.json"), "--seed", str(seed), "--days", str(days), "--officers", officers], stdout=subprocess.PIPE, text=True, check=True).stdout
    return re.search(r"state hash (\w+)", out)[1]


def hashes():
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        return dict(zip(CASES, pool.map(run, CASES.values())))


def test_cities_match_the_reference():
    assert hashes() == json.loads(FILE.read_text())


def test_a_stored_version_1_save_continues_as_it_did(tmp_path):
    """The file and the hash were both made by the last build that knew only version 1."""
    old = Path(__file__).with_name("saves") / "version_1.json"
    run = subprocess.run([BINARY, "run", "--load", str(old), "--days", "20"], capture_output=True, text=True, check=True)
    assert "state hash 1fa0fc7c2fda13ed" in run.stdout
    orders, city = tmp_path / "orders.json", tmp_path / "city.json"
    orders.write_text('[{"day": 3.4, "type": "enable_officers"}]')
    subprocess.run([BINARY, "run", "--load", str(old), "--days", "20", "--commands", str(orders), "--save", str(city)], check=True, capture_output=True)
    assert json.loads(city.read_text())["save_version"] == 2
    assert subprocess.run([BINARY, "replay", "--load", str(city)], capture_output=True).returncode == 0


if __name__ == "__main__":
    FILE.write_text(json.dumps(hashes(), indent=1) + "\n")
