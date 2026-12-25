# SPDX-License-Identifier: Apache-2.0
"""Boats and helicopters."""
from __future__ import annotations

import math

from ..core.mesh import Asset, Mesh, interpolate
from .vehicles import light_bar


def vessel(spec, lod):
    """Planing or displacement hull with a wheelhouse. The waterline is z = 0."""
    g = spec["geometry"]
    L, B, draft, free = g["length"], g["beam"], g["draft"], g["freeboard"]
    m = Mesh("body")
    a = Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {})))
    n = (28, 12, 6)[lod]
    x0, x1 = -L / 2, L / 2
    rings = []
    for k in range(n + 1):
        t = k / n
        x = x0 + L * t
        half = B / 2 * max(0.02, interpolate([(0, 0.88), (0.35, 1.0), (0.65, 0.93), (0.85, 0.58), (1.0, 0.02)], t))
        sheer = free * interpolate([(0, 0.86), (0.5, 0.92), (1.0, 1.35)], t)
        keel = -draft * interpolate([(0, 0.9), (0.6, 1.0), (0.85, 0.72), (1.0, -0.35)], t)
        chine = lerp(keel, sheer, 0.38)
        x += 0.10 * L * max(0, t - 0.75) * 0.4
        pts = [(0, keel), (half * 0.80, chine), (half * 0.93, lerp(chine, sheer, 0.45)), (half * 0.97, lerp(chine, sheer, 0.70)), (half, sheer), (half * 0.93, sheer + 0.02), (0, sheer - 0.02)]
        rings.append([(x, y, z) for y, z in pts] + [(x, -y, z) for y, z in pts[-2:0:-1]])

    def role(k, i):
        i = i if i < 6 else 11 - i
        return "metal_dark" if i == 0 else "stripe" if i == 2 else "ground" if i in (4, 5) else "paint"

    m.loft(rings, role, smooth=False)
    b = 0.06 if lod == 0 else 0
    deck = free * 0.90
    big = L > 20
    cx = L * g.get("cabin_x", 0.02)
    cl, cw, ch = L * g.get("cabin_length", 0.30), B * 0.62, 2.0
    levels = 2 if big else 1
    z = deck
    for lv in range(levels):
        f = 1 - 0.32 * lv
        m.box((cx, 0, z + ch / 2), (cl * f, cw * (1 - 0.12 * lv), ch), "roof_paint", b, taper=(0.88, 0.90), shift=-cl * 0.03)
        zz = z + ch * 0.62
        m.box((cx + cl * f * 0.45, 0, zz), (0.10, cw * 0.80 * (1 - 0.12 * lv), ch * 0.38), "glass", shift=-0.05)
        for s in (1, -1):
            for i in range(3):
                m.box((cx + cl * f * (0.27 - 0.27 * i), s * cw * (1 - 0.12 * lv) * 0.470, zz), (cl * f * 0.21, 0.07, ch * 0.36), "glass")
        z += ch
    light_bar(m, cx, cw * 0.30, z, lod)
    m.cylinder((cx - cl * 0.22, 0, z), (cx - cl * 0.22, 0, z + 1.9), 0.05, "metal", 8, radius_b=0.03)
    m.box((cx - cl * 0.22, 0, z + 1.1), (0.16, 1.3, 0.14), "badge", 0.02)
    if lod < 2:
        posts = 12 if lod == 0 else 6
        for s in (1, -1):
            last = None
            for i in range(posts + 1):
                t = 0.04 + 0.90 * i / posts
                x = x0 + L * t
                y = s * B / 2 * 0.90 * max(0.05, interpolate([(0, 0.88), (0.35, 1.0), (0.65, 0.93), (0.85, 0.58), (1.0, 0.05)], t))
                zz = free * interpolate([(0, 0.86), (0.5, 0.92), (1.0, 1.35)], t)
                m.cylinder((x, y, zz), (x, y, zz + 0.8), 0.018, "metal", 6)
                if last:
                    m.cylinder(last, (x, y, zz + 0.8), 0.018, "metal", 6)
                last = (x, y, zz + 0.8)
    if big:
        m.box((-L * 0.30, 0, deck + 0.35), (L * 0.14, B * 0.40, 0.7), "amber", 0.15)  # rescue raft cradle
        m.cylinder((cx - cl * 0.05, 0, deck + ch * 1.0), (cx - cl * 0.12, 0, z + 0.9), 0.45, "stripe", 14)
    else:
        for s in (1, -1):
            m.box((x0 - 0.18, s * B * 0.17, 0.25), (0.50, 0.38, 1.15), "metal_dark", b)
    a.sockets.update(helm=(cx + cl * 0.2, 0, z - 0.6), waterline=(0, 0, 0))
    return a


def helicopter(spec, lod):
    g = spec["geometry"]
    L, H, R = g["length"], g["height"], g["rotor_radius"]
    m = Mesh("body")
    a = Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {})))
    n, seg = (30, 14, 8)[lod], (20, 12, 8)[lod]
    skid = 0.62
    nose, tail = L * 0.40, -L * 0.60
    width = [(tail, 0.10), (-L * 0.22, 0.20), (-L * 0.10, 0.62), (L * 0.05, 1.0), (L * 0.22, 0.98), (L * 0.34, 0.66), (nose, 0.05)]
    top = [(tail, H * 0.60), (-L * 0.22, H * 0.60), (-L * 0.10, H * 0.68), (L * 0.05, H * 0.73), (L * 0.20, H * 0.70), (L * 0.32, H * 0.47), (nose, H * 0.33)]
    low = [(tail, H * 0.52), (-L * 0.22, H * 0.43), (-L * 0.10, skid + 0.05), (L * 0.10, skid), (L * 0.30, skid + 0.05), (nose, H * 0.27)]
    hw = g["width"] / 2
    xs = [tail + (nose - tail) * i / n for i in range(n + 1)]
    rings = []
    for x in xs:
        t, b, w = interpolate(top, x), interpolate(low, x), interpolate(width, x) * hw
        zc, hh = (t + b) / 2, (t - b) / 2
        ring = []
        for k in range(seg):
            q = 2 * math.pi * k / seg - math.pi / 2
            c, s = math.cos(q), math.sin(q)
            e = 0.72  # superellipse: flatter sides than an ellipse
            ring.append((x, w * math.copysign(abs(c) ** e, c), zc + hh * math.copysign(abs(s) ** e, s)))
        rings.append(ring)

    def role(k, i):
        if not 0 <= k < n:
            return "paint"
        x = (xs[k] + xs[k + 1]) / 2
        up = math.sin(2 * math.pi * (i + 0.5) / seg - math.pi / 2)
        if L * 0.17 < x < L * 0.385 and up > 0.05:
            return "glass"
        if -L * 0.01 < x < L * 0.145 and 0.10 < up < 0.80:
            return "glass"
        if -0.42 < up < 0.02:
            return "stripe"
        return "paint"

    m.loft(rings, role)
    mast = (L * 0.06, 0, H * 0.73)
    m.box((L * 0.02, 0, H * 0.76), (L * 0.20, hw * 0.9, 0.36), "paint", 0.12 if lod == 0 else 0, taper=(0.7, 0.7))
    m.cylinder(mast, (mast[0], 0, H * 0.93), 0.09, "metal_dark", 10)
    # Fin, tailplane, skids
    m.loft([[(tail + 0.75, y, H * 0.50), (tail + 0.05, y, H * 0.50), (tail - 0.40, y, H * 0.88), (tail - 0.05, y, H * 0.88)] for y in (-0.05, 0.05)], "stripe", smooth=False)
    m.box((tail + 1.5, 0, H * 0.57), (0.5, 2.2, 0.06), "paint", 0.02)
    for s in (1, -1):
        y = s * hw * 1.05
        m.cylinder((-L * 0.12, y, 0.05), (L * 0.27, y, 0.05), 0.05, "metal_dark", 8)
        m.cylinder((L * 0.27, y, 0.05), (L * 0.32, y, 0.20), 0.05, "metal_dark", 8)
        for x in (-L * 0.04, L * 0.18):
            m.cylinder((x, y, 0.05), (x, s * hw * 0.5, skid + 0.12), 0.04, "metal_dark", 8)
        if lod == 0:
            m.beam((L * 0.155, s * hw * 0.99, skid + 0.42), (L * 0.155, s * hw * 0.93, H * 0.60), 0.014, "trim")
    m.box((L * 0.31, 0, skid + 0.02), (0.3, 0.3, 0.26), "head", 0.05)
    m.box((-L * 0.02, 0, H * 0.845), (0.14, 0.14, 0.10), "beacon_b")
    rotor = Mesh("rotor_main")
    rotor.cylinder((0, 0, -0.06), (0, 0, 0.08), 0.22, "metal_dark", 12)
    for k in range(4):
        t = math.pi * k / 2 + 0.3
        c, s = math.cos(t), math.sin(t)
        rotor.beam((0.15 * c, 0.15 * s, 0.01), (R * c, R * s, -0.10), 0.24, "metal_dark", 0.03)
    tail_rotor = Mesh("rotor_tail")
    tail_rotor.cylinder((0, -0.05, 0), (0, 0.05, 0), 0.08, "metal_dark", 8)
    for k in range(2):
        t = math.pi * k + 0.7
        tail_rotor.beam((0.05 * math.cos(t), 0, 0.05 * math.sin(t)), (R * 0.17 * math.cos(t), 0, R * 0.17 * math.sin(t)), 0.12, "metal", 0.025)
    a.parts += [rotor, tail_rotor]
    a.pivots.update(rotor_main=(mast[0], 0, H * 0.93), rotor_tail=(tail - 0.12, 0.16, H * 0.72))
    a.sockets.update(rotor_main=(mast[0], 0, H * 0.93), rotor_tail=(tail - 0.12, 0.16, H * 0.72), pilot=(L * 0.22, 0.35, skid + 0.6))
    return a


def lerp(a, b, t):
    return a + (b - a) * t


GENERATORS = {"vessel": vessel, "helicopter": helicopter}
