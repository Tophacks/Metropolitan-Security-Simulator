# SPDX-License-Identifier: Apache-2.0
"""People: a parametric body, a layered wardrobe and one skeleton shared by everybody.

Each garment is its own mesh bound to the same bones, so the engine can swap pieces between characters of the same body shape. Skin
hidden by clothing is not generated. Bone names follow the Unreal mannequin so that animation can be retargeted.
"""
from __future__ import annotations

import math

import numpy as np

from ..core.mesh import Asset, Mesh, interpolate
from ..core.skeleton import Skeleton, grounded, palm

COVER = {"shirt": 0.010, "jacket_closed": 0.016, "jacket": 0.020, "coat": 0.026}  # garment thickness at reference height, metres


def body(spec):
    """Resolve proportions. Everything scales with height; build affects girth only."""
    g = spec["geometry"]
    h = g["height"]
    return dict(h=h, girth=g["build"] * h / 1.75, sh=g["shoulders"], hip=g["hips"], belly=g["belly"])


def ring(cx, cy, z, rx, ry, seg, square=0.85):
    out = []
    for k in range(seg):
        t = 2 * math.pi * k / seg
        c, s = math.cos(t), math.sin(t)
        out.append((cx + rx * math.copysign(abs(c) ** square, c), cy + ry * math.copysign(abs(s) ** square, s), z))
    return out


#: height fraction -> half width, front depth, back depth (metres for a 1.75 m person of build 1)
TORSO = [
    (0.470, 0.120, 0.080, 0.085), (0.500, 0.166, 0.100, 0.118), (0.535, 0.172, 0.104, 0.122), (0.575, 0.158, 0.100, 0.100), (0.620, 0.144, 0.100, 0.086),
    (0.670, 0.152, 0.110, 0.094), (0.720, 0.170, 0.122, 0.106), (0.760, 0.182, 0.120, 0.112), (0.795, 0.180, 0.098, 0.106), (0.815, 0.152, 0.076, 0.092), (0.832, 0.092, 0.058, 0.074), (0.842, 0.064, 0.054, 0.066), (0.850, 0.056, 0.052, 0.062),
]


def torso_at(b, f):
    col = [interpolate([(r[0], r[i]) for r in TORSO], f) for i in (1, 2, 3)]
    w = col[0] * b["girth"] * (interpolate([(0.47, b["hip"]), (0.56, b["hip"]), (0.64, 1.0), (0.72, b["sh"]), (0.82, b["sh"]), (0.85, 1.0)], f))
    bulge = b["belly"] * 0.085 * math.exp(-(((f - 0.61) / 0.055) ** 2))
    return w + bulge * 0.4, col[1] * b["girth"] + bulge, col[2] * b["girth"]


def torso_rings(b, f0, f1, count, seg, extra, flare=0.0):
    rings, heights = [], []
    for k in range(count + 1):
        f = f0 + (f1 - f0) * k / count
        w, df, db = torso_at(b, max(f, 0.47))
        if f < 0.53:  # hanging hem of a jacket or coat
            w0, d0, b0 = torso_at(b, 0.53)
            w, df, db = max(w, w0) + flare * (0.53 - f), max(df, d0) + flare * (0.53 - f), max(db, b0) + flare * (0.53 - f)
        e = extra * (1.0 if f < 0.80 else max(0.3, 1 - (f - 0.80) / 0.07))
        rx, cx = (df + db) / 2 + e, (df - db) / 2
        rings.append(ring(cx, 0, f * b["h"], rx, w + e, seg))
        heights.append(f)
    return rings, heights


SPINE = [("pelvis", 0.545), ("spine_01", 0.605), ("spine_02", 0.670), ("spine_03", 0.745), ("neck_01", 0.848), ("head", 0.90)]


def spine_weights(f):
    """Blend between neighbouring spine bones by height."""
    if f <= SPINE[0][1]:
        return (("pelvis", 1.0),)
    for (a, fa), (c, fc) in zip(SPINE, SPINE[1:]):
        if f <= fc:
            t = (f - fa) / (fc - fa)
            t = t * t * (3 - 2 * t)
            return tuple((n, w) for n, w in ((a, 1 - t), (c, t)) if w > 1e-3)
    return (("head", 1.0),)


def hem_weights(f, y, b):
    """Cloth below the hips follows the thighs in part."""
    if f >= 0.53:
        return spine_weights(f)
    t = min(1.0, (0.53 - f) / 0.12) * 0.75
    left = min(1.0, max(0.0, 0.5 + y / (0.16 * b["girth"])))
    return tuple((n, w) for n, w in (("pelvis", 1 - t), ("thigh_l", t * left), ("thigh_r", t * (1 - left))) if w > 1e-3)


def limb(m, sk, chain, radii, role, seg, steps, extra=0.0, start=0.0, end=1.0, blend=0.10, first=None):
    """Tube along a chain of bones. `radii` is a list of (distance fraction, radius) over the whole chain."""
    pts = [sk.head[n] for n in chain] + [sk.tail[chain[-1]]]
    lens = [math.dist(a, c) for a, c in zip(pts, pts[1:])]
    total = sum(lens)
    cuts = [sum(lens[:i]) / total for i in range(len(lens) + 1)]
    ts = sorted({start + (end - start) * k / steps for k in range(steps + 1)} | {c + o for c in cuts[1:-1] for o in (-0.035, 0, 0.035) if start < c + o < end})
    rings, weights = [], []
    for t in ts:
        i = max(j for j in range(len(lens)) if cuts[j] <= t + 1e-9)
        u = (t - cuts[i]) / (cuts[i + 1] - cuts[i])
        p = [a + (c - a) * u for a, c in zip(pts[i], pts[i + 1])]
        d = [c - a for a, c in zip(pts[i], pts[i + 1])]
        near = min(range(1, len(cuts) - 1), key=lambda j: abs(cuts[j] - t), default=None)
        if near is not None and abs(cuts[near] - t) < 0.03:  # average direction at a joint so the tube does not pinch
            a, c = [[y - x for x, y in zip(pts[j], pts[j + 1])] for j in (near - 1, near)]
            la, lc = math.hypot(*a), math.hypot(*c)
            d = [x / la + y / lc for x, y in zip(a, c)]
        n = math.hypot(*d)
        d = [x / n for x in d]
        # Frame: X stays forward as far as possible.
        fx = [1 - d[0] * d[0], -d[0] * d[1], -d[0] * d[2]]
        n = math.hypot(*fx)
        fx = [x / n for x in fx]
        fy = [d[1] * fx[2] - d[2] * fx[1], d[2] * fx[0] - d[0] * fx[2], d[0] * fx[1] - d[1] * fx[0]]
        r = interpolate(radii, t) + extra
        rings.append([tuple(p[q] + r * (math.cos(a) * fx[q] + math.sin(a) * fy[q]) for q in range(3)) for a in (2 * math.pi * k / seg for k in range(seg))])
        w = {chain[i]: 1.0}
        for j in range(1, len(chain)):
            s = (t - cuts[j]) / blend
            if abs(s) < 0.5:
                w = {chain[j - 1]: 0.5 - s, chain[j]: 0.5 + s}
        if first and t < 0.10:
            s = max(0.0, 0.5 - t * 5)
            w = {first: s, chain[0]: 1 - s}
        weights += [tuple(w.items())] * seg
    m.loft(rings, role, bone=weights)
    return rings


def head_mesh(b, sk, lod, seg):
    """Head and neck. Sizes are fractions of the head height measured from chin to crown."""
    m = Mesh("head")
    h = b["h"]
    chin, top = 0.868 * h, h
    H = top - chin
    # height, half width, face depth, back depth
    prof = [(0.00, 0.15, 0.30, 0.02), (0.06, 0.22, 0.385, 0.12), (0.16, 0.285, 0.40, 0.25), (0.30, 0.325, 0.385, 0.35), (0.42, 0.345, 0.375, 0.41), (0.52, 0.350, 0.365, 0.44), (0.66, 0.350, 0.385, 0.455), (0.80, 0.315, 0.335, 0.42), (0.91, 0.225, 0.225, 0.31), (0.975, 0.115, 0.11, 0.17), (1.0, 0.03, 0.03, 0.06)]
    n = (16, 9, 5)[lod]
    rings = []
    for k in range(n + 1):
        f = 0.5 - 0.5 * math.cos(math.pi * k / n)
        w, d, e = (interpolate([(p[0], p[i]) for p in prof], f) * H for i in (1, 2, 3))
        rings.append(ring((d - e) / 2, 0, chin + f * H, (d + e) / 2, w, seg, 0.92))
    m.loft(rings, "skin", bone="head")
    nr = 0.052 * b["girth"] ** 0.7
    nk = [ring(-0.012, 0, z * h, nr * s, nr * s, seg, 1) for z, s in ((0.815, 1.25), (0.838, 1.04), (0.868, 0.98), (0.895, 0.95))]
    m.loft(nk, "skin", bone=[w for f in (0.815, 0.838, 0.868, 0.895) for w in [spine_weights(f)] * seg])
    if lod < 2:
        face = lambda f: interpolate([(p[0], p[2]) for p in prof], f) * H
        x = face(0.46)
        # Nose, eyes, brows, mouth and ears
        m.add([(x - 0.004, 0.009, chin + 0.56 * H), (x - 0.004, -0.009, chin + 0.56 * H), (x - 0.006, 0.017, chin + 0.34 * H), (x - 0.006, -0.017, chin + 0.34 * H), (x + 0.023, 0.007, chin + 0.365 * H), (x + 0.023, -0.007, chin + 0.365 * H), (x + 0.004, 0, chin + 0.57 * H)],
              [(0, 2, 4, 6), (1, 6, 5, 3), (6, 4, 5), (2, 3, 5, 4), (0, 1, 3, 2), (0, 6, 1)], "skin", True, "head")
        for s in (1, -1):
            y = s * 0.150 * H
            ex = face(0.50) - 0.0125
            m.box((ex, y, chin + 0.515 * H), (0.014, 0.028, 0.010), "eye_white", 0.003, bone="head", rot_z=s * 0.25)
            m.box((ex + 0.0045, y, chin + 0.515 * H), (0.008, 0.012, 0.0102), "eye", 0.002, bone="head")
            m.box((face(0.60) - 0.012, y * 1.05, chin + 0.60 * H), (0.018, 0.042, 0.008), "hair", 0.002, bone="head", rot_z=s * 0.28)
            m.box((-0.012, s * 0.355 * H, chin + 0.47 * H), (0.034, 0.016, 0.062), "skin", 0.006, bone="head", rot_z=s * 0.35)
        m.box((face(0.19) - 0.004, 0, chin + 0.195 * H), (0.010, 0.050, 0.009), "lips", 0.003, bone="head")
    return m, prof, chin, H


def hair_mesh(style, prof, chin, H, lod, seg):
    m = Mesh("hair")
    n = (9, 5, 3)[lod]
    pad = 0.012 if style != "scarf" else 0.017

    def cap(f0, back_only_below):
        """Shell over the skull; below the hairline the front points are pulled back to leave the face free."""
        rings = []
        for k in range(n + 1):
            f = f0 + (1.0 - f0) * k / n
            w, d, e = (interpolate([(p[0], p[i]) for p in prof], f) * H + pad for i in (1, 2, 3))
            r = ring((d - e) / 2, 0, chin + f * H + (pad if k == n else 0), (d + e) / 2, w, seg, 0.92)
            if f < back_only_below:
                limit = 0.02 if style != "scarf" else 0.045
                r = [(min(x, limit), y, z) for x, y, z in r]
            rings.append(r)
        m.loft(rings, "hair", bone="head")

    if style == "short":
        cap(0.34, 0.74)
    elif style == "bun":
        cap(0.30, 0.76)
        m.loft([ring(-0.115, 0, chin + H * 0.72 + z, r, r, max(6, seg // 2), 1) for z, r in ((-0.036, 0.010), (-0.024, 0.030), (0, 0.040), (0.024, 0.030), (0.036, 0.010))], "hair", bone="head")
    elif style in ("long", "scarf"):
        cap(0.20, 0.74)
        low = -0.42 if style == "long" else -0.52
        rings, bones = [], []
        for k in range(n + 1):
            f = 0.45 + (low - 0.45) * k / n
            w = (0.375 if style == "long" else 0.36 + 0.42 * max(0, -f)) * H + pad
            depth = 0.13 if style == "long" else 0.20
            cx = -0.055 if style == "long" else -0.012
            rings.append(ring(cx, 0, chin + f * H, (depth * 0.5 + 0.02 * k / n) if style == "long" else 0.085 + 0.035 * k / n, w * (1 - 0.10 * k / n if style == "long" else 1), seg, 0.9))
            bones += [spine_weights((chin + f * H) / (chin + H))] * seg
        if style == "long":
            m.loft(rings, "hair", bone=bones)
        else:  # drape around neck and shoulders, starting below the chin
            keep = [i for i in range(n + 1) if 0.45 + (low - 0.45) * i / n < 0.06]
            m.loft([rings[i] for i in keep], "hair", bone=[bones[i * seg] for i in keep for _ in range(seg)])
    return m


def headwear(style, prof, chin, H, lod, seg):
    m = Mesh("headwear")
    w = 0.352 * H + 0.020
    front, back = 0.385 * H + 0.018, 0.455 * H + 0.018
    cx, rx = (front - back) / 2, (front + back) / 2
    z = chin + 0.72 * H

    def dome(z0, height, grow=1.0, role="hat", n=(7, 4, 2)[lod]):
        m.loft([ring(cx, 0, z0 + height * math.sin(math.pi / 2 * k / n), rx * grow * math.cos(math.pi / 2 * k / n * 0.96), w * grow * math.cos(math.pi / 2 * k / n * 0.96), seg, 0.95) for k in range(n + 1)], role, bone="head")

    def disc(z0, r_front, r_back, r_side, thick, role="hat"):
        c, r = cx + (r_front - r_back) / 2, rx + (r_front + r_back) / 2
        m.loft([ring(c, 0, z0, r, w + r_side, seg, 0.95), ring(c, 0, z0 + thick, r, w + r_side, seg, 0.95)], role, smooth=False, bone="head")

    def peak(z0, reach, role):
        n = 8 if lod == 0 else 4
        a = [(cx + rx * 0.97 * math.cos(t), w * 0.97 * math.sin(t)) for t in [math.radians(-62 + 124 * k / n) for k in range(n + 1)]]
        o = [(x + reach * max(0.0, math.cos(math.radians(-62 + 124 * k / n) * 1.45)), y) for k, (x, y) in enumerate(a)]
        outline = a[::-1] + o
        m.loft([[(x, y, z0 - (x - cx - rx * 0.5) * 0.22 + dz) for x, y in outline] for dz in (0, 0.006)], role, smooth=False, bone="head")

    if style == "cap":
        dome(z, 0.30 * H + 0.016)
        peak(z + 0.012, 0.075, "hat")
    elif style == "peaked_cap":
        m.loft([ring(cx, 0, z, rx, w, seg, 0.95), ring(cx, 0, z + 0.036, rx, w, seg, 0.95)], "hat_band", smooth=False, bone="head")
        m.loft([ring(cx, 0, z + 0.034, rx, w, seg, 0.95), ring(cx - 0.004, 0, z + 0.066, rx + 0.026, w + 0.026, seg, 0.95), ring(cx - 0.006, 0, z + 0.078, rx + 0.020, w + 0.020, seg, 0.95), ring(cx - 0.010, 0, z + 0.088, rx * 0.5, w * 0.5, seg, 0.95)], "hat", bone="head")
        peak(z + 0.010, 0.058, "peak")
        if lod < 2:
            m.box((cx + rx + 0.012, 0, z + 0.050), (0.008, 0.026, 0.032), "badge", 0.003, bone="head")
    elif style == "beret":
        m.loft([ring(cx, 0, z + 0.004, rx, w, seg, 0.95), ring(cx, 0, z + 0.022, rx, w, seg, 0.95), ring(cx - 0.006, -0.016, z + 0.046, rx + 0.014, w + 0.022, seg, 0.95), ring(cx - 0.008, -0.022, z + 0.066, rx * 0.86, w * 0.9, seg, 0.95), ring(cx - 0.010, -0.022, z + 0.076, rx * 0.4, w * 0.4, seg, 0.95)], "hat", bone="head")
        if lod < 2:
            m.box((cx + rx * 0.93, 0.045, z + 0.034), (0.008, 0.022, 0.026), "badge", 0.003, bone="head", rot_z=0.35)
    elif style == "hard_hat":
        dome(z - 0.004, 0.30 * H + 0.030, 1.07)
        disc(z - 0.010, 0.034, 0.014, 0.014, 0.008)
        m.box((cx - 0.01, 0, z + 0.30 * H + 0.020), (0.16, 0.030, 0.018), "hat", 0.005, bone="head")
    elif style == "fire_helmet":
        dome(z - 0.018, 0.30 * H + 0.050, 1.13)
        disc(z - 0.024, 0.032, 0.070, 0.022, 0.010)
        m.box((cx - 0.01, 0, z + 0.30 * H + 0.026), (0.21, 0.022, 0.030), "hat", 0.005, bone="head")
        if lod < 2:
            m.box((cx + rx * 1.12, 0, z + 0.045), (0.014, 0.060, 0.066), "vest_band", 0.005, bone="head")
            m.loft([[(cx + rx * 1.13 * math.cos(t), w * 1.13 * math.sin(t), zz) for t in [math.radians(a) for a in (-55, -30, 0, 30, 55)]] + [(cx + (rx * 1.13 - 0.004) * math.cos(t), (w * 1.13 - 0.004) * math.sin(t), zz) for t in [math.radians(a) for a in (55, 30, 0, -30, -55)]] for zz in (z - 0.075, z - 0.02)], "glass", bone="head")
    return m


def hand(m, sk, side, role, lod, seg):
    """Palm, a slab of fingers and a thumb: readable at gameplay distance without a finger rig."""
    s = 1 if side == "l" else -1
    a, c = sk.head[f"hand_{side}"], sk.tail[f"hand_{side}"]
    ln = math.dist(a, c)
    d = [(q - p) / ln for p, q in zip(a, c)]
    n = max(6, seg // 2)
    up = [0.0, d[2] * s, -d[1] * s]  # across the back of the hand
    k = ln / 0.18
    rings = []
    for t, wide, thick in ((-0.05, 0.027, 0.024), (0.12, 0.036, 0.020), (0.40, 0.043, 0.018), (0.55, 0.041, 0.016), (0.85, 0.034, 0.012), (1.0, 0.020, 0.007)):
        rings.append([(a[0] + d[0] * ln * t + math.cos(q) * wide * k, a[1] + d[1] * ln * t + up[1] * math.sin(q) * thick * k, a[2] + d[2] * ln * t + up[2] * math.sin(q) * thick * k) for q in (2 * math.pi * i / n for i in range(n))])
    m.loft(rings, role, bone=f"hand_{side}")
    if lod < 2:
        base = [a[q] + d[q] * ln * 0.18 for q in range(3)]
        m.cylinder((base[0] + 0.024 * k, base[1], base[2]), (base[0] + 0.062 * k, base[1] + d[1] * 0.055 * k, base[2] + d[2] * 0.055 * k), 0.013 * k, role, 6, radius_b=0.008 * k, bone=f"hand_{side}")


def chest_panel(m, b, thick, k, n):
    """Shirt front and lapels laid over the chest: a V that opens toward the collar."""
    def surface(f, y, lift):
        w, df, db = torso_at(b, f)
        e = thick * (1.0 if f < 0.80 else max(0.3, 1 - (f - 0.80) / 0.07))
        c = min(1.0, abs(y) / (w + e))
        return ((df - db) / 2 + ((df + db) / 2 + e) * (1 - c ** 2.35) ** 0.425 + lift, y, f * b["h"])

    half = lambda f: interpolate([(0.625, 0.004), (0.72, 0.034), (0.80, 0.050), (0.838, 0.038)], f) * k
    fs = [0.625 + (0.838 - 0.625) * i / n for i in range(n + 1)]
    m.loft([[surface(f, half(f) * u, 0.004) for u in (-1, -0.5, 0, 0.5, 1)] + [surface(f, half(f) * u, -0.010) for u in (1, 0.5, 0, -0.5, -1)] for f in fs], "shirt", bone=[w for f in fs for w in [spine_weights(f)] * 10])
    for s in (1, -1):
        wide = lambda f: interpolate([(0.625, 0.004), (0.74, 0.030), (0.775, 0.034), (0.838, 0.012)], f) * k
        rings = [[surface(f, s * half(f), 0.009), surface(f, s * (half(f) + wide(f)), 0.009), surface(f, s * (half(f) + wide(f)), -0.004), surface(f, s * half(f), -0.004)] for f in fs]
        m.loft(rings, "top", smooth=False, bone=[w for f in fs for w in [spine_weights(f)] * 4])


REFERENCE = dict(h=1.75, girth=1.0, sh=1.0, hip=1.0, belly=0.0)


def mounts(b, sk, thick):
    """Where equipment sits. Items have X forward and Z up; the axes here turn them into the place where they are worn or held."""
    h, k = b["h"], b["h"] / 1.75
    same = np.eye(3)
    turned = np.diag((-1.0, -1.0, 1.0))
    down = np.array([(0, 0, 1), (0, 1, 0), (-1, 0, 0)], float)  # X points to the ground, Z to the front
    c, s = math.cos(math.radians(32)), math.sin(math.radians(32))
    slung = np.c_[(0, s, -c), (-1, 0, 0), (0, c, s)]  # flat against the body, pointing down to the left
    w, df, db = (x + thick for x in torso_at(b, 0.555))
    cw, cf, cb = (x + thick for x in torso_at(b, 0.72))
    rw, rf, rb = torso_at(REFERENCE, 0.72)
    fit = ((cf + cb) / (rf + rb + 0.020), cw / (rw + 0.010), k)
    size = (k, k, k)
    around = lambda deg, out: ((df - db) / 2 + ((df + db) / 2 + out) * math.cos(math.radians(deg)), (w + out) * math.sin(math.radians(deg)), 0.548 * h)
    out = {
        "hip_r": ("pelvis", around(-92, 0.040), down, size), "hip_l": ("pelvis", around(92, 0.045), down, size),
        "belt_l": ("pelvis", around(118, 0.045), down, size), "belt_l2": ("pelvis", around(70, 0.045), down, size),
        "belt_r": ("pelvis", around(-66, 0.045), same, size), "belt_back": ("pelvis", around(180, 0.030), same, size),
        "back_low": ("spine_01", (-db - 0.105, 0, 0.675 * h), turned, size),
        "chest": ("spine_02", ((cf - cb) / 2 - (rf - rb) / 2 * fit[0], 0, 0.72 * h), same, fit),
        "chest_front": ("spine_02", (cf + 0.085, -0.05 * k, 0.70 * h), slung, size),
        "back": ("spine_02", (-cb - 0.075, -0.06 * k, 0.765 * h), slung, size),
        "pack": ("spine_02", (-cb - 0.125, 0, 0.815 * h), turned, size), "back_flat": ("spine_02", (-cb + 0.040, 0, 0.76 * h), turned, size),
        "sternum": ("spine_03", (cf + 0.040, 0, 0.752 * h), same, size),
        "shoulder_l": ("spine_03", (cf * 0.86 + 0.040, 0.105 * k, 0.768 * h), same, size),
        "chest_r": ("spine_02", (cf + 0.075, 0, 0.668 * h), down, size),
        "head": ("head", (0, 0, 0.934 * h), same, size), "ground": ("root", (0.7, 0.8, 0), same, (1, 1, 1)),
    }
    for side in "rl":
        at, frame = palm(sk, side)
        out[f"hand_{side}"] = (f"hand_{side}", at, frame, size)
        out[f"grip_{side}"] = (f"hand_{side}", at, np.c_[(1, 0, 0), np.cross(-frame[:, 0], (1, 0, 0)), -frame[:, 0]], size)
        # The shield stands upright while its bearer holds the shield stance.
        a, e = np.array(sk.head[f"lowerarm_{side}"]), np.array(sk.head[f"hand_{side}"])
        out[f"forearm_{side}"] = (f"lowerarm_{side}", a + (e - a) * 0.6, sk.matrices(grounded(sk, "shield", 0.0))[f"lowerarm_{side}"][:3, :3].T, size)
    return out


def character(spec, lod):
    b = body(spec)
    h, gi = b["h"], b["girth"]
    o = spec["outfit"]
    gear = o.get("gear", [])
    sk = Skeleton.human(h, b["sh"] * (0.5 + 0.5 * spec["geometry"]["build"]), b["hip"])
    seg = (20, 12, 7)[lod]
    steps = (12, 7, 4)[lod]
    a = Asset(spec["id"], lod, [], livery=dict(spec.get("livery", {})), skeleton=sk)
    k = h / 1.75
    thick = COVER[o["top"]] * k

    top = Mesh("top")
    f0 = {"shirt": 0.505, "jacket_closed": 0.500, "jacket": 0.455, "coat": 0.36}[o["top"]]
    rings, fs = torso_rings(b, f0, 0.846, (18, 10, 6)[lod], seg, thick, 0.16 if o["top"] == "coat" else 0.10)
    weights = [hem_weights(f, p[1], b) for f, r in zip(fs, rings) for p in r]

    top.loft(rings, "top", bone=weights)
    if o["top"] == "jacket":
        chest_panel(top, b, thick, k, (12, 6, 3)[lod])
    arm = [(0.0, 0.034 * gi), (0.05, 0.049 * gi), (0.15, 0.054 * gi), (0.30, 0.047 * gi), (0.50, 0.039 * gi), (0.62, 0.041 * gi), (0.80, 0.033 * gi), (1.0, 0.025 * gi)]
    skin = Mesh("arms")
    for s in ("l", "r"):
        chain = [f"upperarm_{s}", f"lowerarm_{s}"]
        cut = 0.36 if o["sleeves"] == "short" else 0.98
        limb(top, sk, chain, arm, "top", seg, max(3, round(steps * cut)), thick * 0.8 + (0.004 if cut < 0.5 else 0), 0.0, cut, first=f"clavicle_{s}")
        if cut < 0.5:
            limb(skin, sk, chain, arm, "skin", seg, max(3, round(steps * 0.7)), 0, cut - 0.05, 1.0)
        hand(skin, sk, s, "glove" if "gloves" in gear else "skin", lod, seg)
    a.parts += [top, skin]

    legs = Mesh("bottom")
    hr, hs = torso_rings(b, 0.475, 0.585, 5 if lod == 0 else 3, seg, 0.006 * k)
    legs.loft(hr, "legs", bone=[w for f in hs for w in [spine_weights(f)] * seg])
    leg = [(0.0, 0.082 * gi), (0.10, 0.087 * gi), (0.30, 0.072 * gi), (0.50, 0.055 * gi), (0.62, 0.057 * gi), (0.80, 0.048 * gi), (0.97, 0.046 * gi), (1.0, 0.045 * gi)]
    for s in ("l", "r"):
        limb(legs, sk, [f"thigh_{s}", f"calf_{s}"], leg, "legs", seg, steps, 0.008 * k, 0.0, 0.985, first="pelvis")
    a.parts.append(legs)

    shoes = Mesh("shoes")
    boots = "boots" in gear
    for s in ("l", "r"):
        y = sk.head[f"foot_{s}"][1]
        L = 0.262 * k
        x0 = -0.075 * k
        rows = [(0.0, 0.020, 0.052), (0.05, 0.032, 0.070), (0.28, 0.036, 0.086 if boots else 0.078), (0.48, 0.042, 0.070), (0.70, 0.048, 0.052), (0.90, 0.040, 0.040), (1.0, 0.018, 0.026)]
        rr, bw = [], []
        for t, wide, tall in rows:
            wide, tall = wide * k * (1.08 if boots else 1), tall * k
            c = y + (0.010 if s == "l" else -0.010) * t * k
            x = x0 + L * t
            rr.append([(x, c - wide, 0.010), (x, c - wide * 0.9, 0.0), (x, c + wide * 0.9, 0.0), (x, c + wide, 0.010), (x, c + wide * 0.92, tall * 0.55), (x, c + wide * 0.50, tall), (x, c - wide * 0.50, tall), (x, c - wide * 0.92, tall * 0.55)])
            u = min(1.0, max(0.0, (t - 0.58) / 0.20))
            bw += [tuple((n, w) for n, w in ((f"foot_{s}", 1 - u), (f"ball_{s}", u)) if w > 1e-3)] * 8
        shoes.loft(rr, lambda q, i: "sole" if i in (0, 1, 2) else "shoes", bone=bw)
        limb(shoes, sk, [f"calf_{s}"], [(0, 0.05 * gi), (1, 0.043 * gi)], "shoes", max(6, seg // 2), 2, 0.014 if boots else 0, 0.62 if boots else 0.90, 1.04)
    a.parts.append(shoes)

    hd, prof, chin, H = head_mesh(b, sk, lod, seg)
    a.parts.append(hd)
    style = o.get("hair")
    if style:
        a.parts.append(hair_mesh(style, prof, chin, H, lod, seg))
    if o.get("headwear"):
        a.parts.append(headwear(o["headwear"], prof, chin, H, lod, seg))

    if o.get("vest"):
        v = Mesh("vest")
        hi = o["vest"] == "hi_vis"
        lo, up = (0.52, 0.825) if hi else (0.60, 0.815)
        r, f = torso_rings(b, lo, up, (12, 7, 4)[lod], seg, thick + (0.010 if hi else 0.024) * k)

        def band(q, i):
            mid = (f[q] + f[min(q + 1, len(f) - 1)]) / 2 if 0 <= q < len(f) else 0
            y = (r[max(q, 0)][i][1] + r[max(q, 0)][(i + 1) % seg][1]) / 2
            if not hi:
                return "vest"
            return "vest_band" if 0.585 < mid < 0.625 or (mid > 0.625 and 0.055 * k < abs(y) < 0.10 * k) else "vest"

        v.loft(r, band, bone=[w for q in f for w in [spine_weights(q)] * seg])
        if not hi and lod < 2:
            w, df, _ = torso_at(b, 0.655)
            for i in range(3):
                v.box((df + thick + 0.038 * k, (i - 1) * 0.072 * k, 0.645 * h), (0.030, 0.060 * k, 0.085 * k), "vest", 0.007, bone="spine_02")
        a.parts.append(v)

    kit = Mesh("gear")
    e = thick + (0.026 * k if o.get("vest") == "duty" else 0.012 * k if o.get("vest") else 0)
    if "belt" in gear:
        r, f = torso_rings(b, 0.548, 0.572, 1, seg, thick + 0.008)
        kit.loft(r, "belt", smooth=False, bone="pelvis")
        if lod < 2:
            w, df, db = torso_at(b, 0.56)
            for ang in (55, 90, 125, -60, -95, -130):
                t = math.radians(ang)
                x = (df - db) / 2 + ((df + db) / 2 + thick + 0.022) * math.cos(t)
                kit.box((x, (w + thick + 0.022) * math.sin(t), 0.548 * h), (0.030, 0.055, 0.085), "belt", 0.008, bone="pelvis", rot_z=t)
    if lod < 2:
        w, df, _ = torso_at(b, 0.745)
        if "badge" in gear:
            kit.box((df * 0.93 + e + 0.004, 0.085 * k, 0.745 * h), (0.010, 0.034, 0.042), "badge", 0.004, bone="spine_03", rot_z=0.32)
        if "radio" in gear:
            kit.box((df * 0.90 + e + 0.014, -0.085 * k, 0.752 * h), (0.030, 0.045, 0.085), "trim", 0.007, bone="spine_03", rot_z=-0.32)
            kit.cylinder((df * 0.90 + e + 0.010, -0.100 * k, 0.77 * h), (df * 0.90 + e + 0.008, -0.102 * k, 0.77 * h + 0.10), 0.0045, "trim", 6, bone="spine_03")
        if "tie" in gear or "lanyard" in gear:
            tie = "tie" in gear
            last = None
            for q in range(6):
                f = 0.822 - (0.20 if tie else 0.17) * q / 5
                fd = torso_at(b, f)[1] + (thick if f < 0.8 else thick * 0.6) + 0.006
                p = (fd, 0, f * h)
                if last:
                    for side in ((0,) if tie else (1, -1)):
                        g0, g1 = side * 0.045 * (6 - q) / 5 * k, side * 0.045 * (5 - q) / 5 * k
                        kit.beam((last[0], g0, last[2]), (p[0], g1, p[2]), (0.026 + 0.004 * q if tie else 0.008), "tie" if tie else "lanyard", 0.006)
                last = p
            if not tie:
                kit.box((last[0] + 0.004, 0, last[2] - 0.040), (0.006, 0.054, 0.080), "badge", bone=None)
            missing = len(kit.verts) - len(kit.bones)
            tail = kit.verts[len(kit.verts) - missing:]
            kit.bones += [spine_weights(z / h) for _, _, z in tail]
        if "bag" in gear:
            _, _, db = torso_at(b, 0.68)
            kit.box((-db - e - 0.075, 0, 0.685 * h), (0.15, 0.30 * k, 0.40 * k), "bag", 0.035, bone="spine_02")
            kit.box((-db - e - 0.155, 0, 0.66 * h), (0.03, 0.22 * k, 0.20 * k), "bag", 0.012, bone="spine_02")
            kit.box((-db - e - 0.152, 0, 0.735 * h), (0.012, 0.26 * k, 0.03), "vest_band", bone="spine_02")
        if "air_tank" in gear:
            _, _, db = torso_at(b, 0.68)
            c = -db - e - 0.075
            rows = [(0.585, 0.045), (0.595, 0.074), (0.61, 0.080), (0.745, 0.080), (0.765, 0.060), (0.775, 0.030)]
            kit.loft([ring(c, 0, f * h, r * k, r * k, max(8, seg // 2), 1) for f, r in rows], "works_yellow", bone="spine_02")
            kit.box((c + 0.055, 0, 0.68 * h), (0.03, 0.25 * k, 0.36 * k), "trim", 0.01, bone="spine_02")
    if "bands" in gear:
        for f in (0.50, 0.63):
            r, fs2 = torso_rings(b, f, f + 0.020, 1, seg, thick + 0.004, 0.16)
            kit.loft(r, "vest_band", smooth=False, bone=[hem_weights(q, p[1], b) for q, rr in zip(fs2, r) for p in rr])
        for s in ("l", "r"):
            limb(kit, sk, [f"upperarm_{s}", f"lowerarm_{s}"], arm, "vest_band", seg, 1, thick * 0.8 + 0.004, 0.84, 0.90)
            limb(kit, sk, [f"thigh_{s}", f"calf_{s}"], leg, "vest_band", seg, 1, 0.012, 0.80, 0.85)
    if kit.faces:
        a.parts.append(kit)
    a.mounts = mounts(b, sk, thick)
    return a


GENERATORS = {"character": character}
