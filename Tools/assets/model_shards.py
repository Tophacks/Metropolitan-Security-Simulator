# SPDX-License-Identifier: Apache-2.0
"""Deterministic balanced model-export shards using registry triangle counts."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import sys


def partition(entries, count):
    if not 1 <= count <= len(entries):
        raise ValueError("invalid number of shards")
    groups = [[] for _ in range(count)]
    weights = [0] * count
    # Character rig/animation/texture work is heavier than geometry alone.
    weighted = [(sum(l["triangles"] for l in e["lods"]) + (150000 if e.get("bones") else 10000), e["id"])
                for e in entries]
    if len({i for _, i in weighted}) != len(entries):
        raise ValueError("duplicate model IDs")
    for weight, asset in sorted(weighted, key=lambda x: (-x[0], x[1])):
        shard = min(range(count), key=lambda i: (weights[i], i))
        groups[shard].append(asset)
        weights[shard] += weight
    return groups


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--count", type=int, default=8)
    p.add_argument("--shard", type=int, required=True)
    p.add_argument("--jobs", type=int, default=2)
    a = p.parse_args()
    registry = json.loads(Path("CityAssets/registry.json").read_text())
    groups = partition(registry, a.count)
    if not 0 <= a.shard < len(groups):
        p.error("invalid shard")
    ids = groups[a.shard]
    print(f"Shard {a.shard}: {len(ids)} assets: {', '.join(ids)}", flush=True)
    return subprocess.call([sys.executable, "-m", "CityAssets", "build", *ids, "--jobs", str(a.jobs), "--original"])


if __name__ == "__main__":
    raise SystemExit(main())
