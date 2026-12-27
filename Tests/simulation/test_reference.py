# SPDX-License-Identifier: Apache-2.0
"""Compares whole-city hashes with stored ones, so that a compiler, platform or refactoring that changes any outcome is noticed.

When you change outcomes on purpose, update the file and say so in the pull request:  python Tests/simulation/test_reference.py

Every scenario runs with and without individual officers, and stored saves of older formats are converted and continued.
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
CASES = {f"{scenario} seed {seed} days {days}{'' if officers == 'off' else ' officers'}": ["--scenario", str(ROOT / f"Simulation/Data/{scenario}.json"), "--seed", str(seed), "--days", str(days), "--officers", officers]
         for officers in ("off", "on") for scenario, seed, days in CITIES}
SAVES = Path(__file__).with_name("saves")
CASES |= {f"save {file.stem} days 20": ["--load", str(file), "--days", "20"] for file in sorted(SAVES.glob("*.json"))}


def run(arguments):
    out = subprocess.run([BINARY, "run", *arguments], stdout=subprocess.PIPE, text=True, check=True).stdout
    return re.search(r"state hash (\w+)", out)[1]


def hashes():
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        return dict(zip(CASES, pool.map(run, CASES.values())))


def test_cities_match_the_reference():
    assert hashes() == json.loads(FILE.read_text())


def test_a_stored_version_1_save_is_converted_and_continues(tmp_path):
    """The file was made by the last build that knew only version 1."""
    old = SAVES / "version_1.json"
    orders, city, later = tmp_path / "orders.json", tmp_path / "city.json", tmp_path / "later.json"
    subprocess.run([BINARY, "run", "--load", str(old), "--days", "0", "--save", str(city)], check=True, capture_output=True)
    before, after = json.loads(old.read_text()), json.loads(city.read_text())
    assert (after["save_version"], after["migrated_from"], after["individual_officers"]) == (10, 1, False)
    for kept in ("now", "seed", "log_seq", "recovery_funds"):
        assert after[kept] == before[kept]
    assert all(new.items() >= day.items() for new, day in zip(after["days"], before["days"], strict=True))
    assert [p["name"] for p in after["people"]] == [p["name"] for p in before["people"]]
    orders.write_text('[{"day": 3.4, "type": "enable_officers"}]')
    subprocess.run([BINARY, "run", "--load", str(city), "--days", "20", "--commands", str(orders), "--save", str(later)], check=True, capture_output=True)
    grown = json.loads(later.read_text())
    assert grown["individual_officers"] and len(grown["officers"]) == len(grown["people"])
    # Its past ran under other rules, so an exact replay is refused instead of giving a wrong answer.
    replay = subprocess.run([BINARY, "replay", "--load", str(later)], capture_output=True, text=True)
    assert replay.returncode != 0 and "version 1" in replay.stderr


if __name__ == "__main__":
    FILE.write_text(json.dumps(hashes(), indent=1) + "\n")
