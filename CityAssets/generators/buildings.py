# SPDX-License-Identifier: Apache-2.0
"""Buildings from massing volumes and a small facade kit.

A specification lists volumes (position, size, floors, style). Each facade is divided into bays; at the highest level of detail a bay
is a recessed window with a sill, further away it becomes a flush panel and then a continuous band. Glass keeps its own material role
and stays separate from the wall, so the engine can break windows without touching the structure.
"""
from __future__ import annotations

import math

from ..core.mesh import Asset, Mesh

#: bay width, window width and height as fractions of bay and floor, sill height fraction
STYLES = {
    "punched": dict(bay=3.4, w=0.50, h=0.54, sill=0.26),
    "ribbon": dict(bay=3.2, w=0.95, h=0.50, sill=0.30),
    "curtain": dict(bay=2.6, w=0.94, h=0.86, sill=0.07),
    "narrow": dict(bay=2.4, w=0.36, h=0.70, sill=0.18),
    "slits": dict(bay=4.2, w=0.30, h=0.20, sill=0.62),
    "blank": dict(bay=6.0, w=0.0, h=0.0, sill=0.0),
}


def facade(m, origin, along, length, z0, floors, fh, style, lod, lit, skip_ground=None):
    """One wall. `along` is a unit vector; its left-hand normal points outward. Emits the wall as piers and spandrels around openings."""
    s = STYLES[style]
    ox, oy = origin
    ax, ay = along
    nx, ny = ay, -ax
    depth = 0.22

    def slab(u0, u1, z_low, z_high, back, front, role):
        if u1 - u0 < 1e-3 or z_high - z_low < 1e-3:
            return
        c = [(ox + ax * u + nx * d, oy + ay * u + ny * d) for u, d in ((u0, back), (u1, back), (u1, front), (u0, front))]
        m.prism(c, z_low, z_high, role)

    top = z0 + floors * fh
    if s["w"] == 0:
        slab(0, length, z0, top, -depth, 0, "wall")
        return
    n = max(1, round(length / s["bay"]))
    bay = length / n
    if lod == 2:  # one band of glass per floor
        slab(0, length, z0, top, -depth, 0, "wall")
        step = max(1, floors // 8)
        for f in range(0, floors, step):
            if skip_ground and f == 0:
                continue
            slab(bay * 0.15, length - bay * 0.15, z0 + fh * (f + s["sill"]), z0 + fh * (f + s["sill"] + s["h"]), -0.02, 0.03, "window")
        return
    if lod == 1:
        slab(0, length, z0, top, -depth, 0, "wall")
    first = 1 if skip_ground else 0
    if lod == 0:
        if first:
            slab(0, length, z0, z0 + fh, -depth, 0, "wall")
        # Vertical piers, then the spandrels between them.
        g = bay * (1 - s["w"]) / 2
        zf = z0 + first * fh
        for i in range(n + 1):
            u = i * bay
            slab(max(0, u - g), min(length, u + g), zf, top, -depth, 0, "wall")
    for f in range(first, floors):
        zb, zt = z0 + fh * (f + s["sill"]), z0 + fh * (f + s["sill"] + s["h"])
        if lod == 0:
            for i in range(n):
                u0, u1 = i * bay + bay * (1 - s["w"]) / 2, (i + 1) * bay - bay * (1 - s["w"]) / 2
                slab(u0, u1, z0 + fh * f, zb, -depth, -0.004, "wall")
                slab(u0, u1, zt, z0 + fh * (f + 1), -depth, -0.004, "wall")
                slab(u0, u1, zb, zt, -depth, -depth + 0.05, "window_lit" if lit(f, i) else "window")
                if style in ("punched", "narrow"):
                    slab(u0 - 0.06, u1 + 0.06, zb - 0.09, zb, -0.03, 0.08, "wall_accent")
                    mid = (u0 + u1) / 2
                    slab(mid - 0.03, mid + 0.03, zb, zt, -depth + 0.05, -depth + 0.09, "frame")
                elif style == "curtain":
                    slab(u0 - 0.05, u0 + 0.03, zb, zt, -depth + 0.05, 0.05, "frame")
        else:
            for i in range(n):
                u0, u1 = i * bay + bay * (1 - s["w"]) / 2, (i + 1) * bay - bay * (1 - s["w"]) / 2
                slab(u0, u1, zb, zt, -0.02, 0.025, "window_lit" if lit(f, i) else "window")


def volume(m, v, lod, seed):
    x, y, w, d = v["x"], v["y"], v["w"], v["d"]
    z0, floors, fh = v.get("z", 0.0), v["floors"], v.get("floor_height", 3.5)
    top = z0 + floors * fh
    style = v.get("style", "punched")
    c = [(x - w / 2, y - d / 2), (x + w / 2, y - d / 2), (x + w / 2, y + d / 2), (x - w / 2, y + d / 2)]
    core = 0.20  # opaque core just behind the glass
    m.box((x, y, (z0 + top) / 2), (w - 2 * core, d - 2 * core, top - z0), "metal_dark")
    styles = v.get("styles", {})
    for i, side in enumerate(("south", "east", "north", "west")):
        a, b = c[i], c[(i + 1) % 4]
        ln = math.dist(a, b)
        along = ((b[0] - a[0]) / ln, (b[1] - a[1]) / ln)

        def lit(f, k, i=i):
            q = seed * 73856093 ^ i * 19349663 ^ f * 83492791 ^ k * 49979687
            for shift in (15, 13, 16):  # integer mixing, so lit rooms do not line up
                q = (q ^ q >> shift) * 0x45D9F3B & 0xFFFFFFFF
            return q / 2**32 < v.get("lit", 0.10)

        facade(m, a, along, ln, z0, floors, fh, styles.get(side, style), lod, lit, skip_ground=side in v.get("open_ground", []))
    if v.get("roof") == "gable":
        h = v.get("roof_height", d * 0.32)
        e = 0.45
        m.loft([[(x - w / 2 - e, y - d / 2 - e, top), (x - w / 2 - e, y + d / 2 + e, top), (x - w / 2 - e, y, top + h)], [(x + w / 2 + e, y - d / 2 - e, top), (x + w / 2 + e, y + d / 2 + e, top), (x + w / 2 + e, y, top + h)]], "roof", smooth=False)
    elif v.get("roof") == "vault":
        n = (20, 10, 5)[lod]
        h, e = v.get("roof_height", 5.0), 1.6
        arc = [(y - (d / 2 + e) * math.cos(math.pi * k / n), top + h * math.sin(math.pi * k / n)) for k in range(n + 1)]
        m.loft([[(xx, py, pz) for py, pz in arc] for xx in (x - w / 2 - e, x + w / 2 + e)], "roof", smooth=False)
        if lod == 0:
            for k in range(1, 12):
                xx = x - w / 2 + w * k / 12
                for q in range(n):
                    m.beam((xx, arc[q][0], arc[q][1] + 0.05), (xx, arc[q + 1][0], arc[q + 1][1] + 0.05), 0.18, "metal")
    else:
        m.box((x, y, top + 0.10), (w - 0.1, d - 0.1, 0.20), "roof")
        t, ph = 0.28, v.get("parapet", 0.9)
        for sy in (1, -1):
            m.box((x, y + sy * (d / 2 - t / 2), top + ph / 2), (w, t, ph), "wall_accent")
        for sx in (1, -1):
            m.box((x + sx * (w / 2 - t / 2), y, top + ph / 2), (t, d - 2 * t, ph), "wall_accent")
        if lod < 2 and v.get("plant", True) and w > 9 and d > 9:
            k = (seed * 7) % 3
            m.box((x - w * 0.18, y + d * (0.12 - 0.1 * k), top + 1.25), (w * 0.30, d * 0.26, 2.1), "metal", 0.05)
            m.box((x + w * 0.22, y - d * 0.10, top + 0.85), (w * 0.12, d * 0.14, 1.3), "metal_dark", 0.05)
            for i in range(3 if lod == 0 else 0):
                m.cylinder((x + w * (0.12 + 0.07 * i), y + d * 0.24, top + 0.2), (x + w * (0.12 + 0.07 * i), y + d * 0.24, top + 1.3), 0.35, "metal", 14)
    return top


def feature(m, f, lod):
    """Entrances, garage doors, canopies, signs, towers and other identifying elements."""
    k, x, y, z = f["type"], f.get("x", 0), f.get("y", 0), f.get("z", 0)
    w, d, h = f.get("w", 4), f.get("d", 2), f.get("h", 3)
    if k == "canopy":
        m.box((x, y - d / 2, z + h), (w, d, 0.28), f.get("role", "wall_accent"), 0.05)
        for s in (1, -1):
            m.cylinder((x + s * (w / 2 - 0.3), y - d + 0.3, z), (x + s * (w / 2 - 0.3), y - d + 0.3, z + h), 0.14, "metal", 10)
    elif k == "entrance":
        m.box((x, y - 0.06, z + h / 2), (w, 0.20, h), "frame")
        n = max(2, round(w / 1.3))
        for i in range(n):
            m.box((x - w / 2 + w * (i + 0.5) / n, y - 0.15, z + h / 2), (w / n - 0.12, 0.08, h - 0.2), "window_lit")
    elif k == "bay_doors":
        n = f["count"]
        for i in range(n):
            px = x - w / 2 + w * (i + 0.5) / n
            bw = w / n - 0.7
            m.box((px, y - 0.05, z + h / 2), (bw + 0.3, 0.14, h + 0.15), "frame")
            m.box((px, y - 0.12, z + h / 2 - 0.05), (bw, 0.10, h - 0.1), f.get("role", "stripe"))
            for q in range(4 if lod == 0 else 0):
                m.box((px, y - 0.18, z + h * (0.2 + 0.2 * q)), (bw, 0.03, 0.05), "frame")
            if lod < 2:
                m.box((px, y - 0.16, z + h * 0.70), (bw * 0.85, 0.08, h * 0.13), "window")
    elif k == "sign":  # blank illuminated panel; the engine adds localised text
        m.box((x, y - 0.12, z), (w, 0.22, h), "sign", 0.04)
    elif k == "steps":
        for i in range(f.get("count", 4)):
            depth = 0.70 * (f.get("count", 4) - i)
            m.box((x, y - depth / 2, z + 0.16 * (i + 0.5)), (w, depth, 0.16), "concrete")
    elif k == "columns":
        n = f["count"]
        for i in range(n):
            px = x - w / 2 + w * i / (n - 1)
            m.box((px, y, z + 0.15), (1.1, 1.1, 0.3), "wall")
            m.cylinder((px, y, z + 0.3), (px, y, z + h - 0.35), 0.42, "wall", (18, 10, 6)[lod], radius_b=0.36)
            m.box((px, y, z + h - 0.18), (1.05, 1.05, 0.35), "wall")
    elif k == "pediment":
        m.box((x, y, z + 0.45), (w, d, 0.9), "wall_accent")
        m.loft([[(x - w / 2, yy, z + 0.9), (x + w / 2, yy, z + 0.9), (x, yy, z + 0.9 + h)] for yy in (y - d / 2, y + d / 2)], "wall", smooth=False)
    elif k == "dome":
        n, seg = (10, 6, 3)[lod], (28, 16, 8)[lod]
        m.cylinder((x, y, z), (x, y, z + h), w * 0.52, "wall", seg)
        rings = []
        for i in range(n):
            t = math.pi / 2 * i / n
            rings.append([(x + w / 2 * math.cos(t) * math.cos(2 * math.pi * q / seg), y + w / 2 * math.cos(t) * math.sin(2 * math.pi * q / seg), z + h + w * 0.52 * math.sin(t)) for q in range(seg)])
        m.loft(rings, "roof")
        m.cylinder((x, y, z + h + w * 0.49), (x, y, z + h + w * 0.49 + 2.2), 0.55, "wall", 10)
    elif k == "tower":
        m.box((x, y, z + h / 2), (w, d, h), "wall", 0.1)
        m.box((x, y, z + h + 1.4), (w * 1.45, d * 1.45, 2.8), "window", 0.35 if lod == 0 else 0, taper=(1.12, 1.12))
        m.box((x, y, z + h + 3.0), (w * 1.75, d * 1.75, 0.35), "roof", 0.08)
        m.cylinder((x, y, z + h + 3.1), (x, y, z + h + 6.5), 0.09, "metal", 8, radius_b=0.03)
    elif k == "mast":
        m.cylinder((x, y, z), (x, y, z + h), 0.16, "metal", 10, radius_b=0.05)
        for i in range(3):
            m.box((x, y, z + h * (0.55 + 0.15 * i)), (1.5 - 0.35 * i, 0.08, 0.08), "metal")
        if f.get("dish"):
            m.cylinder((x + 0.3, y - 0.2, z + h * 0.4), (x + 0.75, y - 0.55, z + h * 0.4 + 0.2), 0.12, "sign", 16, radius_b=0.85)
    elif k == "helipad":
        m.cylinder((x, y, z), (x, y, z + 0.5), w / 2, "ground", (32, 16, 10)[lod], smooth=False)
        m.cylinder((x, y, z + 0.5), (x, y, z + 0.52), w / 2 - 0.6, "stripe", (32, 16, 10)[lod], smooth=False)
        m.cylinder((x, y, z + 0.52), (x, y, z + 0.535), w / 2 - 1.1, "ground", (32, 16, 10)[lod], smooth=False)
        for s in (1, -1):
            m.box((x + s * w * 0.13, y, z + 0.55), (0.6, w * 0.46, 0.03), "marking")
        m.box((x, y, z + 0.55), (w * 0.26, 0.6, 0.032), "marking")
    elif k == "wall_ring":
        for sx, sy, lx, ly in ((0, -1, w, 0.5), (0, 1, w, 0.5), (-1, 0, 0.5, d), (1, 0, 0.5, d)):
            m.box((x + sx * w / 2, y + sy * d / 2, z + h / 2), (lx + 0.5, ly, h) if ly == 0.5 else (lx, ly - 0.5, h), "wall")
            m.box((x + sx * w / 2, y + sy * d / 2, z + h + 0.1), (lx + 0.8, 0.8, 0.2) if ly == 0.5 else (0.8, ly - 0.8, 0.2), "wall_accent")
    elif k == "pier":
        m.box((x, y, z + 0.25), (w, d, 0.4), "timber")
        for i in range(int(w // 5) + 1):
            for s in (1, -1):
                px = x - w / 2 + 0.4 + i * (w - 0.8) / max(1, int(w // 5))
                m.cylinder((px, y + s * (d / 2 - 0.3), z - 3.0), (px, y + s * (d / 2 - 0.3), z + 1.0), 0.2, "timber", 8)
    elif k == "plinth":
        m.box((x, y, z + h / 2), (w, d, h), f.get("role", "ground"))
    elif k == "fins":
        for i in range(f["count"]):
            px = x - w / 2 + w * i / (f["count"] - 1)
            m.box((px, y - d / 2, z + h / 2), (0.22, d, h), f.get("role", "wall_accent"))
    elif k == "awning":
        m.loft([[(xx, y, z + h), (xx, y, z + h - 0.12), (xx, y - d, z + h - 0.75), (xx, y - d, z + h - 0.63)] for xx in (x - w / 2, x + w / 2)], "stripe", smooth=False)
    elif k == "flag":
        m.cylinder((x, y, z), (x, y, z + h), 0.07, "metal", 8, radius_b=0.04)
        m.box((x + 0.95, y, z + h - 0.7), (1.8, 0.03, 1.1), "stripe")
    elif k == "jet_bridge":
        m.box((x, y - d / 2, z + h), (w, d, 2.6), "wall_accent", 0.1)
        m.box((x, y - d / 2, z + h + 0.2), (w + 0.06, d * 0.9, 0.9), "window")
        m.cylinder((x, y - d * 0.85, 0), (x, y - d * 0.85, z + h - 1.2), 0.35, "metal", 12)
    else:
        raise ValueError(f"unknown feature '{k}'")


def building(spec, lod):
    m = Mesh("structure")
    a = Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {})))
    top = 0.0
    for i, v in enumerate(spec["volumes"]):
        top = max(top, volume(m, v, lod, len(spec["id"]) + i * 5))
    for f in spec.get("features", []):
        if f.get("max_lod", 2) >= lod:
            feature(m, f, lod)
    front = min(v["y"] - v["d"] / 2 for v in spec["volumes"])
    a.sockets.update(entrance=(spec["volumes"][0]["x"], front - 1.5, 0), roof=(spec["volumes"][0]["x"], spec["volumes"][0]["y"], top))
    return a


GENERATORS = {"building": building}
