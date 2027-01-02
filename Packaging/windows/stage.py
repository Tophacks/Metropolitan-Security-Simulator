# SPDX-License-Identifier: Apache-2.0
"""Collects the files of the Windows desktop preview into one folder that runs in place.

    python Packaging/windows/stage.py --binary build/Release/metrosim.exe --python python-embed --out dist/preview

Paths inside the folder match the repository, so the command centre finds everything as it does for developers.
"""
import argparse
import shutil
import subprocess
from pathlib import Path

from branding import build_branding

ROOT = Path(__file__).resolve().parents[2]
FILES = ["LICENSE", "THIRD_PARTY_NOTICES.md", "README.md", "CityAssets/registry.json"]
FOLDERS = ["Licenses", "Simulation/Data", "Tools/command_centre", "CityAssets/Exports", "CityAssets/Town12"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--binary", type=Path, required=True)
    ap.add_argument("--python", type=Path, required=True, help="unpacked embeddable Python")
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    if a.out.exists():
        raise SystemExit(f"{a.out} exists already")
    for name in FILES:
        (a.out / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / name, a.out / name)
    for name in FOLDERS:
        shutil.copytree(ROOT / name, a.out / name, ignore=shutil.ignore_patterns("__pycache__"))
    shutil.copytree(a.python, a.out / "runtime")
    (a.out / "build").mkdir()
    shutil.copy2(a.binary, a.out / "build" / a.binary.name)
    build_branding(a.out / "branding")
    commit = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True, check=True).stdout
    (a.out / "COMMIT.txt").write_text(commit)
    files = [p for p in a.out.rglob("*") if p.is_file()]
    print(f"{len(files)} files, {sum(p.stat().st_size for p in files) / 1e6:.0f} MB in {a.out}")


if __name__ == "__main__":
    main()
