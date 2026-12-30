# SPDX-License-Identifier: Apache-2.0
"""Automatic checks every generated asset must pass. Returns problems as text so that tests, CI and people see the same thing."""
from __future__ import annotations

from collections import Counter

import numpy as np

from .core.materials import FINISHES, finish_for

#: triangle budget per category at LOD0, LOD1, LOD2
BUDGETS = {"vehicle": (12000, 5500, 2400), "vessel": (12000, 5500, 2400), "aircraft": (12000, 5500, 2400), "character": (90000, 34000, 8000), "building": (45000, 12000, 1800), "infrastructure": (4000, 1800, 900), "equipment": (2600, 1100, 420), "fracture": (1200, 600, 300), "tool": (1500, 600, 120)}
#: plausible largest dimension in metres
SIZES = {"vehicle": (3, 15), "vessel": (6, 60), "aircraft": (8, 20), "character": (1.4, 2.1), "building": (8, 130), "infrastructure": (1, 200), "equipment": (0.04, 1.25), "fracture": (1, 6), "tool": (0.1, 1.2)}


#: blend shapes every face carries, by level of detail
SHAPES = {0: ("jawOpen", "eyeBlinkLeft", "eyeBlinkRight", "mouthSmileLeft", "mouthSmileRight", "browInnerUp", "browDownLeft", "browDownRight", "mouthFrownLeft", "mouthFrownRight", "mouthPucker", "mouthFunnel", "cheekPuff", "eyeLookUpLeft", "eyeLookInRight"),
          1: ("jawOpen", "eyeBlinkLeft", "eyeBlinkRight", "mouthSmileLeft", "mouthSmileRight", "browInnerUp", "mouthPucker", "mouthFunnel"), 2: ()}


def _people(asset):
    """Blend shapes that are missing, broken or tear the face, and faces that have collapsed to nothing."""
    out = []
    say = lambda text: out.append(f"{asset.id} LOD{asset.lod}: {text}")
    head = next(p for p in asset.parts if p.name == "head")
    for name in SHAPES[asset.lod]:
        if name not in head.morphs:
            say(f"blend shape {name} is missing")
    for part in asset.parts:
        for name, d in part.morphs.items():
            if d.shape != (len(part.verts), 3) or not np.isfinite(d).all():
                say(f"blend shape {name} of {part.name} does not fit the mesh")
            elif np.abs(d).max() > 0.05:
                say(f"blend shape {name} of {part.name} moves a vertex {np.abs(d).max() * 1000:.0f} mm")
        if part.uvs and (len(part.uvs) != len(part.faces) or any(uv and len(uv) != len(f) for uv, f in zip(part.uvs, part.faces))):
            say(f"{part.name} has texture coordinates that do not match its faces")
    return out


def check(spec, asset):
    out = []
    say = lambda text: out.append(f"{asset.id} LOD{asset.lod}: {text}")
    for part in asset.parts:
        v = np.array(part.verts)
        if not np.isfinite(v).all():
            say(f"{part.name} has non-finite coordinates")
            continue
        edges = Counter()
        for f in part.faces:
            if len(set(f)) != len(f):
                say(f"{part.name} has a face that repeats a vertex")
            for a, b in zip(f, f[1:] + f[:1]):
                edges[(a, b)] += 1
        flipped = sum(1 for n in edges.values() if n > 1)
        if flipped:
            say(f"{part.name} has {flipped} edges with inconsistent winding or more than two faces")
        if not part.sheet and part.signed_volume() <= 0:
            say(f"{part.name} is inside out")
        for role in set(part.roles):
            try:
                if finish_for(role, asset.livery) not in FINISHES:
                    say(f"role '{role}' maps to an unknown finish")
            except KeyError:
                say(f"role '{role}' has no finish")
        if asset.skeleton:
            if len(part.bones) != len(part.verts):
                say(f"{part.name} has {len(part.verts) - len(part.bones)} vertices without weights")
            for w in part.bones:
                if abs(sum(x for _, x in w) - 1) > 1e-3 or len(w) > 4 or any(n not in asset.skeleton.parent for n, _ in w):
                    say(f"{part.name} has bad weights {w}")
                    break
    if asset.skeleton:
        out += _people(asset)
    triangles, budget = asset.triangles(), BUDGETS[spec["category"]][asset.lod]
    if triangles > budget:
        say(f"{triangles} triangles exceed the budget of {budget}")
    lo, hi = asset.bounds()
    size, (small, large) = float((hi - lo).max()), SIZES[spec["category"]]
    if not small <= size <= large:
        say(f"largest dimension {size:.2f} m is outside {small} to {large} m")
    if spec["category"] in ("vehicle", "character", "aircraft") and abs(lo[2]) > 0.03:
        say(f"does not stand on the ground (lowest point {lo[2]:.3f} m)")
    g = spec.get("geometry", {})
    if spec["category"] == "fracture":  # the pieces must fill the panel, or an intact wall would show gaps
        whole, sum_of_pieces = g["width"] * g["height"] * g["thickness"], sum(p.signed_volume() for p in asset.parts)
        if abs(sum_of_pieces - whole) > 1e-3 * whole:
            say(f"pieces fill {sum_of_pieces / whole:.1%} of the panel")
        if not 4 <= len(asset.parts) <= 40:
            say(f"{len(asset.parts)} pieces are outside 4 to 40")
    if spec["category"] == "vehicle":
        for axis, key, slack in ((0, "length", 0.35), (1, "width", 0.40), (2, "height", 0.80)):
            got = float(hi[axis] - lo[axis])
            if not g[key] - 0.1 <= got <= g[key] + slack + 0.10 * g[key]:
                say(f"{key} is {got:.2f} m, specified {g[key]:.2f} m")
    return out
