# SPDX-License-Identifier: Apache-2.0
"""Loads specifications and turns them into assets."""
from __future__ import annotations

import copy
import json
from pathlib import Path

from .generators import buildings, characters, craft, destruction, equipment, infrastructure, tools, vehicles

ROOT = Path(__file__).parent
SPECIFICATIONS = ROOT / "Specifications"
LODS = 3
GENERATORS = {**vehicles.GENERATORS, **craft.GENERATORS, **buildings.GENERATORS, **infrastructure.GENERATORS, **destruction.GENERATORS, **characters.GENERATORS, **equipment.GENERATORS, **tools.GENERATORS}


def merge(base, over):
    out = copy.deepcopy(base)
    for k, v in over.items():
        out[k] = merge(out[k], v) if isinstance(v, dict) and isinstance(out.get(k), dict) else copy.deepcopy(v)
    return out


def specifications():
    """All specifications by id, with their bases resolved."""
    out = {}
    for path in sorted(SPECIFICATIONS.glob("*.json")):
        doc = json.loads(path.read_text())
        for raw in doc.get("assets", []):
            spec = {}
            for base in [raw["base"]] if isinstance(raw.get("base"), str) else raw.get("base", []):  # later bases win
                spec = merge(spec, doc["bases"][base])
            spec = merge(spec, raw)
            if spec["id"] in out:
                raise ValueError(f"duplicate asset id '{spec['id']}'")
            spec["source"] = path.name
            out[spec["id"]] = spec
    return out


def bindings():
    return json.loads((SPECIFICATIONS / "bindings.json").read_text())


def generate(spec, lod=0):
    asset = GENERATORS[spec["generator"]](spec, lod)
    asset.parts = [p.cleaned() for p in asset.parts if p.faces]
    return asset
