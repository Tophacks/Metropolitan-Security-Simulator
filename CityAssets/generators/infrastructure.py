# SPDX-License-Identifier: Apache-2.0
"""Roads, bridges, tunnels and worksite equipment, built as modules that tile along +X."""
from __future__ import annotations

import math

from ..core.mesh import Asset, Mesh


def new(spec, lod):
    m = Mesh("structure")
    return m, Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {})))


def road(spec, lod):
    g = spec["geometry"]
    L, lanes, lw, walk = g["length"], g["lanes"], g["lane_width"], g["sidewalk"]
    m, a = new(spec, lod)
    W = lanes * lw
    m.box((0, 0, -0.10), (L, W, 0.20), "road")
    for s in (1, -1):
        if walk:
            m.box((0, s * (W / 2 + 0.075), 0.0), (L, 0.15, 0.30), "concrete")
            m.box((0, s * (W / 2 + 0.15 + walk / 2), 0.0), (L, walk, 0.28), "ground")
        else:
            m.box((0, s * (W / 2 + 0.75), -0.10), (L, 1.5, 0.19), "road")
            m.box((0, s * (W / 2 + 1.35), 0.62), (L, 0.09, 0.32), "metal")
            for i in range(int(L // 4) if lod < 2 else 0):
                m.box((-L / 2 + 2 + i * 4, s * (W / 2 + 1.44), 0.35), (0.12, 0.10, 0.80), "metal")
        m.box((0, s * (W / 2 - 0.25), 0.004), (L, 0.12, 0.008), "marking")
    for k in range(1, lanes):
        y = -W / 2 + k * lw
        if k * 2 == lanes:
            for o in (0.10, -0.10):
                m.box((0, y + o, 0.004), (L, 0.10, 0.008), "marking")
        else:
            n = int(L // 8)
            for i in range(n):
                m.box((-L / 2 + (i + 0.5) * L / n, y, 0.004), (3.0, 0.12, 0.008), "marking")
    a.sockets.update(start=(-L / 2, 0, 0), end=(L / 2, 0, 0))
    return a


def bridge(spec, lod):
    """Cable-stayed span: one tower, a fan of stays and a box girder."""
    g = spec["geometry"]
    L, W, clear, tower = g["length"], g["width"], g["clearance"], g["tower_height"]
    m, a = new(spec, lod)
    m.box((0, 0, clear), (L, W, 0.35), "road")
    m.loft([[(x, -W * 0.34, clear - 1.9), (x, W * 0.34, clear - 1.9), (x, W / 2, clear - 0.17), (x, -W / 2, clear - 0.17)] for x in (-L / 2, L / 2)], "concrete", smooth=False)
    for s in (1, -1):
        m.box((0, s * (W / 2 - 0.15), clear + 0.62), (L, 0.22, 0.95), "concrete")
        m.box((0, s * W * 0.02, clear + 0.18), (L, 0.10, 0.012), "marking")
        n = int(L // 8)
        for i in range(n if lod < 2 else 0):
            for q in (0.25, -0.25):
                if s > 0:
                    m.box((-L / 2 + (i + 0.5) * L / n, q * W, clear + 0.18), (3.0, 0.12, 0.012), "marking")
    x = -L * 0.08
    for s in (1, -1):
        m.beam((x, s * W * 0.66, -4), (x, s * W * 0.60, clear + 2), 2.2, "concrete", 1.7)
        m.beam((x, s * W * 0.60, clear + 1.5), (x, s * W * 0.10, clear + tower), 1.7, "concrete", 1.4)
    m.box((x, 0, clear + tower * 0.99), (2.0, W * 0.32, 4.5), "concrete", 0.2)
    m.box((x, 0, clear - 2.9), (2.0, W * 1.28, 1.8), "concrete", 0.1)
    stays = (12, 7, 4)[lod]
    for s in (1, -1):
        for side, reach in ((1, L * 0.55), (-1, L * 0.40)):
            for i in range(stays):
                t = (i + 1) / stays
                m.cylinder((x + side * reach * t, s * (W / 2 - 0.3), clear + 0.9), (x + side * 0.8, s * W * 0.11, clear + tower * (0.62 + 0.34 * t)), 0.07, "metal", (6, 4, 3)[lod])
    for px in (-L * 0.46, L * 0.46):
        m.box((px, 0, (clear - 2.0 - 4) / 2), (2.4, W * 0.62, clear - 2.0 + 4), "concrete", 0.2)
    a.sockets.update(start=(-L / 2, 0, clear + 0.17), end=(L / 2, 0, clear + 0.17))
    return a


def tunnel(spec, lod):
    g = spec["geometry"]
    L, W, H = g["length"], g["width"], g["height"]
    m, a = new(spec, lod)
    n = (20, 10, 6)[lod]
    m.box((0, 0, -0.10), (L, W, 0.20), "road")
    inner = [(W / 2 * math.cos(math.pi * k / n), H * 0.45 + H * 0.55 * math.sin(math.pi * k / n)) for k in range(n + 1)]
    inner = [(W / 2, 0)] + inner + [(-W / 2, 0)]
    t = 0.7
    outer = [((W / 2 + t) * math.cos(math.pi * k / n), H * 0.45 + (H * 0.55 + t) * math.sin(math.pi * k / n)) for k in range(n + 1)]
    outer = [(W / 2 + t, 0)] + outer + [(-W / 2 - t, 0)]
    for k in range(len(inner) - 1):  # lining as closed wedge segments, so each can break away on its own
        q = [inner[k], outer[k], outer[k + 1], inner[k + 1]]
        m.loft([[(x, y, z) for y, z in q] for x in (-L / 2, L / 2)], "concrete", smooth=False)
    for s in (1, -1):  # portal walls
        m.box((L / 2 - 0.4, s * (W / 2 + t + 2.4), H * 0.62), (0.8, 4.8, H * 1.24), "wall")
    m.box((L / 2 - 0.4, 0, H + t + 0.9), (0.8, W + 2 * t + 9.6, 1.8), "wall_accent")
    for i in range(int(L // 5) if lod < 2 else 0):
        for s in (1, -1):
            m.box((-L / 2 + 2.5 + i * 5, s * W * 0.27, H * 0.905), (1.6, 0.25, 0.12), "window_lit")
    m.box((0, 0, 0.004), (L, 0.12, 0.008), "marking")
    a.sockets.update(start=(-L / 2, 0, 0), end=(L / 2, 0, 0))
    return a


def scaffold(spec, lod):
    g = spec["geometry"]
    L, D, lift, levels = g["length"], g["depth"], g["lift"], g["levels"]
    m, a = new(spec, lod)
    seg = (10, 6, 4)[lod]
    bays = max(1, round(L / 2.5))
    H = lift * levels
    for i in range(bays + 1):
        x = -L / 2 + L * i / bays
        for y in (0, -D):
            m.cylinder((x, y, 0), (x, y, H + 1.0), 0.03, "metal", seg)
            m.box((x, y, 0.015), (0.18, 0.18, 0.03), "metal_dark")
    for lv in range(1, levels + 1):
        z = lift * lv
        m.box((0, -D / 2, z + 0.03), (L, D - 0.1, 0.05), "timber")
        for y in (0, -D):
            m.cylinder((-L / 2, y, z - 0.05), (L / 2, y, z - 0.05), 0.026, "metal", seg)
        for h in (0.5, 1.0):
            m.cylinder((-L / 2, -D, z + h), (L / 2, -D, z + h), 0.024, "amber", seg)
    for i in range(bays):
        x0, x1 = -L / 2 + L * i / bays, -L / 2 + L * (i + 1) / bays
        for lv in range(levels):
            if (i + lv) % 2 == 0:
                m.cylinder((x0, -D, lift * lv), (x1, -D, lift * (lv + 1)), 0.022, "metal", seg)
    return a


def barrier(spec, lod):
    m, a = new(spec, lod)
    L, H = spec["geometry"]["length"], spec["geometry"]["height"]
    prof = [(-0.30, 0), (0.30, 0), (0.30, 0.10), (0.16, 0.34), (0.10, H), (-0.10, H), (-0.16, 0.34), (-0.30, 0.10)]
    m.loft([[(x, y, z) for y, z in prof] for x in (-L / 2, L / 2)], "concrete", smooth=False)
    if lod < 2:
        for s in (1, -1):
            for i in range(4):
                m.box((-L / 2 + L * (i + 0.5) / 4, s * 0.125, H * 0.76), (L / 4 * 0.98, 0.03, 0.16), "stripe" if i % 2 else "badge")
        m.cylinder((0, 0, H), (0, 0, H + 0.16), 0.07, "amber", 10)
    return a


def street_light(spec, lod):
    m, a = new(spec, lod)
    H = spec["geometry"]["height"]
    seg = (12, 8, 5)[lod]
    m.cylinder((0, 0, 0), (0, 0, 0.35), 0.16, "metal_dark", seg)
    m.cylinder((0, 0, 0.3), (0, 0, H - 0.5), 0.085, "metal_dark", seg, radius_b=0.055)
    m.cylinder((0, 0, H - 0.55), (1.5, 0, H), 0.05, "metal_dark", seg)
    m.box((1.75, 0, H), (0.75, 0.26, 0.11), "metal_dark", 0.03)
    m.box((1.75, 0, H - 0.065), (0.60, 0.20, 0.03), "window_lit")
    a.sockets["lamp"] = (1.75, 0, H - 0.1)
    return a


def traffic_signal(spec, lod):
    m, a = new(spec, lod)
    H = spec["geometry"]["height"]
    m.cylinder((0, 0, 0), (0, 0, H), 0.09, "metal_dark", 10)
    m.cylinder((0, 0, H - 0.3), (4.2, 0, H), 0.06, "metal_dark", 8)
    for x, z in ((0, 2.9), (4.0, H - 0.55)):
        m.box((x, -0.18, z), (0.34, 0.24, 1.0), "trim", 0.03)
        for i, role in enumerate(("beacon_b", "amber", "go")):
            m.cylinder((x, -0.30, z + 0.31 - 0.31 * i), (x, -0.36, z + 0.31 - 0.31 * i), 0.11, role, (16, 8, 6)[lod])
    return a


GENERATORS = {"road": road, "bridge": bridge, "tunnel": tunnel, "scaffold": scaffold, "barrier": barrier, "street_light": street_light, "traffic_signal": traffic_signal}
