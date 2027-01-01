# SPDX-License-Identifier: Apache-2.0
"""Boats and helicopters."""
from __future__ import annotations

import math

from ..core.mesh import Asset, Mesh, interpolate
from . import fittings
from .vehicles import light_bar


def _panes(m, rings, frame, lod, role="glass", pillar=0.045, out=0.004):
    """Window panes between two rings of points, each with a frame around it: what lies behind can be seen."""
    low, high = rings
    for a, b, c, d in zip(low, low[1:], high[1:], high):
        m.add([a, b, c, d], [(0, 1, 2, 3)], role)
        if lod < 2:
            m.beam(a, d, pillar, frame)
    if lod < 2:
        m.beam(low[-1], high[-1], pillar, frame)


def _cleat(m, x, y, z):
    for dx in (-0.05, 0.05):
        m.cylinder((x + dx, y, z), (x + dx, y, z + 0.05), 0.014, "metal", 6)
    m.cylinder((x - 0.13, y, z + 0.055), (x + 0.13, y, z + 0.055), 0.016, "metal", 6)


def _outboard(m, x, y, z, lod):
    """An outboard engine: cowling, leg, cavitation plate, gearcase and propeller."""
    m.box((x - 0.10, y, z + 0.44), (0.62, 0.40, 0.46), "metal_dark", 0.10 if lod == 0 else 0, taper=(0.82, 0.84), shift=0.05)
    m.box((x - 0.10, y, z + 0.16), (0.50, 0.33, 0.14), "trim")
    m.box((x + 0.20, y, z + 0.10), (0.16, 0.26, 0.34), "metal")  # bracket on the transom
    m.box((x - 0.12, y, z - 0.35), (0.26, 0.11, 0.95), "metal_dark", taper=(1.25, 1.2))
    if lod:
        return
    m.box((x - 0.14, y, z + 0.60), (0.40, 0.406, 0.05), "stripe", taper=(0.95, 0.97))
    m.box((x - 0.20, y, z - 0.52), (0.44, 0.24, 0.022), "metal_dark")
    m.cylinder((x + 0.04, y, z - 0.80), (x - 0.34, y, z - 0.80), 0.07, "metal_dark", 8, radius_b=0.045)
    for k in range(3):
        t = 2 * math.pi * k / 3
        m.beam((x - 0.32, y, z - 0.80), (x - 0.34, y + 0.17 * math.cos(t), z - 0.80 + 0.17 * math.sin(t)), 0.085, "metal", 0.012)


def vessel(spec, lod):
    """Planing or displacement hull with a wheelhouse that has real windows, helm and seats. The waterline is z = 0."""
    g = spec["geometry"]
    L, B, draft, free = g["length"], g["beam"], g["draft"], g["freeboard"]
    m = Mesh("body")
    livery = dict(spec.get("livery", {}))
    if lod < 2:
        livery.setdefault("glass", "car_glass")
    livery.setdefault("seat", "cloth_slate")
    a = Asset(spec["id"], lod, [m], livery=livery)
    n = (34, 12, 6)[lod]
    x0 = -L / 2
    width = [(0, 0.88), (0.35, 1.0), (0.65, 0.93), (0.85, 0.58), (1.0, 0.02)]
    rise = [(0, 0.86), (0.5, 0.92), (1.0, 1.35)]
    at = lambda t: x0 + L * t + 0.10 * L * max(0, t - 0.75) * 0.4
    sheer = lambda t: free * interpolate(rise, t)
    half = lambda t: B / 2 * max(0.02, interpolate(width, t))
    rings = []
    for k in range(n + 1):
        t = k / n
        h, top = half(t), sheer(t)
        keel = -draft * interpolate([(0, 0.9), (0.6, 1.0), (0.85, 0.72), (1.0, -0.35)], t)
        chine = lerp(keel, top, 0.38)
        side = [(0, keel), (h * 0.80, chine), (h * 0.93, lerp(chine, top, 0.45)), (h * 0.97, lerp(chine, top, 0.70)), (h, top), (h * 0.93, top + 0.02), (h * 0.90, top - 0.10), (0, top - 0.10)]
        if lod == 0:  # spray rails below the chine
            side[1:1] = [(h * 0.42, lerp(keel, chine, 0.50)), (h * 0.45, lerp(keel, chine, 0.50) - 0.02)]
        rings.append([(at(t), y, z) for y, z in side] + [(at(t), -y, z) for y, z in side[-2:0:-1]])
    extra = 2 if lod == 0 else 0
    count = len(rings[0])

    def role(k, i):
        i = min(i, count - 1 - i) - extra
        return "metal_dark" if i < 1 else "stripe" if i == 2 else "deck" if i >= 5 else "paint"

    m.loft(rings, role, smooth=False)
    fender = [(at(t), t) for t in (k / (18, 9, 4)[lod] for k in range((18, 9, 4)[lod] + 1))]
    for s in (1, -1):  # a rubber fender all round below the rail
        for (xa, ta), (xb, tb) in zip(fender, fender[1:]):
            m.beam((xa, s * half(ta), sheer(ta) - 0.07), (xb, s * half(tb), sheer(tb) - 0.07), 0.10, "tyre", 0.09)
    big = L > 20
    cx, cl, cw, ch = L * g.get("cabin_x", 0.02), L * g.get("cabin_length", 0.30), B * 0.62, 2.0
    z = free * 0.90 - 0.08
    for lv in range(2 if big else 1):
        f, w = 1 - 0.32 * lv, cw * (1 - 0.12 * lv) / 2
        xr, xf = cx - cl * f / 2, cx + cl * f / 2
        sill, head = z + ch * (0.46 if big or lod < 2 else 0.46), z + ch * 0.86
        # Lower walls, then panes between posts that lean in, then the roof.
        ring = lambda zz, lean: [(xr + 0.04 * lean, y, zz) for y in (-w + 0.05 * lean,)] + [(lerp(xr, xf, q), -w + 0.05 * lean, zz) for q in (0.34, 0.67)] + [(xf - 0.30 - 0.30 * lean, -w + 0.05 * lean, zz), (xf - 0.42 * lean, -w * 0.55, zz), (xf - 0.42 * lean, 0, zz), (xf - 0.42 * lean, w * 0.55, zz), (xf - 0.30 - 0.30 * lean, w - 0.05 * lean, zz)] + [(lerp(xr, xf, q), w - 0.05 * lean, zz) for q in (0.67, 0.34)] + [(xr + 0.04 * lean, w - 0.05 * lean, zz)]
        low, mid, top = ring(z, 0), ring(sill, 0), ring(head, 1)
        m.loft([low, mid], "roof_paint", smooth=False, caps=(False, lod == 2))
        if lod < 2:  # the inside of the same walls
            k = len(low)
            m.add([(x - 0.02 * (1 if x > cx else -1), y * 0.985, zz) for r in (low, mid) for x, y, zz in r], [(i, k + i, k + (i + 1) % k, (i + 1) % k) for i in range(k)], "trim")
        _panes(m, (mid, top), "roof_paint", lod)
        m.add([mid[-1], mid[0], top[0], top[-1]], [(0, 1, 2, 3)], "roof_paint")
        m.add([mid[-1], mid[0], top[0], top[-1]], [(3, 2, 1, 0)], "trim")
        roof = [(x + (0.16 if x > cx else -0.10), y * 1.07, zz) for x, y, zz in top]
        m.loft([roof, [(x, y, zz + 0.09) for x, y, zz in roof], [(cx + (x - cx) * 0.9, y * 0.85, zz + 0.17) for x, y, zz in roof]], "roof_paint", smooth=False)
        if lod < 2 and (lv or not big):
            floor = z + 0.02
            m.box(((xr + xf) / 2, 0, floor), (cl * f - 0.1, w * 1.9, 0.03), "trim")
            fittings.dashboard(m, xf - 0.72, w * 0.84, sill + 0.03, lod, w * 0.40)
            for s in (1, -1):
                m.cylinder((xf - 1.22, s * w * 0.40, floor), (xf - 1.22, s * w * 0.40, floor + 0.40), 0.05, "metal", 6)
                fittings.seat(m, xf - 1.20, s * w * 0.40, floor + 0.34, lod)
            if lod == 0:
                fittings.steering_wheel(m, (xf - 0.80, w * 0.40, sill - 0.02), (0.75, 0, -0.66), 0.19)
                for dy in (0.0, 0.07):  # throttles
                    m.beam((xf - 0.66, dy, sill + 0.02), (xf - 0.76, dy, sill + 0.15), 0.025, "metal")
        z = head + 0.16
    light_bar(m, cx, cw * 0.30, z, lod)
    mast = cx - cl * 0.22
    for s in (1, -1):  # an arch with radar, lights and aerials
        m.beam((mast, s * cw * 0.34, z - 0.06), (mast - 0.25, s * cw * 0.20, z + 1.0), 0.06, "metal")
    m.beam((mast - 0.25, -cw * 0.22, z + 1.0), (mast - 0.25, cw * 0.22, z + 1.0), 0.07, "metal")
    m.cylinder((mast - 0.25, 0, z + 1.03), (mast - 0.25, 0, z + 1.20), 0.27, "white", (18, 10, 6)[lod])
    m.box((mast - 0.25, 0, z + 1.32), (0.13, 1.1, 0.09), "badge", 0.02 if lod == 0 else 0)
    for s in (1, -1):
        m.cylinder((mast - 0.25, s * cw * 0.20, z + 1.0), (mast - 0.45, s * cw * 0.20, z + 2.7), 0.012, "white", 5)
    if lod < 2:
        m.cylinder((cx + cl * 0.30, -cw * 0.25, z + 0.06), (cx + cl * 0.30, -cw * 0.25, z + 0.20), 0.03, "metal", 6)
        m.cylinder((cx + cl * 0.26, -cw * 0.25, z + 0.28), (cx + cl * 0.38, -cw * 0.25, z + 0.28), 0.11, "head", 12)
        for s in (1, -1):  # rails with a middle wire, open at the stern where people come aboard
            last, posts = None, (14, 6)[lod]
            for i in range(posts + 1):
                t = (0.30 if not big else 0.04) + (0.67 if not big else 0.92) * i / posts
                p, lean = (at(t), s * half(t) * 0.93, sheer(t)), s * 0.05
                q = (p[0], p[1] + lean, p[2] + 0.62 + 0.18 * t)
                m.cylinder(p, q, 0.016, "metal", 5)
                if last:
                    m.cylinder(last[1], q, 0.019, "metal", 6)
                    if lod == 0:
                        m.cylinder(tuple((u + v) / 2 for u, v in zip(*last)), tuple((u + v) / 2 for u, v in zip(p, q)), 0.008, "metal", 4)
                last = (p, q)
    if lod == 0:
        for s in (1, -1):
            for t in (0.05, 0.45, 0.88):
                _cleat(m, at(t), s * half(t) * 0.84, sheer(t) - 0.02)
            m.box((cx - cl * 0.1, s * (cw / 2 + 0.012), free * 0.9 + 0.42), (cl * 0.5, 0.012, 0.20), "stripe")
            ring = [(cx - cl * 0.36 + 0.27 * math.cos(u), s * (cw / 2 + 0.03), free * 0.9 + 0.46 + 0.27 * math.sin(u)) for u in (2 * math.pi * i / 14 for i in range(15))]
            for i, (p, q) in enumerate(zip(ring, ring[1:])):  # life ring
                m.beam(p, q, 0.085, "white" if i % 7 < 2 else "orange", 0.06)
        m.box((at(0.80), 0, sheer(0.80) - 0.06), (0.60, 0.50, 0.07), "roof_paint", 0.02)  # hatch of the anchor locker
        m.cylinder((at(0.91), 0, sheer(0.91) - 0.06), (at(0.91), 0, sheer(0.91) + 0.14), 0.07, "metal", 10)
    if big:
        m.box((-L * 0.30, 0, free * 0.9 + 0.30), (L * 0.14, B * 0.40, 0.7), "orange", 0.15 if lod == 0 else 0)  # rescue boat in its cradle
        m.cylinder((cx - cl * 0.05, 0, free * 0.9 + ch), (cx - cl * 0.12, 0, z + 0.9), 0.45, "stripe", (18, 12, 8)[lod])
        if lod < 2:
            m.cylinder((-L * 0.40, B * 0.30, free * 0.8), (-L * 0.40, B * 0.30, free * 0.8 + 2.2), 0.13, "metal", 8)
            m.beam((-L * 0.40, B * 0.30, free * 0.8 + 2.2), (-L * 0.27, 0, free * 0.8 + 2.9), 0.14, "metal")
    else:
        for s in (1, -1):
            _outboard(m, x0 - 0.22, s * B * 0.19, free * 0.55, lod)
            if lod < 2:
                m.box((x0 + 0.95, s * B * 0.30, free * 0.9 + 0.12), (0.9, 0.42, 0.34), "seat", 0.04 if lod == 0 else 0)
    a.sockets.update(helm=(cx + cl * 0.2, 0, z - 0.6), waterline=(0, 0, 0))
    return a


def helicopter(spec, lod):
    """Cabin with transparent glazing, pilots' seats, controls and instruments; boom, fin, rotors on their hubs, skids."""
    g = spec["geometry"]
    L, H, R = g["length"], g["height"], g["rotor_radius"]
    m = Mesh("body")
    livery = dict(spec.get("livery", {}))
    if lod < 2:
        livery.setdefault("glass", "car_glass")
    livery.setdefault("seat", "cloth_slate")
    a = Asset(spec["id"], lod, [m], livery=livery)
    n, seg = (40, 16, 8)[lod], (28, 16, 8)[lod]
    skid = 0.62
    nose, tail = L * 0.40, -L * 0.60
    width = [(tail, 0.10), (-L * 0.22, 0.20), (-L * 0.10, 0.62), (L * 0.05, 1.0), (L * 0.22, 0.98), (L * 0.34, 0.66), (nose, 0.05)]
    top = [(tail, H * 0.60), (-L * 0.22, H * 0.60), (-L * 0.10, H * 0.68), (L * 0.05, H * 0.73), (L * 0.20, H * 0.70), (L * 0.32, H * 0.47), (nose, H * 0.33)]
    low = [(tail, H * 0.52), (-L * 0.22, H * 0.43), (-L * 0.10, skid + 0.05), (L * 0.10, skid), (L * 0.30, skid + 0.05), (nose, H * 0.27)]
    hw = g["width"] / 2
    xs = [lerp(tail, -L * 0.20, i / (n // 4)) for i in range(n // 4)] + [lerp(-L * 0.20, nose, i / (n - n // 4)) for i in range(n - n // 4 + 1)]

    def ring(x, shrink=0.0):
        t, b, w = interpolate(top, x), interpolate(low, x), interpolate(width, x) * hw
        zc, hh = (t + b) / 2, (t - b) / 2
        out = []
        for k in range(seg):
            q = 2 * math.pi * k / seg - math.pi / 2
            c, s = math.cos(q), math.sin(q)
            e = 0.72  # superellipse: flatter sides than an ellipse
            out.append((x, max(0.01, w - shrink) * math.copysign(abs(c) ** e, c), zc + max(0.01, hh - shrink) * math.copysign(abs(s) ** e, s)))
        return out

    def role(k, i):
        if not 0 <= k < n:
            return "paint"
        x, t = (xs[k] + xs[k + 1]) / 2, 2 * math.pi * (i + 0.5) / seg - math.pi / 2
        up, across = math.sin(t), abs(math.cos(t))
        if L * 0.17 < x < L * 0.385 and up > 0.02:
            post = lod < 2 and (across < 0.10 and x < L * 0.30 or abs(x - L * 0.185) < 0.07)
            return "trim" if post else "glass"
        if -L * 0.01 < x < L * 0.145 and 0.10 < up < 0.80:
            return "glass"
        if L * 0.24 < x < L * 0.36 and -0.75 < up < -0.35:
            return "glass"  # windows below the pilots' feet
        return "stripe" if -0.42 < up < 0.02 else "paint"

    rings = [ring(x) for x in xs]
    m.loft(rings, role)
    if lod < 2:  # a lining, so that one looks into a cabin and not through the hull
        inside = [k for k in range(len(xs)) if -L * 0.06 < xs[k] < L * 0.37]
        skin = [ring(xs[k], 0.035) for k in inside]
        faces = [(i * seg + j, (i + 1) * seg + j, (i + 1) * seg + (j + 1) % seg, i * seg + (j + 1) % seg) for i, k in enumerate(inside[:-1]) for j in range(seg) if role(k, j) != "glass"]
        m.add([p for r in skin for p in r], faces, "trim", True)
        m.add(skin[0], [tuple(range(seg))[::-1]], "trim")
        m.add(skin[0], [tuple(range(seg))], "trim")
        floor = skid + 0.24
        m.box((L * 0.13, 0, floor - 0.03), (L * 0.34, hw * 1.45, 0.05), "metal_dark")
        for s in (1, -1):
            fittings.seat(m, L * 0.205, s * hw * 0.42, floor, lod)
        fittings.seat(m, L * 0.055, 0, floor, lod, hw * 1.25, belt=False, head=False)
        fittings.dashboard(m, L * 0.272, hw * 0.52, floor + 0.60, lod, hw * 0.30)
        if lod == 0:
            m.box((L * 0.25, 0, floor + 0.14), (0.62, 0.20, 0.30), "trim", 0.02)
            m.box((L * 0.225, 0, H * 0.655), (0.40, 0.30, 0.07), "trim")  # switches overhead
            for s in (1, -1):
                y = s * hw * 0.42
                m.beam((L * 0.245, y, floor), (L * 0.232, y, floor + 0.50), 0.028, "trim")
                m.box((L * 0.232, y, floor + 0.53), (0.045, 0.045, 0.11), "trim")
                m.beam((L * 0.185, y - 0.30, floor + 0.14), (L * 0.215, y - 0.30, floor + 0.36), 0.032, "trim")
                fittings.pedals(m, L * 0.285, y, floor)
    mast = (L * 0.06, 0, H * 0.73)
    b = 0.12 if lod == 0 else 0
    m.box((L * 0.02, 0, H * 0.76), (L * 0.20, hw * 0.9, 0.36), "paint", b, taper=(0.7, 0.7))
    m.cylinder(mast, (mast[0], 0, H * 0.93), 0.09, "metal_dark", 10)
    for s in (1, -1):  # air intakes and exhausts of the engines
        m.box((L * 0.118, s * hw * 0.25, H * 0.755), (0.10, hw * 0.34, 0.20), "trim")
        m.cylinder((-L * 0.06, s * hw * 0.24, H * 0.745), (-L * 0.10, s * hw * 0.36, H * 0.775), 0.10, "metal_dark", (12, 8, 5)[lod])
    # Fin, tailplane, skids
    m.loft([[(tail + 0.75, y, H * 0.50), (tail + 0.05, y, H * 0.50), (tail - 0.40, y, H * 0.88), (tail - 0.05, y, H * 0.88)] for y in (-0.05, 0.05)], "stripe", smooth=False)
    m.box((tail + 1.5, 0, H * 0.57), (0.5, 2.2, 0.06), "paint", 0.02)
    for s in (1, -1):
        y = s * hw * 1.05
        m.box((tail + 1.45, s * 1.1, H * 0.60), (0.55, 0.04, 0.36), "stripe")
        m.cylinder((-L * 0.12, y, 0.05), (L * 0.27, y, 0.05), 0.05, "metal_dark", 8)
        m.cylinder((L * 0.27, y, 0.05), (L * 0.32, y, 0.20), 0.05, "metal_dark", 8)
        for x in (-L * 0.04, L * 0.18):
            m.cylinder((x, y, 0.05), (x, s * hw * 0.5, skid + 0.12), 0.04, "metal_dark", 8)
        if lod < 2:
            m.box((L * 0.10, y + s * 0.02, 0.34), (L * 0.16, 0.18, 0.03), "metal")  # step
        if lod == 0:
            side = lambda x, zz, s=s: (x, s * (interpolate(width, x) * hw + 0.004), zz)
            for x, zt in ((L * 0.155, H * 0.62), (-L * 0.015, H * 0.62)):  # edges, hinges and handles of the doors
                m.beam(side(x, skid + 0.42), (x, s * interpolate(width, x) * hw * 0.93, zt), 0.014, "trim")
            m.beam(side(L * 0.155, skid + 0.42), side(-L * 0.015, skid + 0.42), 0.014, "trim")
            m.box(side(L * 0.135, H * 0.385), (0.15, 0.03, 0.035), "metal")
            for zz in (skid + 0.55, H * 0.42):
                m.box(side(L * 0.162, zz), (0.07, 0.03, 0.05), "metal_dark")
            m.cylinder((L * 0.17, s * hw * 0.99, H * 0.40), (L * 0.175, s * hw * 1.02, H * 0.40), 0.02, "beacon_b" if s > 0 else "go", 6)
    m.box((L * 0.31, 0, skid + 0.02), (0.3, 0.3, 0.26), "head", 0.05 if lod == 0 else 0)
    m.box((-L * 0.02, 0, H * 0.845), (0.14, 0.14, 0.10), "beacon_b")
    if lod < 2:
        ball = (L * 0.345, 0.0, skid - 0.10)  # camera in its ball under the nose
        m.cylinder((ball[0], 0, skid + 0.06), (ball[0], 0, ball[2]), 0.06, "metal_dark", 8)
        m.cylinder((ball[0], -0.13, ball[2] - 0.08), (ball[0], 0.13, ball[2] - 0.08), 0.15, "trim", 14)
        m.cylinder((ball[0] + 0.10, 0.04, ball[2] - 0.08), (ball[0] + 0.155, 0.04, ball[2] - 0.08), 0.05, "glass", 8)
        m.cylinder((-L * 0.30, 0, H * 0.60), (-L * 0.32, 0, H * 0.70), 0.012, "trim", 5)
        if "hoist" in spec.get("equipment", []):  # rescue winch above the right-hand door
            x, y, zz = L * 0.06, -hw * 1.02, H * 0.70
            m.beam((x, -hw * 0.5, H * 0.72), (x, y - 0.20, zz), 0.09, "metal")
            m.cylinder((x - 0.16, y - 0.12, zz), (x + 0.16, y - 0.12, zz), 0.10, "metal_dark", 10)
            m.cylinder((x, y - 0.12, zz), (x, y - 0.12, zz - 0.45), 0.008, "metal", 5)
            m.box((x, y - 0.12, zz - 0.49), (0.05, 0.03, 0.09), "metal")
    rotor = Mesh("rotor_main")
    rotor.cylinder((0, 0, -0.06), (0, 0, 0.08), 0.22, "metal_dark", 12)
    if lod < 2:
        rotor.cylinder((0, 0, -0.34), (0, 0, -0.28), 0.17, "metal", 12)  # swash plate with its links
    for k in range(4):
        t = math.pi * k / 2 + 0.3
        c, s = math.cos(t), math.sin(t)
        rotor.beam((0.15 * c, 0.15 * s, 0.01), (0.75 * c, 0.75 * s, -0.01), 0.13, "metal", 0.09)
        if lod < 2:
            rotor.beam((0.16 * c, 0.16 * s, -0.30), (0.42 * c + 0.08 * s, 0.42 * s - 0.08 * c, 0.0), 0.028, "metal")
        rotor.beam((0.60 * c, 0.60 * s, 0.0), (R * 0.94 * c, R * 0.94 * s, -0.10), 0.26, "metal_dark", 0.03)
        rotor.beam((R * 0.94 * c, R * 0.94 * s, -0.10), (R * c, R * s, -0.11), 0.26, "works_yellow", 0.03)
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
