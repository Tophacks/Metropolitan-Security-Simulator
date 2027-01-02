# SPDX-License-Identifier: Apache-2.0
"""Equipment of the fictional services: weapons, protection, communication and tools.

Every design is original and shaped for recognition at a distance: proportions are exaggerated, working parts are absent, and nothing here
describes a real product. The origin is the grip or mount, X points forward (muzzle, lens, wearer's front) and Z up, so an item can be put on a
character's attachment point without further adjustment. Worn items fit the reference body; attachment points carry the scale of the wearer.
"""
from __future__ import annotations

import math

from ..core.mesh import Asset, Mesh, interpolate
from .reference import ring, torso_at, torso_rings

REFERENCE = dict(h=1.75, girth=1.0, sh=1.0, hip=1.0, belly=0.0)
HEAD = 0.132 * REFERENCE["h"]  # chin to crown
CHEST = 0.72 * REFERENCE["h"]


def slab(m, outline, width, role, y=0.0, bevel=0.0):
    """A plate cut along an outline of (x, z) points, with softened edges."""
    cx, cz = (sum(p[i] for p in outline) / len(outline) for i in (0, 1))
    reach = max(math.hypot(x - cx, z - cz) for x, z in outline)
    s = 1 - min(0.5, bevel / reach) if bevel else 1
    rows = [(-width / 2, s), (-width / 2 + bevel, 1), (width / 2 - bevel, 1), (width / 2, s)] if bevel else [(-width / 2, 1), (width / 2, 1)]
    m.loft([[(cx + (x - cx) * k, y + v, cz + (z - cz) * k) for x, z in outline] for v, k in rows], role, smooth=False)


def rect(x0, x1, z0, z1):
    return [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]


def start(spec, lod, name="body"):
    m = Mesh(name)
    return Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {}))), m, spec["geometry"], (14, 8, 5)[lod]


def sidearm(spec, lod):
    """Compact hand-held device. `nose` makes the wide, blunt front of a conducted-energy device."""
    a, m, g, seg = start(spec, lod)
    L, H, W, rake = g["length"], g["height"], g["width"], g.get("rake", 0.02)
    b = 0.003 if lod == 0 else 0
    slab(m, [(-0.030 - rake, -0.095), (0.012 - rake, -0.095), (0.026, 0.004), (-0.026, 0.004)], W * 0.92, "handle", bevel=b)
    x0, x1 = -0.040, L - 0.040
    top = 0.006 + H
    if g.get("drum"):  # a round drum instead of a slide, under a solid bridge
        slab(m, [(x0 + 0.012, 0.0), (x1 - 0.085, -0.004), (x1 - 0.070, H * 0.55), (x0 + 0.006, top - 0.010)], W * 0.62, "receiver", bevel=b)
        m.cylinder((x0 + 0.040, 0, H * 0.42), (x0 + 0.088, 0, H * 0.42), g["drum"], "upper", max(7, seg))
        slab(m, [(x0 + 0.006, top - 0.014), (x1, top - 0.014), (x1, top), (x0 + 0.016, top)], W * 0.50, "receiver", bevel=b)
        m.cylinder((x0 + 0.086, 0, H * 0.70), (x1 + 0.004, 0, H * 0.70), 0.0085, "muzzle", seg)
        if lod < 2:
            m.box((x1 - 0.010, 0, top + 0.003), (0.008, 0.004, 0.008), "accent")
            m.beam((x0 + 0.006, 0, top - 0.012), (x0 - 0.010, 0, top + 0.004), 0.007, "muzzle", 0.006)
    elif g.get("nose"):
        slab(m, [(x0, 0.0), (x1 - 0.045, -0.006), (x1, 0.0), (x1, top), (x1 - 0.05, top + 0.004), (x0 + 0.02, top - 0.004), (x0, top - 0.02)], W, "receiver", bevel=b)
        slab(m, rect(x1 - 0.034, x1 + 0.004, 0.006, top - 0.004), W * 1.12, "accent", bevel=b)
        if lod < 2:
            slab(m, rect(x0 + 0.02, x1 - 0.06, top * 0.45, top * 0.62), W * 1.05, "accent")
    else:
        slab(m, [(x0 + 0.004, 0.0), (x1 - 0.018, 0.0), (x1 - 0.008, H * 0.38), (x0, H * 0.38)], W * 0.90, "receiver", bevel=b)
        slab(m, [(x0, H * 0.40), (x1, H * 0.40), (x1, top - 0.006), (x1 - 0.010, top), (x0 + 0.008, top), (x0 - 0.004, top - 0.014)], W, "upper", bevel=b)
        if lod < 2:
            m.cylinder((x1 - 0.004, 0, H * 0.70), (x1 + 0.006, 0, H * 0.70), 0.0065, "muzzle", seg)
            m.box((x0 + 0.014, 0, top + 0.002), (0.010, W * 0.6, 0.006), "receiver")
            m.box((x1 - 0.012, 0, top + 0.002), (0.006, 0.004, 0.006), "receiver")
        if lod == 0:
            for i in range(4):
                m.box((x0 + 0.012 + i * 0.006, 0, H * 0.72), (0.0025, W * 1.06, H * 0.34), "receiver")
    if lod < 2:  # guard in front of the grip
        m.beam((0.022, 0, -0.024), (0.052, 0, -0.022), 0.008, "receiver", 0.004)
        m.beam((0.052, 0, -0.024), (0.056, 0, 0.002), 0.008, "receiver", 0.004)
        m.beam((0.028, 0, -0.012), (0.033, 0, 0.002), 0.005, "muzzle", 0.004)
    return a


def long_arm(spec, lod):
    """Shoulder-fired silhouettes from one set of proportions: rifle, carbine, precision rifle and shotgun."""
    a, m, g, seg = start(spec, lod)
    front, stock, H, W = g["front"], g["stock"], 0.052, 0.040
    z = 0.052  # height of the bore above the grip
    b = 0.004 if lod == 0 else 0
    slab(m, [(-0.040, -0.085), (-0.004, -0.088), (0.022, 0.012), (-0.020, 0.012)], W * 0.8, "handle", bevel=b)
    body = g["body"]
    slab(m, [(-0.060, 0.012), (body, 0.012), (body, z + 0.026), (body - 0.03, z + 0.034), (-0.045, z + 0.034), (-0.066, z + 0.016)], W, "receiver", bevel=b)
    guard = body + g["guard"]
    n = 8 if lod < 2 else 4
    r = g.get("guard_radius", 0.024)
    m.loft([[(x, k * r * math.cos(t), z + k * r * 1.12 * math.sin(t)) for t in (2 * math.pi * (i + 0.5) / n for i in range(n))] for x, k in ((body - 0.002, 1.0), (guard - 0.02, 0.94), (guard, 0.80))], "furniture", smooth=False)
    m.cylinder((guard - 0.01, 0, z), (front, 0, z), g.get("barrel", 0.0085), "muzzle", seg)
    if lod < 2:
        m.cylinder((front - 0.045, 0, z), (front + 0.004, 0, z), g.get("barrel", 0.0085) * 1.55, "muzzle", seg)
    if g.get("tube"):  # second tube under the barrel, with a sliding fore-end
        m.cylinder((body, 0, z - 0.028), (front - 0.10, 0, z - 0.028), 0.0105, "muzzle", seg)
        slab(m, rect(body + 0.05, body + 0.20, z - 0.048, z - 0.010), W * 1.08, "furniture", bevel=b)
    if g.get("magazine"):  # the wide drum of a launcher that throws soft rounds or light
        m.cylinder((body * 0.42, 0, z - 0.030), (body * 0.98, 0, z - 0.030), g["magazine"], "accent", (16, 9, 6)[lod])
        if lod < 2:
            m.cylinder((body * 0.40, 0, z - 0.030), (body * 0.43, 0, z - 0.030), g["magazine"] * 0.5, "muzzle", seg)
    if g.get("lamp") and lod < 2:
        m.cylinder((guard - 0.07, -0.026, z - 0.010), (guard + 0.02, -0.026, z - 0.010), 0.011, "receiver", seg)
        m.cylinder((guard + 0.019, -0.026, z - 0.010), (guard + 0.023, -0.026, z - 0.010), 0.009, "lens", seg)
    if g.get("grip"):
        m.beam((guard - 0.09, 0, z - 0.020), (guard - 0.095, 0, z - 0.095), 0.024, "handle", 0.026)
    # Shoulder stock: a skeleton frame or a solid wedge
    if g.get("open_stock"):
        m.beam((-0.055, 0, z + 0.012), (-stock + 0.02, 0, z + 0.008), 0.018, "furniture", 0.020)
        if lod < 2:
            m.beam((-0.055, 0, 0.020), (-stock + 0.02, 0, -0.045), 0.014, "furniture", 0.014)
        slab(m, rect(-stock, -stock + 0.026, -0.062, z + 0.026), W * 0.9, "handle", bevel=b)
    else:
        slab(m, [(-0.055, 0.014), (-stock + 0.012, -0.060), (-stock, -0.056), (-stock, z + 0.018), (-0.12, z + 0.018), (-0.055, z + 0.014)], W * 0.92, "furniture", bevel=b)
        if lod < 2:
            slab(m, rect(-stock - 0.012, -stock + 0.002, -0.058, z + 0.018), W * 0.86, "handle")
    # The feed box leans forward by a model-specific angle
    if g.get("box"):
        d, lean = g["box"], g.get("lean", 0.02)
        slab(m, [(0.062 + lean, -d), (0.105 + lean, -d + 0.006), (0.108, 0.014), (0.060, 0.014)], W * 0.62, "muzzle", bevel=b)
    if g.get("sight") == "tube":
        s = g.get("sight_length", 0.24)
        x0 = body / 2 - s / 2
        m.cylinder((x0, 0, z + 0.075), (x0 + s, 0, z + 0.075), 0.016, "receiver", seg)
        m.cylinder((x0 + s - 0.055, 0, z + 0.075), (x0 + s + 0.002, 0, z + 0.075), 0.025, "receiver", seg)
        if lod < 2:
            m.cylinder((x0 - 0.004, 0, z + 0.075), (x0 + 0.040, 0, z + 0.075), 0.021, "receiver", seg)
            m.cylinder((x0 + s + 0.001, 0, z + 0.075), (x0 + s + 0.004, 0, z + 0.075), 0.021, "lens", seg)
            for x in (x0 + 0.07, x0 + s - 0.08):
                m.box((x, 0, z + 0.047), (0.018, 0.020, 0.030), "receiver")
    elif g.get("sight") == "window" and lod < 2:
        x = body * 0.45
        m.box((x, 0, z + 0.041), (0.055, 0.032, 0.014), "receiver")
        for s in (1, -1):
            m.box((x + 0.010, s * 0.015, z + 0.066), (0.026, 0.004, 0.036), "receiver")
        m.box((x + 0.010, 0, z + 0.086), (0.026, 0.034, 0.005), "receiver")
        m.box((x + 0.010, 0, z + 0.066), (0.003, 0.027, 0.034), "lens")
    elif lod < 2:
        m.box((0.02, 0, z + 0.040), (0.020, 0.022, 0.014), "receiver")
        m.box((guard - 0.03, 0, z + 0.034), (0.010, 0.008, 0.024), "receiver")
    if lod < 2:
        m.beam((0.020, 0, -0.022), (0.052, 0, -0.022), 0.009, "receiver", 0.004)
        m.beam((0.052, 0, -0.024), (0.054, 0, 0.014), 0.009, "receiver", 0.004)
        if g.get("legs"):
            for s in (1, -1):
                m.beam((guard - 0.05, s * 0.018, z - 0.02), (guard - 0.22, s * 0.028, z - 0.034), 0.010, "muzzle", 0.010)
        slab(m, rect(0.0, body - 0.02, z - 0.010, z - 0.002), W * 1.03, "accent")
    if lod == 0:
        for i in range(g.get("ribs", 5)):
            x = body + 0.03 + i * (g["guard"] - 0.06) / max(1, g.get("ribs", 5) - 1)
            m.box((x, 0, z), (0.010, 2.12 * r, 0.012), "muzzle")
    return a


def baton(spec, lod):
    a, m, g, seg = start(spec, lod)
    L = g["length"]
    m.cylinder((-0.07, 0, 0), (0.09, 0, 0), 0.0150, "handle", seg)
    m.cylinder((0.088, 0, 0), (0.09 + (L - 0.16) * 0.5, 0, 0), 0.0110, "muzzle", seg)
    m.cylinder((0.085 + (L - 0.16) * 0.5, 0, 0), (L - 0.07, 0, 0), 0.0080, "muzzle", seg)
    if lod < 2:
        m.cylinder((L - 0.078, 0, 0), (L - 0.066, 0, 0), 0.0115, "muzzle", seg)
        for x in (-0.066, 0.075):
            m.cylinder((x, 0, 0), (x + 0.008, 0, 0), 0.0168, "accent", seg)
    return a


def canister(spec, lod):
    a, m, g, seg = start(spec, lod)
    H, r = g["height"], g["radius"]
    m.loft([ring(0, 0, z, q, q, seg, 1) for z, q in ((-H * 0.62, r * 0.9), (-H * 0.60, r), (H * 0.18, r), (H * 0.24, r * 0.72))], "body")
    m.loft([ring(0, 0, z, r * 1.01, r * 1.01, seg, 1) for z in (-H * 0.38, -H * 0.12)], "accent", smooth=False)
    m.box((0.002, 0, H * 0.31), (r * 1.7, r * 1.3, H * 0.16), "handle", 0.003 if lod == 0 else 0)
    if lod < 2:
        m.cylinder((r * 0.7, 0, H * 0.32), (r * 1.25, 0, H * 0.32), 0.0035, "accent", 6)
    return a


def _chest(y, z, side, room, stiff=0.0):
    """Point of the reference torso `room` metres outside its surface; `stiff` flattens the curve, as a hard plate does."""
    f = min(0.812, z / REFERENCE["h"] + 0.72)
    w, df, db = torso_at(REFERENCE, f * (1 - stiff) + 0.725 * stiff)
    rx, w = (df + db) / 2 + room, w + room + 0.10 * stiff
    return (df - db) / 2 + side * rx * max(0.0, 1 - abs(y / w) ** 2.35) ** (1 / 2.35), y, z


def _panel(m, outline, side, room, thick, role, n, stiff=0.0, edge=0.004):
    """A padded panel on the chest or back. `outline` lists (half width, z) from the bottom up; the rim is rounded over `edge`."""
    rows = []
    for k, (half, z) in enumerate(outline):
        ys = [half * (2 * i / n - 1) for i in range(n + 1)]
        rim = k in (0, len(outline) - 1)
        out = [_chest(y, z, side, room + thick * (0.55 if rim else 0.62 if i in (0, n) else 1.0), stiff) for i, y in enumerate(ys)]
        rows.append(out + [_chest(y, z, side, room - 0.004, stiff) for y in ys[::-1]])
    m.loft(rows, role, smooth=True)


def _pouch(m, y, z, side, room, size, role, lod, flap=None, stiff=0.0, tip=None):
    """A pouch of (width, height, depth) sewn to the panel, with a lid or with something looking out of its top."""
    a, b = _chest(y - 0.01, z, side, room, stiff), _chest(y + 0.01, z, side, room, stiff)
    turn = math.atan2(b[1] - a[1], b[0] - a[0]) - math.pi / 2
    x, _, _ = _chest(y, z, side, room, stiff)
    w, h, d = size
    nx, ny = side * math.cos(turn), side * math.sin(turn)
    m.box((x + nx * d * 0.42, y + ny * d * 0.42, z), (d, w, h), role, 0.007 if lod == 0 else 0, rot_z=turn, taper=(0.86, 0.96))
    if lod:
        return
    if tip:
        m.box((x + nx * d * 0.42, y + ny * d * 0.42, z + h / 2 + 0.008), (d * 0.52, w * 0.70, 0.030), tip, 0.003, rot_z=turn)
    if flap:
        m.box((x + nx * d * 0.50, y + ny * d * 0.50, z + h * 0.34), (d * 1.02, w * 1.05, h * 0.34), flap, 0.004, rot_z=turn)


def armour(spec, lod):
    """Vest over the reference torso. The origin is on the spine at chest height.

    A soft shell closes around the body; panels, rows of webbing and pouches lie on it. `plates` adds stiff front and back panels with rounded
    corners and padded upper arms, `strap` a loop at the back by which others can pull the wearer away.
    """
    a, m, g, _ = start(spec, lod, "vest")
    seg, k, n = (24, 14, 8)[lod], g["thickness"], ((6 if g.get("plates") else 8), 4, 2)[lod]
    hard, room = bool(g.get("plates")), 0.018 + 0.55 * k
    carrier = hard or g.get("strap")
    r, f = torso_rings(REFERENCE, g["low"], 0.812, (12, 7, 4)[lod], seg, room)
    m.loft([[(x, y, z - CHEST) for x, y, z in q] for q in r], lambda q, i: "side" if 0 <= q < len(f) - 1 and carrier else "shell")
    low, stiff = (g["low"] - 0.72) * REFERENCE["h"], 0.45 if hard else 0.20
    top = 0.118
    body = [(0.128, low + 0.006), (0.140, low + 0.016), (0.146, low + 0.070), (0.144, 0.010), (0.128, 0.050), (0.104, 0.090), (0.096, top - 0.008), (0.086, top)]
    if lod:
        body = [body[i] for i in ((0, 2, 3, 5, 7) if lod == 1 else (0, 3, 7))]
    for side in (1, -1):
        _panel(m, body, side, room, 0.014 + (0.010 if hard else 0.0), "shell", n, stiff)
        if hard:  # the plate shows through its cover
            _panel(m, [(0.092, -0.115), (0.106, -0.100), (0.108, 0.020), (0.076, 0.082), (0.066, 0.090)][:: 1 if lod < 2 else 2], side, room + 0.020, 0.009, "plate", max(2, n - 2), stiff)
    face = room + 0.014 + (0.019 if hard else 0.0)
    if lod < 2:
        rows = 5 if lod == 0 else 2
        for side in (1, -1):
            for i in range(rows):  # webbing
                z = low + 0.045 + (0.155 if rows > 2 else 0.110) * i / (rows - 1)
                half = 0.126 if not hard else 0.100
                _panel(m, [(half, z - 0.0085), (half, z + 0.0085)], side, face - 0.001, 0.0030, "webbing", (3 if hard else 4) if lod == 0 else 2, stiff)
        count = g.get("pouches", 3)
        wide = min(0.074, 0.250 / count)
        for i in range(count):
            y = (i - (count - 1) / 2) * (wide + 0.005)
            _pouch(m, y, low + 0.076, 1, face, (wide, 0.104, 0.032), "pouch", lod, tip="trim" if abs(i - (count - 1) / 2) <= 1 else None, flap=None if abs(i - (count - 1) / 2) <= 1 else "pouch", stiff=stiff)
        if carrier:
            _pouch(m, -0.052, low + 0.186, 1, face, (0.076, 0.062, 0.022), "pouch", lod, flap="pouch", stiff=stiff)
            _pouch(m, 0.062, low + 0.180, 1, face, (0.052, 0.090, 0.028), "pouch", lod, tip="trim", stiff=stiff)
            if not g.get("collar"):
                _pouch(m, 0.0, low + 0.130, -1, face, (0.150, 0.150, 0.040), "pouch", lod, flap="pouch", stiff=stiff)
        for i in range(max(0, g.get("upper", 0) - 2)):
            _pouch(m, 0.004 + 0.040 * i, low + 0.200, 1, face, (0.030, 0.050, 0.020), "pouch", lod, stiff=stiff)
        for s in (1, -1):  # padded straps over the shoulder, with buckles in front
            x, _, _ = _chest(s * 0.074, top - 0.020, 1, room + 0.014, stiff)
            m.box((x, s * 0.074, top - 0.020), (0.010, 0.040, 0.026), "trim", 0.003 if lod == 0 else 0, rot_z=s * 0.30)
        if g.get("strap"):
            x = _chest(0, 0.106, -1, room + 0.010, stiff)[0]
            m.beam((x - 0.020, -0.050, 0.112), (x - 0.020, 0.050, 0.112), 0.010, "accent", 0.020)
            for y in (-0.050, 0.050):
                m.beam((x - 0.020, y, 0.112), (x + 0.012, y, 0.104), 0.010, "accent", 0.020)
        _panel(m, [(0.092, 0.058), (0.092, 0.102)], -1, room + 0.014 + (0.010 if hard else 0), 0.0035, "band", 4, stiff)
        _panel(m, [(0.052, 0.072), (0.052, 0.098)], 1, room + 0.014 + (0.010 if hard else 0), 0.0035, "band", 4, stiff)
    if hard:
        for s in (1, -1):  # padding over the upper arm, open underneath
            rows = []
            for z, q, cut in ((-0.085, 0.066, 0.9), (-0.080, 0.072, 1.0), (-0.030, 0.079, 1.0), (0.012, 0.072, 1.0), (0.034, 0.050, 1.0), (0.040, 0.020, 1.0)):
                rows.append([(x, max(y * s, 0.168) * s, z0) for x, y, z0 in ring(-0.004, s * 0.190, 0.112 + z, q * cut, q * 0.70 * cut, (8, 8, 6)[lod], 0.9)])
            m.loft(rows if lod == 0 else rows[1::2], "shell")
        if g.get("collar"):
            m.loft([[(x, y, z - CHEST) for x, y, z in ring(-0.008, 0, z * 1.75, x, x * 1.02, seg, 1)] for z, x in ((0.800, 0.112), (0.840, 0.104), (0.846, 0.098))], "shell")
    return a


#: height fraction from chin -> half width, face depth, back depth, as on the characters
SKULL = [(0.30, 0.325, 0.385, 0.35), (0.42, 0.345, 0.375, 0.41), (0.52, 0.350, 0.365, 0.44), (0.66, 0.350, 0.385, 0.455), (0.80, 0.315, 0.335, 0.42), (0.91, 0.225, 0.225, 0.31), (1.0, 0.03, 0.03, 0.06)]


def skull(f, pad):
    w, d, e = (interpolate([(p[0], p[i]) for p in SKULL], f) * HEAD + pad for i in (1, 2, 3))
    return (d - e) / 2, (d + e) / 2, w


def _brim(t, low, ears):
    """Lower edge of a helmet at azimuth `t`, as a height fraction: brow in front, cut up over the ears, down behind."""
    c = math.cos(t)
    ear = math.exp(-((abs(t) - 1.62) / 0.42) ** 2)
    front, back = 0.735, low - 0.04
    base = front + (back - front) * (0.5 - 0.5 * math.tanh((c + 0.42) * 5.0))
    return base + (ears - base) * ear


def helmet(spec, lod):
    """Shell with a cut-away face; the origin is the centre of the head."""
    a, m, g, _ = start(spec, lod, "helmet")
    seg, n, pad = (28, 16, 9)[lod], (9, 5, 3)[lod], g["pad"]
    low, visor = g["low"], g.get("visor")
    ears = 0.40 if visor else 0.665
    at = [((2 * math.pi * i / seg + math.pi) % (2 * math.pi)) - math.pi for i in range(seg)]

    def shell(grow, t, f):
        cx, rx, w = skull(f, pad + grow)
        c, q = math.cos(t), math.sin(t)
        return cx + rx * math.copysign(abs(c) ** 0.95, c), w * math.copysign(abs(q) ** 0.95, q), (f - 0.5) * HEAD + (pad + grow) * max(0, (f - 0.72) / 0.28)

    edge = [_brim(t, low, ears) for t in at]
    rows = [[shell(g0, t, e + d) for t, e in zip(at, edge)] for g0, d in ((-0.012, 0.012), (0.0, 0.0))]
    for k in range(1, n + 1):
        u = 1 - (1 - k / n) ** 1.55
        rows.append([shell(0.0, t, e + (1.0 - e) * u) for t, e in zip(at, edge)])
    m.loft(rows, "shell")
    if lod < 2:  # edge trim
        m.loft([[shell(g0, t, e + d) for t, e in zip(at, edge)] for g0, d in ((-0.006, -0.012), (0.0035, -0.008), (0.0035, 0.024), (-0.002, 0.030))], "trim")
    if g.get("ridge"):
        m.loft([[(x, y, (0.5 + 0.002) * HEAD + pad + h) for x, y in ((0.05, 0.010), (-0.09, 0.014), (-0.09, -0.014), (0.05, -0.010))] for h in (-0.030, 0.0005)], "accent", smooth=False)
    if visor:
        t = [math.radians(v) for v in ((-76, -57, -38, -19, 0, 19, 38, 57, 76) if lod == 0 else (-72, -36, 0, 36, 72) if lod < 2 else (-65, 0, 65))]
        cx, rx, w = skull(0.55, pad + 0.022)
        rows = []
        for z, q in ((-0.090, 0.006), (-0.040, 0.013), (0.010, 0.012), (0.044, 0.002)):
            rows.append([(cx + (rx + q) * math.cos(v), (w + q) * math.sin(v), z) for v in t] + [(cx + (rx + q - 0.004) * math.cos(v), (w + q - 0.004) * math.sin(v), z) for v in t[::-1]])
        m.loft(rows if lod < 2 else rows[::3], "visor")
        if lod < 2:
            for v0, v1 in zip(t, t[1:]):  # frame along the upper edge
                m.beam((cx + (rx + 0.002) * math.cos(v0), (w + 0.002) * math.sin(v0), 0.046), (cx + (rx + 0.002) * math.cos(v1), (w + 0.002) * math.sin(v1), 0.046), 0.008, "trim", 0.012)
            for s in (1, -1):
                m.cylinder((0.004, s * (0.345 * HEAD + pad), 0.040), (0.004, s * (0.345 * HEAD + pad + 0.026), 0.040), 0.019, "trim", 12 if lod == 0 else 8)
    elif lod < 2:
        side = 0.350 * HEAD + pad
        for s in (1, -1):  # rail along the side with its rounded ends, and a hearing guard under it
            pts = [shell(0.004, s * v, f) for v, f in ((0.86, 0.80), (1.20, 0.775), (1.57, 0.765), (2.00, 0.745), (2.36, 0.70))]
            for p, q in zip(pts, pts[1:]):
                m.beam(p, q, 0.009, "accent", 0.018)
            y = 0.350 * HEAD + 0.012
            m.cylinder((-0.010, s * (y - 0.010), -0.012), (-0.010, s * (y + 0.016), -0.012), 0.034, "trim", 14 if lod == 0 else 8, radius_b=0.029)
            m.beam((-0.010, s * (y + 0.010), 0.018), shell(0.002, s * 1.62, 0.745), 0.010, "trim", 0.006)
            if lod == 0:
                m.cylinder((-0.010, s * (y + 0.014), -0.012), (-0.010, s * (y + 0.020), -0.012), 0.018, "accent", 10)
        p, q = shell(0.004, 0.0, 0.83), shell(0.004, 0.0, 0.92)
        m.beam(p, q, 0.040, "accent", 0.008)  # mounting plate
        m.beam((p[0] + 0.004, 0, p[2] + 0.004), (q[0] + 0.006, 0, q[2] - 0.004), 0.018, "trim", 0.010)
        if lod == 0:
            p = shell(0.006, math.pi, 0.80)
            m.box((p[0], 0, p[2]), (0.022, 0.070, 0.034), "trim", 0.005)
            for s in (1, -1):
                p, q = shell(0.001, s * 0.62, 0.93), shell(0.001, s * 2.30, 0.93)
                m.beam(p, q, 0.022, "webbing", 0.004)
    if lod < 2:
        y = 0.352 * HEAD
        for s in (1, -1):  # four-point strap meeting below the ear, then a cup at the chin
            joint = (0.012, s * (y - 0.004), -0.062)
            m.beam((0.034, s * (y + 0.004), 0.030), joint, 0.004, "strap", 0.014)
            m.beam((-0.050, s * (y - 0.006), 0.020), joint, 0.004, "strap", 0.014)
            m.beam(joint, (0.052, s * 0.030, -0.112), 0.004, "strap", 0.014)
        m.beam((0.052, -0.032, -0.112), (0.052, 0.032, -0.112), 0.022, "strap", 0.008)
    return a


def shield(spec, lod):
    """Held on the left forearm: the origin is the arm behind the plate."""
    a, m, g, _ = start(spec, lod, "shield")
    n = (10, 6, 4)[lod]
    x = 0.075
    if g.get("round"):
        r, seg = g["round"], (28, 16, 9)[lod]
        rows = [(0.0, 1.0), (0.010, 1.0), (0.030, 0.72), (0.042, 0.38), (0.046, 0.04)]
        m.loft([[(x + d, r * q * math.cos(t), r * q * math.sin(t)) for t in (2 * math.pi * i / seg for i in range(seg))] for d, q in rows], lambda k, i: "frame" if k in (-1, 0) else "plate", smooth=True)
        m.cylinder((x + 0.03, 0, 0), (x + 0.060, 0, 0), r * 0.20, "accent", seg // 2 + 2, radius_b=r * 0.12)
    elif g.get("folds"):  # flat leaves that fold on top of each other
        W, H, z0, n = g["width"], g["height"], g.get("drop", -0.62), g["folds"]
        w = W / 3
        leaf = lambda y0, x0, y1, x1, za, zb, role, thick=0.010: m.loft([[(x0, y0, z), (x1, y1, z), (x1 - thick, y1, z), (x0 - thick, y0, z)] for z in (za, zb)], role, smooth=False)
        for k in range(n):
            za, zb = z0 + H * k / n, z0 + H * (k + 1) / n - 0.001
            leaf(-w / 2, x + 0.05, w / 2, x + 0.05, za, zb, "plate")
            for s in (1, -1):
                y0, y1 = sorted((s * (w / 2 + 0.0008), s * W / 2))
                e = lambda y: x + 0.05 - (abs(y) - w / 2) * 0.32
                leaf(y0, e(y0), y1, e(y1), za, zb, "plate")
        if lod < 2:
            for k in range(1, n):
                m.box((x + 0.054, 0, z0 + H * k / n - 0.004), (0.012, w * 0.96, 0.022), "handle")
            m.box((x + 0.056, 0, z0 + H * 0.80), (0.006, w * 0.62, H * 0.10), "lens")
            m.box((x + 0.056, 0, z0 + H * 0.52), (0.005, w * 0.70, 0.050), "accent")
    else:
        W, H, bow, z0 = g["width"], g["height"], g.get("bow", 0.09), g.get("drop", -0.62)
        ys = [W * (i / n - 0.5) for i in range(n + 1)]
        depth = lambda y: x + bow * (1 - (2 * y / W) ** 2)

        def sheet(za, zb, role, out=0.0, thick=0.008, span=ys):
            m.loft([[(depth(y) + out, y, z) for y in span] + [(depth(y) + out - thick, y, z) for y in span[::-1]] for z in (za, zb)], role, smooth=False)

        cut = z0 + H * 0.66, z0 + H * 0.84
        sheet(z0, cut[0], "plate")
        sheet(cut[1], z0 + H, "plate")
        sheet(cut[0], cut[1], "lens", span=ys[1:-1], thick=0.006)
        for q in (ys[:2], ys[-2:]):
            sheet(cut[0], cut[1], "plate", span=q)
        sheet(z0 + H * 0.20, z0 + H * 0.29, "accent", 0.003, 0.006)
        if lod < 2:
            sheet(z0 - 0.006, z0 + 0.016, "frame", 0.004, 0.018)
            sheet(z0 + H - 0.016, z0 + H + 0.006, "frame", 0.004, 0.018)
    if lod < 2:
        for y in (-0.055, 0.075):  # arm straps
            m.box((x - 0.012, y, 0), (0.050, 0.030, 0.105), "handle", 0.008 if lod == 0 else 0)
    return a


def eyewear(spec, lod):
    a, m, g, _ = start(spec, lod, "goggles")
    t = [math.radians(v) for v in ((-70, -46, -23, 0, 23, 46, 70) if lod < 2 else (-65, 0, 65))]
    cx, rx, w = skull(0.52, 0.012)
    band = lambda za, zb, role, q, thick: m.loft([[(cx + (rx + q) * math.cos(v), (w + q) * math.sin(v), z) for v in t] + [(cx + (rx + q - thick) * math.cos(v), (w + q - thick) * math.sin(v), z) for v in t[::-1]] for z in (za, zb)], role, smooth=False)
    band(-0.020, 0.026, "lens", 0.010, 0.010)
    band(0.022, 0.032, "frame", 0.013, 0.016)
    band(-0.026, -0.016, "frame", 0.013, 0.016)
    if lod < 2:
        seg = 16
        cx, rx, w = skull(0.52, 0.018)
        rows = [[(x, y, z) for x, y, z in ring(cx, 0, dz, rx + q, w + q, seg, 0.95)] for dz, q in ((-0.006, 0), (0.012, 0))]
        m.loft([[(min(x, 0.055), y, z) for x, y, z in q] for q in rows], "strap", smooth=False)
    return a


def respirator(spec, lod):
    """Full-face mask: a soft face piece with one wide window (or two), a cup over the mouth and filters at the side or in front."""
    a, m, g, seg = start(spec, lod, "respirator")
    s = max(8, seg)
    twin = g.get("twin")
    t = [math.radians(v) for v in ((-78, -60, -40, -20, 0, 20, 40, 60, 78) if lod == 0 else (-74, -37, 0, 37, 74) if lod == 1 else (-65, 0, 65))]

    def at(v, f, q):
        cx, rx, w = skull(f, 0.011 + q)
        nose = 0.012 * math.exp(-(((f - 0.40) / 0.16) ** 2) - (v / 0.42) ** 2)
        return cx + (rx + nose) * math.cos(v), w * math.sin(v), (f - 0.5) * HEAD

    def shell(rows, role, thick, narrow=1.0):
        m.loft([[at(v * narrow * k, f, q) for v in t] + [at(v * narrow * k, f, q - thick) for v in t[::-1]] for f, q, k in rows], role)

    rows = [(0.085, 0.002, 0.42), (0.13, 0.006, 0.66), (0.26, 0.007, 0.86), (0.44, 0.007, 1.0), (0.60, 0.007, 1.0), (0.735, 0.005, 0.88), (0.755, 0.000, 0.82)]
    shell(rows if lod == 0 else rows[::2] if lod == 1 else rows[::3], "body", 0.012)
    shell([(0.455, 0.008, 0.90), (0.475, 0.012, 1.0), (0.665, 0.012, 1.0), (0.690, 0.008, 0.90)][:: 1 if lod < 2 else 3], "lens", 0.006, 0.74)
    x, z = at(0, 0.27, 0.004)[0], (0.27 - 0.5) * HEAD
    m.loft([[(x + d, q * 0.040 * math.cos(v), z + q * 0.034 * math.sin(v)) for v in (2 * math.pi * i / s for i in range(s))] for d, q in ((-0.020, 1.10), (0.006, 1.0), (0.024, 0.74), (0.028, 0.40))], "trim" if "trim" in a.livery else "strap")
    if twin:
        for y in (1, -1):
            m.cylinder((x + 0.000, y * 0.034, z - 0.008), (x + 0.020, y * 0.072, z - 0.018), 0.030, "filter", s)
            if lod < 2:
                m.cylinder((x + 0.0195, y * 0.071, z - 0.0178), (x + 0.0215, y * 0.075, z - 0.0188), 0.024, "accent", s)
    else:
        m.cylinder((x + 0.004, 0.030, z - 0.006), (x + 0.036, 0.074, z - 0.018), 0.034, "filter", s)
        if lod < 2:
            m.cylinder((x + 0.0355, 0.0733, z - 0.0178), (x + 0.0375, 0.076, z - 0.0186), 0.027, "accent", s)
    if lod < 2:
        for y in (1, -1):
            for f0, f1 in ((0.66, 0.72), (0.36, 0.40)):
                p = at(y * 1.30, f0, 0.004)
                cx, rx, w = skull(f1, 0.014)
                q = (cx - 0.02, y * w, (f1 - 0.5) * HEAD)
                e = (cx - rx * 0.86, y * w * 0.50, (f1 - 0.5) * HEAD)
                m.beam(p, q, 0.0035, "strap", 0.014)
                m.beam(q, e, 0.0035, "strap", 0.014)
    return a


def handset(spec, lod):
    a, m, g, seg = start(spec, lod)
    H, W, D = g["height"], g["width"], g["depth"]
    b = 0.005 if lod == 0 else 0
    m.box((0, 0, 0), (D, W, H), "body", b)
    m.cylinder((0, W * 0.32, H / 2 - 0.004), (0, W * 0.32, H / 2 + g["aerial"]), 0.0055, "handle", max(5, seg // 2), radius_b=0.0035)
    if lod < 2:
        m.box((D / 2, 0, H * 0.18), (0.004, W * 0.70, H * 0.22), "lens")
        m.box((D / 2, 0, -H * 0.18), (0.004, W * 0.74, H * 0.34), "handle", 0.0015)
        m.cylinder((0, -W * 0.22, H / 2 - 0.002), (0, -W * 0.22, H / 2 + 0.014), 0.008, "accent", seg)
        m.box((0, W / 2, 0.01), (D * 0.5, 0.005, H * 0.24), "accent")
    return a


def body_camera(spec, lod):
    a, m, g, seg = start(spec, lod)
    s = g["size"]
    m.box((0, 0, 0), (0.026, s, s * g.get("tall", 1.3)), "body", 0.006 if lod == 0 else 0)
    m.cylinder((0.010, 0, s * 0.30), (0.019, 0, s * 0.30), s * 0.26, "handle", max(8, seg))
    if lod < 2:
        m.cylinder((0.017, 0, s * 0.30), (0.0205, 0, s * 0.30), s * 0.17, "lens", seg)
        m.box((0.013, 0, -s * 0.34), (0.004, s * 0.5, s * 0.12), "accent")
    return a


def restraints(spec, lod):
    a, m, g, _ = start(spec, lod)
    n = (16, 10, 6)[lod]
    for s in (1, -1):
        c, r = s * 0.046, 0.034
        # A ring with a rectangular section
        verts = [(q * 0.006, c + p * math.cos(t), p * math.sin(t)) for t in (2 * math.pi * i / n for i in range(n)) for p, q in ((r, 1), (r, -1), (r - 0.007, -1), (r - 0.007, 1))]
        faces = [(4 * i + k, 4 * i + (k + 1) % 4, 4 * ((i + 1) % n) + (k + 1) % 4, 4 * ((i + 1) % n) + k) for i in range(n) for k in range(4)]
        m.add(verts, faces, "metal")
        m.box((0, c, -r - 0.004), (0.014, 0.030, 0.018), "metal", 0.003 if lod == 0 else 0)
    m.beam((0, -0.014, 0), (0, 0.014, 0), 0.007, "metal")
    return a


def flashlight(spec, lod):
    a, m, g, seg = start(spec, lod)
    L = g["length"]
    s = max(6, seg)
    m.cylinder((-L * 0.45, 0, 0), (L * 0.35, 0, 0), 0.0135, "body", s)
    m.cylinder((L * 0.34, 0, 0), (L * 0.46, 0, 0), 0.0140, "body", s, radius_b=0.0215)
    m.cylinder((L * 0.455, 0, 0), (L * 0.55, 0, 0), 0.0215, "body", s)
    if lod < 2:
        m.cylinder((L * 0.548, 0, 0), (L * 0.555, 0, 0), 0.0180, "glow", s)
        m.box((L * 0.12, 0, 0.0135), (0.022, 0.010, 0.006), "accent")
    if lod == 0:
        for i in range(4):
            m.cylinder((-L * 0.36 + i * 0.022, 0, 0), (-L * 0.36 + i * 0.022 + 0.010, 0, 0), 0.0148, "handle", s)
    return a


def bag(spec, lod):
    """Soft case with a carrying handle; the origin is the handle, the case hangs below."""
    a, m, g, _ = start(spec, lod)
    D, W, H = g["depth"], g["width"], g["height"]
    b = 0.022 if lod == 0 else 0.012 if lod == 1 else 0
    m.box((0, 0, -0.035 - H / 2), (D, W, H), "body", b, taper=(0.88, 0.94))
    if lod < 2:
        m.beam((0, -W * 0.20, -0.032), (0, -W * 0.13, 0.0), 0.018, "handle", 0.010)
        m.beam((0, W * 0.20, -0.032), (0, W * 0.13, 0.0), 0.018, "handle", 0.010)
        m.beam((0, -W * 0.14, 0), (0, W * 0.14, 0), 0.020, "handle", 0.012)
        m.box((D / 2 - 0.002, 0, -0.035 - H * 0.62), (0.030, W * 0.72, H * 0.52), "pocket", b * 0.5)
        m.box((D / 2 + 0.008, 0, -0.035 - H * 0.17), (0.008, W * 0.8, 0.022), "band")
    if g.get("emblem"):  # two leaves: an invented sign for care, not one of the protected emblems
        x, z = D / 2 + 0.013, -0.035 - H * 0.62
        for s in (1, -1):
            leaf = [(0.004, -0.040), (0.040, -0.008), (0.046, 0.034), (0.010, 0.014)]
            m.loft([[(x + d, s * y, z + v) for y, v in leaf] for d in (-0.006, 0.006)], "accent", smooth=False)
    if g.get("rope"):
        n = (12, 8, 5)[lod]
        for i in range((4, 3, 2)[lod]):  # coils strapped to the outside
            r = 0.115 - 0.006 * i
            verts = [(D / 2 + 0.030 + 0.022 * i + 0.010 * u, p * math.cos(t), -0.035 - H * 0.5 + p * 1.15 * math.sin(t)) for t in (2 * math.pi * k / n for k in range(n)) for u, p in ((1, r), (-1, r), (-1, r - 0.030), (1, r - 0.030))]
            m.add(verts, [(4 * k + q, 4 * k + (q + 1) % 4, 4 * ((k + 1) % n) + (q + 1) % 4, 4 * ((k + 1) % n) + q) for k in range(n) for q in range(4)], "rope", True)
    if g.get("mast"):
        m.cylinder((-D * 0.2, W * 0.36, -0.05), (-D * 0.2, W * 0.36, g["mast"]), 0.007, "handle", 6, radius_b=0.004)
        if g.get("vane") and lod < 2:
            m.cylinder((-D * 0.2, W * 0.36, g["mast"] - 0.01), (-D * 0.2, W * 0.36, g["mast"] + 0.06), 0.018, "accent", 8)
    if g.get("panel") and lod < 2:
        m.box((D / 2 + 0.006, 0, -0.035 - H * 0.40), (0.014, W * 0.60, H * 0.30), "lens")
        for i in range(3):
            m.cylinder((D / 2, (i - 1) * 0.06, -0.035 - H * 0.72), (D / 2 + 0.020, (i - 1) * 0.06, -0.035 - H * 0.72), 0.013, "accent", 8)
    return a


def binoculars(spec, lod):
    a, m, g, seg = start(spec, lod)
    s = max(6, seg)
    for y in (0.033, -0.033):
        m.cylinder((-0.055, y, 0), (0.030, y, 0), 0.020, "body", s)
        m.cylinder((0.028, y, 0), (0.085, y, 0), 0.023, "body", s, radius_b=0.029)
        if lod < 2:
            m.cylinder((0.084, y, 0), (0.087, y, 0), 0.024, "lens", s)
            m.cylinder((-0.070, y, 0), (-0.054, y, 0), 0.022, "handle", s)
    m.box((0.0, 0, 0.004), (0.060, 0.040, 0.018), "body", 0.003 if lod == 0 else 0)
    if lod < 2:
        m.cylinder((-0.02, 0, 0.012), (0.012, 0, 0.012), 0.010, "accent", s)
    return a


def robot(spec, lod):
    """Tracked survey robot with an arm and a sensor head. It looks and measures; it carries no weapon."""
    a, m, g, seg = start(spec, lod)
    L, W = g["length"], g["width"]
    b = 0.02 if lod == 0 else 0
    s = (12, 8, 5)[lod]
    m.box((0, 0, 0.23), (L * 0.80, W * 0.60, 0.20), "body", b, taper=(0.9, 0.9))
    for y in (1, -1):
        rows = []
        for v in (y * W * 0.33, y * W * 0.50):
            rows.append([(L * 0.36 + 0.13 * math.cos(t), v, 0.13 + 0.13 * math.sin(t)) for t in (math.pi * (i / s - 0.5) for i in range(s + 1))] + [(-L * 0.36 - 0.13 * math.cos(t), v, 0.13 - 0.13 * math.sin(t)) for t in (math.pi * (i / s - 0.5) for i in range(s + 1))])
        m.loft(rows, "track", smooth=False)
        if lod < 2:
            for x in (-0.34, -0.12, 0.12, 0.34):
                m.cylinder((x * L, y * W * 0.49, 0.13), (x * L, y * W * 0.53, 0.13), 0.075, "wheel", s)
    m.cylinder((-L * 0.16, 0, 0.32), (-L * 0.16, 0, 0.40), 0.075, "handle", s)
    m.beam((-L * 0.16, 0, 0.38), (L * 0.06, 0, 0.74), 0.055, "body")
    m.beam((L * 0.06, 0, 0.74), (L * 0.42, 0, 0.62), 0.045, "body")
    m.box((L * 0.46, 0, 0.61), (0.13, 0.15, 0.10), "accent", b * 0.6)
    if lod < 2:
        m.cylinder((L * 0.06, -0.045, 0.74), (L * 0.06, 0.045, 0.74), 0.042, "handle", s)
        for y in (0.038, -0.038):
            m.cylinder((L * 0.46 + 0.060, y, 0.615), (L * 0.46 + 0.075, y, 0.615), 0.024, "lens", s)
        m.cylinder((-L * 0.34, W * 0.18, 0.31), (-L * 0.34, W * 0.18, 0.78), 0.006, "handle", 5)
        m.cylinder((-L * 0.34, -W * 0.18, 0.32), (-L * 0.34, -W * 0.18, 0.40), 0.032, "amber", s)
        m.box((L * 0.40, 0, 0.27), (0.02, W * 0.34, 0.05), "glow")
    return a


def headset(spec, lod):
    """Ear cups under a helmet, with a short boom in front of the mouth. The origin is the centre of the head."""
    a, m, g, seg = start(spec, lod, "headset")
    s = max(6, seg)
    w = 0.350 * HEAD
    for y in (1, -1):
        m.cylinder((-0.006, y * (w - 0.004), -0.016), (-0.006, y * (w + 0.026), -0.016), 0.036, "body", s, radius_b=0.029)
        if lod < 2:
            m.cylinder((-0.006, y * (w + 0.025), -0.016), (-0.006, y * (w + 0.030), -0.016), 0.016, "accent", s)
    n = (12, 7, 4)[lod]
    t = [math.pi * i / n for i in range(n + 1)]
    rows = [[(x, (w + 0.018) * math.cos(v), 0.004 + (0.56 * HEAD) * math.sin(v)) for x in (-0.034, -0.050)] + [(x, (w + 0.012) * math.cos(v), 0.004 + (0.56 * HEAD - 0.006) * math.sin(v)) for x in (-0.050, -0.034)] for v in t]
    m.loft(rows, "handle", smooth=False)
    if lod < 2:
        m.beam((0.012, w + 0.014, -0.030), (0.092, w - 0.030, -0.066), 0.006, "handle", 0.006)
        m.cylinder((0.086, w - 0.024, -0.064), (0.104, w - 0.046, -0.068), 0.009, "body", max(6, seg // 2))
    return a


def optic(spec, lod):
    """Two short tubes on a hinge above the eyes, worn on the front of a helmet and turned up when nobody needs them."""
    a, m, g, seg = start(spec, lod, "optic")
    s = max(6, seg)
    x = 0.385 * HEAD + 0.030
    m.box((x + 0.004, 0, 0.078), (0.026, 0.046, 0.034), "body", 0.004 if lod == 0 else 0)
    m.beam((x + 0.012, 0, 0.086), (x + 0.050, 0, 0.106), 0.022, "handle", 0.014)
    for y in (0.031, -0.031):
        a0, a1 = (x + 0.034, y, 0.104), (x + 0.070, y, 0.158)
        m.cylinder(a0, a1, 0.0185, "body", s, radius_b=0.0215)
        if lod < 2:
            m.cylinder(a1, tuple(q + d for q, d in zip(a1, (0.0022, 0, 0.0033))), 0.0165, "lens", s)
    m.box((x + 0.052, 0, 0.128), (0.022, 0.050, 0.020), "handle", 0.003 if lod == 0 else 0)
    return a


def drone(spec, lod):
    """Small aircraft with four rotors and a camera underneath. It looks; it carries nothing else."""
    a, m, g, seg = start(spec, lod)
    R, r = g["span"], g["rotor"]
    b = 0.012 if lod == 0 else 0
    m.box((0, 0, 0.05), (R * 0.62, R * 0.40, 0.055), "body", b, taper=(0.86, 0.80))
    m.box((-R * 0.03, 0, 0.088), (R * 0.36, R * 0.24, 0.026), "accent", b * 0.5)
    for x in (1, -1):
        for y in (1, -1):
            hub = (x * R * 0.5, y * R * 0.5, 0.075)
            m.beam((x * R * 0.20, y * R * 0.14, 0.055), hub, 0.022, "handle", 0.016)
            m.cylinder((hub[0], hub[1], 0.055), (hub[0], hub[1], 0.098), 0.018, "body", max(6, seg // 2))
            m.cylinder((hub[0], hub[1], 0.099), (hub[0], hub[1], 0.101), r, "disc", (18, 12, 7)[lod])
            if lod < 2:
                m.beam((hub[0], hub[1], 0.055), (hub[0] * 1.04, hub[1] * 1.04, 0.0), 0.010, "handle", 0.010)
            m.box((hub[0] * 1.02, hub[1] * 1.02, 0.050), (0.018, 0.018, 0.010), "port" if y > 0 else "starboard")
    m.cylinder((R * 0.20, 0, 0.004), (R * 0.31, 0, 0.004), 0.028, "handle", max(6, seg))
    if lod < 2:
        m.cylinder((R * 0.309, 0, 0.004), (R * 0.318, 0, 0.004), 0.020, "lens", max(6, seg))
        m.box((R * 0.22, 0, 0.032), (0.026, 0.060, 0.022), "handle")
    return a


def scout(spec, lod):
    """Low robot on four wheels, light enough to be carried. A lens and a lamp at both ends; no arm and no weapon."""
    a, m, g, seg = start(spec, lod)
    L, W, r = g["length"], g["width"], g["wheel"]
    b = 0.012 if lod == 0 else 0
    s = (18, 11, 7)[lod]
    m.box((0, 0, r * 1.05), (L * 0.78, W * 0.56, r * 0.80), "body", b, taper=(0.86, 0.86))
    for x in (1, -1):
        for y in (1, -1):
            c = (x * (L / 2 - r), y * W * 0.29)
            m.cylinder((c[0], c[1], r), (c[0], y * W * 0.50, r), r, "tyre", s)
            if lod < 2:
                m.cylinder((c[0], y * W * 0.495, r), (c[0], y * W * 0.508, r), r * 0.52, "wheel", s)
            if lod == 0:
                for k in range(8):
                    t = math.pi * k / 4
                    m.box((c[0] + r * math.cos(t), y * W * 0.395, r + r * math.sin(t)), (0.012, W * 0.19, 0.012), "tyre")
        if lod < 2:
            m.box((x * L * 0.375, 0, r * 1.10), (0.012, W * 0.30, r * 0.36), "lens")
            m.box((x * L * 0.372, 0, r * 0.78), (0.012, W * 0.24, r * 0.14), "glow")
    m.beam((-L * 0.18, 0, r * 1.80), (L * 0.18, 0, r * 1.80), 0.020, "accent", 0.014)
    for x in (1, -1):
        m.beam((x * L * 0.18, 0, r * 1.82), (x * L * 0.24, 0, r * 1.36), 0.018, "accent", 0.012)
    if lod < 2:
        m.cylinder((-L * 0.28, W * 0.17, r * 1.4), (-L * 0.28, W * 0.17, r * 3.2), 0.004, "handle", 5)
    return a


GENERATORS = {f"equipment_{f.__name__}": f for f in (sidearm, long_arm, baton, canister, armour, helmet, shield, eyewear, respirator, handset, body_camera, restraints, flashlight, bag, binoculars, robot, headset, optic, drone, scout)}
