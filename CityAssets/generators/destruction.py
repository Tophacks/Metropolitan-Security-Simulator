# SPDX-License-Identifier: Apache-2.0
"""Pre-fractured panels and breakable street furniture.

A panel is divided once, here, into closed convex pieces that fill it exactly, one mesh part per piece. Engines hide, move or drop the
pieces they need, so nothing is ever cut while the simulation runs. Panels stand on z = 0 with their face at x = 0 toward +X and are
centred on y; a slab lies with its surface at z = 0.
"""
from __future__ import annotations

import math

from ..core.mesh import Asset, Mesh
from .infrastructure import new


def noise(i, k):
    """Repeatable 0..1 number without any library's random state."""
    x = (i * 0x9E3779B1 + k * 0x85EBCA77 + 0x2545F491) & 0xFFFFFFFF
    x = ((x ^ (x >> 15)) * 0x2C1B3C6D) & 0xFFFFFFFF
    x = ((x ^ (x >> 12)) * 0x297A2D39) & 0xFFFFFFFF
    return (x ^ (x >> 15)) / 2 ** 32


def clip(polygon, nx, ny, limit):
    """The part of a convex polygon where nx * x + ny * y <= limit."""
    out = []
    for (ax, ay), (bx, by) in zip(polygon, polygon[1:] + polygon[:1]):
        da, db = nx * ax + ny * ay - limit, nx * bx + ny * by - limit
        if da <= 0:
            out.append((ax, ay))
        if (da < 0 < db) or (db < 0 < da):
            t = da / (da - db)
            out.append((ax + (bx - ax) * t, ay + (by - ay) * t))
    return out


def cells(points, w, h):
    """Voronoi cells of the points inside a w x h rectangle centred on x = 0 and standing on y = 0."""
    out = []
    for i, (px, py) in enumerate(points):
        poly = [(-w / 2, 0.0), (w / 2, 0.0), (w / 2, h), (-w / 2, h)]
        for k, (qx, qy) in enumerate(points):
            if k != i:
                poly = clip(poly, qx - px, qy - py, (qx * qx + qy * qy - px * px - py * py) / 2)
        out.append(poly)
    return out


def scatter(pattern, columns, rows, w, h):
    """Seed points. The pattern decides how a material breaks."""
    if pattern == "radial":  # glass: shards point at the spot that was struck
        out, spokes = [], columns
        for ring in range(rows):
            r = (ring + 0.45) / rows * math.hypot(w, h) * 0.5
            for s in range(spokes):
                a = 2 * math.pi * (s + 0.5 * (ring % 2) + 0.5 * noise(ring * 31 + s, 1)) / spokes
                x, y = r * math.cos(a), h * 0.5 + r * math.sin(a)
                if abs(x) < w / 2 * 0.98 and 0.01 * h < y < 0.99 * h:
                    out.append((x, y))
        return out
    jitter = {"blocks": (0.55, 0.40), "chunks": (0.80, 0.80), "splinters": (0.70, 0.95), "sheets": (0.35, 0.35)}[pattern]
    out = []
    for r in range(rows):
        for c in range(columns):
            i = r * 97 + c
            shift = 0.25 * (1 if r % 2 else -1) if pattern == "blocks" else 0  # masonry breaks along its bond
            u = (c + 0.5 + shift + jitter[0] * (noise(i, 1) - 0.5)) / columns
            v = (r + 0.5 + jitter[1] * (noise(i, 2) - 0.5)) / rows
            out.append((w * (min(0.98, max(0.02, u)) - 0.5), h * v))
    return out


def panel(spec, lod):
    g = spec["geometry"]
    w, h, t = g["width"], g["height"], g["thickness"]
    columns, rows = g["pieces"][lod]
    a = Asset(spec["id"], lod, [], livery=dict(spec.get("livery", {})))
    for i, poly in enumerate(cells(scatter(g["pattern"], columns, rows, w, h), w, h)):
        m = Mesh(f"piece_{i:02d}")
        n = len(poly)
        # Inner side first, so that _stack's winding faces outward along +X (a panel) or +Z (a slab).
        if g.get("lies"):
            m._stack([(x, y - h / 2, z) for z in (-t, 0.0) for x, y in poly], n, 2, "core", False)
        else:
            m._stack([(x, y, z) for x in (-t, 0.0) for y, z in poly], n, 2, "core", False)
        m.roles[1] = "face"
        a.parts.append(m)
    a.sockets["face"] = (0, 0, 0) if g.get("lies") else (0, 0, h / 2)
    return a


def bench(spec, lod):
    m, a = new(spec, lod)
    L = spec["geometry"]["length"]
    for s in (1, -1):
        m.box((0, s * L * 0.38, 0.21), (0.46, 0.07, 0.42), "metal_dark", 0.015 if lod == 0 else 0)
        m.beam((-0.20, s * L * 0.38, 0.40), (-0.33, s * L * 0.38, 0.86), 0.06, "metal_dark")
    for i in range((5, 3, 2)[lod]):
        n = (5, 3, 2)[lod]
        m.box((-0.17 + 0.40 * i / (n - 1), 0, 0.445), (0.36 / n, L, 0.045), "timber")
    for z in (0.60, 0.76):
        m.box((-0.27 - (z - 0.6) * 0.28, 0, z), (0.04, L, 0.11), "timber")
    return a


def bench_broken(spec, lod):
    m, a = new(spec, lod)
    L = spec["geometry"]["length"]
    m.box((0, L * 0.38, 0.21), (0.46, 0.07, 0.42), "metal_dark", 0.015 if lod == 0 else 0)
    m.beam((-0.20, L * 0.38, 0.40), (-0.33, L * 0.38, 0.86), 0.06, "metal_dark")
    m.beam((0.18, -L * 0.40, 0.04), (0.55, -L * 0.30, 0.06), 0.07, "metal_dark", 0.40 if lod < 2 else 0.2)
    for i in range((5, 3, 2)[lod]):  # planks snapped at mid-span: one half hangs, the other lies on the ground
        x = -0.17 + 0.40 * i / max(1, (5, 3, 2)[lod] - 1)
        cut = L * (0.02 + 0.16 * noise(i, 3))
        m.beam((x, L * 0.5, 0.45), (x + 0.03, cut, 0.16 + 0.1 * noise(i, 4)), 0.075, "timber", 0.045)
        m.beam((x + 0.05, cut - 0.10, 0.03), (x + 0.25 * noise(i, 5), -L * 0.48, 0.03 + 0.10 * (i % 2)), 0.075, "timber", 0.045)
    m.beam((-0.29, L * 0.5, 0.68), (-0.36, 0.05, 0.40), 0.11, "timber", 0.04)
    return a


def litter_bin(spec, lod):
    m, a = new(spec, lod)
    H = spec["geometry"]["height"]
    seg = (16, 10, 6)[lod]
    m.cylinder((0, 0, 0), (0, 0, 0.06), 0.22, "metal_dark", seg)
    m.cylinder((0, 0, 0.06), (0, 0, H * 0.72), 0.24, "body", seg, radius_b=0.27)
    m.cylinder((0, 0, H * 0.74), (0, 0, H * 0.79), 0.285, "metal_dark", seg)
    for s in (1, -1):
        m.box((0, s * 0.24, H * 0.86), (0.10, 0.03, H * 0.18), "metal_dark")
    m.cylinder((0, 0, H * 0.94), (0, 0, H), 0.30, "metal_dark", seg, radius_b=0.12)
    if lod < 2:
        m.box((0.262, 0, H * 0.50), (0.02, 0.16, 0.16), "badge")
    return a


def litter_bin_broken(spec, lod):
    """Knocked off its foot, with the hood torn away and rubbish spilled in front of it."""
    m, a = new(spec, lod)
    H = spec["geometry"]["height"]
    seg = (16, 10, 6)[lod]
    m.cylinder((0, 0, 0), (0, 0, 0.06), 0.22, "metal_dark", seg)
    m.cylinder((0.05, 0.10, 0.25), (0.62, 0.40, 0.21), 0.24, "body", seg, radius_b=0.20)
    m.cylinder((0.66, 0.42, 0.21), (0.70, 0.44, 0.21), 0.205, "metal_dark", seg)
    m.cylinder((0.95, -0.25, 0.03), (0.98, -0.24, 0.10), 0.30, "metal_dark", seg, radius_b=0.12)
    for i in range((9, 5, 3)[lod]):
        s = 0.06 + 0.07 * noise(i, 6)
        m.box((0.80 + 0.50 * noise(i, 7), 0.15 + 0.65 * noise(i, 8), s * 0.35), (s, s * 1.3, s * 0.7), ("badge", "litter", "timber")[i % 3], rot_z=noise(i, 9) * 3)
    return a


def street_light_broken(spec, lod):
    """Sheared above the foot; the column lies along the pavement with its lamp smashed."""
    m, a = new(spec, lod)
    H = spec["geometry"]["height"]
    seg = (12, 8, 5)[lod]
    m.cylinder((0, 0, 0), (0, 0, 0.35), 0.16, "metal_dark", seg)
    m.cylinder((0, 0, 0.3), (0.05, 0.10, 0.95), 0.085, "metal_dark", seg, radius_b=0.095)
    end = H - 1.6
    m.cylinder((0.12, 0.30, 0.85), (0.16, end * 0.55, 0.30), 0.085, "metal_dark", seg, radius_b=0.07)
    m.cylinder((0.16, end * 0.54, 0.30), (0.25, end, 0.08), 0.07, "metal_dark", seg, radius_b=0.055)
    m.cylinder((0.25, end - 0.02, 0.08), (1.45, end + 0.50, 0.08), 0.05, "metal_dark", seg)
    m.box((1.72, end + 0.62, 0.07), (0.75, 0.26, 0.11), "metal_dark", 0.03 if lod < 2 else 0, rot_z=0.42)
    for i in range((7, 4, 0)[lod]):
        s = 0.05 + 0.08 * noise(i, 10)
        m.box((1.6 + 0.8 * noise(i, 11), end + 0.2 + 0.9 * noise(i, 12), 0.008), (s, s * 1.6, 0.012), "glass", rot_z=3 * noise(i, 13))
    return a


GENERATORS = {"panel": panel, "bench": bench, "bench_broken": bench_broken, "litter_bin": litter_bin, "litter_bin_broken": litter_bin_broken, "street_light_broken": street_light_broken}
