# SPDX-License-Identifier: Apache-2.0
"""Measures characters: proportions against published anthropometry, deformation in motion, blend shapes and geometry defects.

`python -m CityAssets people` prints the table that Documentation/CHARACTERS.md reports.
"""
from __future__ import annotations

import math

import numpy as np

from ..core.field import cast
from ..core.skeleton import ANIMATIONS, FINGERS, grounded, hand_pose
from .hands import NAMES, RADIUS, Hand
from .head import GENES, Head

#: measure -> (low, high). Lengths as fractions of stature sit around Drillis and Contini (1966); girths in metres cover roughly the 1st to 99th percentile
#: of adult surveys for the range of builds used here. They catch implausible bodies; they do not certify a likeness to any population.
RANGES = {
    "head_height": (0.120, 0.140), "shoulder_height": (0.785, 0.835), "upper_arm": (0.165, 0.195), "forearm": (0.135, 0.157), "hand": (0.098, 0.116), "hip_height": (0.500, 0.545), "knee_height": (0.270, 0.300), "ankle_height": (0.035, 0.055),
    "shoulder_width": (0.205, 0.285), "chest_girth": (0.78, 1.32), "waist_girth": (0.58, 1.25), "hip_girth": (0.80, 1.32), "neck_girth": (0.29, 0.48), "thigh_girth": (0.42, 0.78), "calf_girth": (0.29, 0.47), "upper_arm_girth": (0.22, 0.42), "wrist_girth": (0.13, 0.20),
}


def girth(field, centre, normal=(0, 0, 1), reach=0.40, n=120):
    """Length of tape around a limb or the trunk: the convex outline, as a tape bridges hollows."""
    d = np.asarray(normal, float) / np.linalg.norm(normal)
    u = np.cross(d, (0.0, 1.0, 0.0) if abs(d[1]) < 0.9 else (1.0, 0, 0))
    u /= np.linalg.norm(u)
    v = np.cross(d, u)
    a = 2 * np.pi * np.arange(n) / n
    ray = np.cos(a)[:, None] * u + np.sin(a)[:, None] * v
    r = cast(field, np.broadcast_to(centre, ray.shape), ray, reach, samples=40)
    p = sorted(zip((r * np.cos(a)).tolist(), (r * np.sin(a)).tolist()))
    half = lambda pts: [pts[i] for i in _hull(pts)]
    hull = half(p)[:-1] + half(p[::-1])[:-1]
    return sum(math.dist(hull[i], hull[i - 1]) for i in range(len(hull)))


def _hull(p):
    out = []
    for i, c in enumerate(p):
        while len(out) > 1 and (p[out[-1]][0] - p[out[-2]][0]) * (c[1] - p[out[-2]][1]) - (p[out[-1]][1] - p[out[-2]][1]) * (c[0] - p[out[-2]][0]) <= 0:
            out.pop()
        out.append(i)
    return out


def proportions(bd):
    sk, h, k = bd.skeleton, bd.h, bd.k
    at = {b: np.array(p) for b, p in sk.head.items()}
    gap = lambda a, b: float(np.linalg.norm(at[a] - at[b]))
    arm = at["lowerarm_l"] - at["upperarm_l"]
    fore = at["hand_l"] - at["lowerarm_l"]
    along = lambda a, d, t: a + d * t
    left = lambda f: (lambda p: np.maximum(f(p), 0.002 - p[:, 1]))
    # With the arm hanging, the deltoid stands about its own radius outside the joint.
    wide = at["upperarm_l"][1] + float(cast(bd.arm, (at["upperarm_l"] + arm * 0.2)[None], np.array([np.cross((1.0, 0, 0), arm / np.linalg.norm(arm))]), 0.12)[0])
    out = {
        "head_height": 0.2275 * k ** 0.55 * (0.965 + 0.045 * bd.p["frame"]) / h, "shoulder_height": at["upperarm_l"][2] / h, "upper_arm": gap("upperarm_l", "lowerarm_l") / h, "forearm": gap("lowerarm_l", "hand_l") / h, "hand": 0.108,
        "hip_height": at["thigh_l"][2] / h, "knee_height": at["calf_l"][2] / h, "ankle_height": at["foot_l"][2] / h, "shoulder_width": 2 * wide / h,
        "chest_girth": girth(bd.trunk, (0, 0, 0.72 * h)), "waist_girth": girth(bd.trunk, (0, 0, 0.625 * h)), "hip_girth": girth(bd.trunk, (0, 0, 0.51 * h)), "neck_girth": _neck(bd),
        "thigh_girth": girth(left(bd.leg), along(at["thigh_l"], at["calf_l"] - at["thigh_l"], 0.30), at["calf_l"] - at["thigh_l"], 0.16), "calf_girth": girth(left(bd.leg), along(at["calf_l"], at["foot_l"] - at["calf_l"], 0.28), at["foot_l"] - at["calf_l"], 0.13),
        "upper_arm_girth": girth(bd.arm, along(at["upperarm_l"], arm, 0.5), arm, 0.12), "wrist_girth": girth(bd.arm, along(at["lowerarm_l"], fore, 0.97), fore, 0.08), "mass": bd.mass,
    }
    return {n: float(x) for n, x in out.items()}


def _neck(bd):
    """Around the middle of the neck, below the jaw, without the slope of the shoulders."""
    hd = Head(bd, "measure", {g: 0.0 for g in GENES})
    return girth(hd.field, (-0.020, 0, -0.028), (0.18, 0, 1.0), 0.11) * hd.scale


def implausible(bd):
    m = proportions(bd)
    bad = [f"{n} {m[n]:.3f} is outside {lo} to {hi}" for n, (lo, hi) in RANGES.items() if not lo <= m[n] <= hi]
    if abs(m["mass"] - bd.p["weight"]) > 0.02 * bd.p["weight"]:
        bad.append(f"weighs {m['mass']:.1f} kg instead of {bd.p['weight']}")
    return bad


def triangles(mesh, caps=False):
    """Triangulated faces; `caps` includes the large hidden polygons that close hems."""
    return np.array([(f[0], f[i], f[i + 1]) for f in mesh.faces if caps or len(f) < 9 for i in range(1, len(f) - 1)])


def _rims(part):
    """Open rims, such as a sleeve's end inside the shoulder: directed edges, each with the number of its rim, so that volume can be measured as if capped."""
    count = {}
    for f in part.faces:
        for i in range(len(f)):
            e = (f[i - 1], f[i])
            count[e] = count.get(e, 0) + 1
    edges = [e for e in count if (e[1], e[0]) not in count]
    root = {}

    def find(i):
        while root.setdefault(i, i) != i:
            i = root[i]
        return i
    for a, b in edges:
        root[find(a)] = find(b)
    names = {n: k for k, n in enumerate(sorted({find(a) for a, _ in edges}))}
    return np.array([(a, b, names[find(a)]) for a, b in edges], int).reshape(-1, 3)


def volume(v, full, rims):
    """Signed volume of triangles, with every open rim closed by a fan around its middle."""
    six = np.einsum("ij,ij->i", v[full[:, 0]], np.cross(v[full[:, 1]], v[full[:, 2]])).sum()
    for k in range(rims[:, 2].max() + 1 if len(rims) else 0):
        a, b = v[rims[rims[:, 2] == k, 0]], v[rims[rims[:, 2] == k, 1]]
        six += np.einsum("ij,ij->i", b, np.cross(a, np.broadcast_to(a.mean(0), a.shape))).sum()
    return float(six / 6)


def _areas(v, t):
    n = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])
    return n / 2, np.linalg.norm(n, axis=1) / 2


def through_hat(asset, above=0.62):
    """How far, in metres, the head or hair stands out of the hat, along rays from the middle of the head. Only the top of the head counts."""
    parts = {p.name: p for p in asset.parts}
    hat = parts["headwear"]
    v, t = np.array(hat.verts), triangles(hat, caps=True)
    points = np.concatenate([np.array(parts[n].verts) for n in ("head", "hair") if n in parts])
    lo, hi = points[:, 2].min(), points[:, 2].max()
    crown = points[points[:, 2] > lo + above * (hi - lo)]
    centre = np.array((crown[:, 0].mean(), crown[:, 1].mean(), crown[:, 2].min()))
    crown = crown[crown[:, 2] > centre[2] + 0.5 * (hi - centre[2])]
    d = crown - centre
    a, b, c = (v[t[:, i]] - centre for i in range(3))
    # Solve for the ray meeting each triangle: d * s = a + (b - a) * u + (c - a) * w
    e, f = b - a, c - a
    n = np.cross(e, f)
    down = d @ n.T
    with np.errstate(divide="ignore", invalid="ignore"):
        s = (a * n).sum(1) / down
        q = d[:, None] * s[..., None] - a
        nn = (n * n).sum(1)
        u, w = (np.cross(q, f) * n).sum(2) / nn, (np.cross(e, q) * n).sum(2) / nn
        s = np.where((u >= -1e-6) & (w >= -1e-6) & (u + w <= 1 + 1e-6) & (s > 0), s, 0).max(1)
    return float(np.max((1 - s) * np.linalg.norm(d, axis=1)))


#: limits for `deformation`: change of volume, stretch of the 99th percentile edge, share of area folded over
MOTION = {"volume": (0.85, 1.12), "stretch99": 3.2, "collapsed": 0.03}


def torn(measured):
    """Problems in the result of `deformation`."""
    out = []
    for name, m in measured.items():
        if not MOTION["volume"][0] < m["volume"] < MOTION["volume"][1]:
            out.append(f"{name} keeps {m['volume']:.2f} of its volume in {m['clip']}")
        out += [f"{name}: {k} is {m[k]:.3f}, limit {MOTION[k]}" for k in ("stretch99", "collapsed") if m[k] > MOTION[k]]
    return out


def deformation(asset, parts=("top", "arms", "bottom", "shoes", "head"), clips=tuple(ANIMATIONS), phases=4):
    """Worst change of volume per part, stretch of edges and share of area that folds over, across the animation clips."""
    sk, out = asset.skeleton, {}
    for part in asset.parts:
        if part.name not in parts:
            continue
        rest, t = np.array(part.verts), triangles(part)
        full, rims = triangles(part, caps=True), _rims(part)
        before = volume(rest, full, rims)
        e = np.unique(np.sort(np.concatenate((t[:, :2], t[:, 1:], t[:, ::2])), axis=1), axis=0)
        length = np.linalg.norm(rest[e[:, 0]] - rest[e[:, 1]], axis=1)
        e, length = e[length > 0.002], length[length > 0.002]
        _, a0 = _areas(rest, t)
        worst = {"volume": 1.0, "stretch99": 1.0, "collapsed": 0.0, "clip": "rest"}
        for c in clips:
            for i in range(phases):
                v = sk.skin(part, grounded(sk, c, i / phases))
                ratio = volume(v, full, rims) / before
                s = np.percentile(np.linalg.norm(v[e[:, 0]] - v[e[:, 1]], axis=1) / length, 99)
                _, a = _areas(v, t)
                crushed = float(a0[a < 0.15 * a0].sum() / a0.sum())
                if abs(ratio - 1) > abs(worst["volume"] - 1):
                    worst["volume"], worst["clip"] = ratio, c
                worst["stretch99"], worst["collapsed"] = max(worst["stretch99"], float(s)), max(worst["collapsed"], crushed)
        out[part.name] = worst
    return out


def _between(a, b, c, d):
    """Shortest distance between two line pieces, sampled finely."""
    t = np.linspace(0, 1, 25)[:, None]
    return float(np.linalg.norm((a + (b - a) * t)[:, None] - (c + (d - c) * t)[None], axis=2).min())


def hand_contact(bd, pose):
    """How far the thumb and fingers of the left hand sink into each other and into the palm in a pose from HANDS, in millimetres.
    Skin gives way by a few millimetres where fingers rest on each other; more than that would be seen as one passing through the other."""
    hand, sk = Hand(bd), bd.skeleton
    mats = sk.matrices(hand_pose(pose, "l") if pose else {})
    bones = {}
    for n in NAMES:
        for i in (1, 2, 3):
            b = f"{n}_0{i}_l"
            r = RADIUS[n] * hand.lean * (1.0, 0.94, 0.90)[i - 1]
            head, tail = (hand.local((mats[b] @ np.append(p, 1))[:3]) for p in (sk.head[b], sk.tail[b]))
            bones[n, i] = (head, tail - (tail - head) / np.linalg.norm(tail - head) * r * (i == 3), r)
    thumb = max(bones["thumb", i][2] + bones[f, j][2] - _between(*bones["thumb", i][:2], *bones[f, j][:2]) for i in (2, 3) for f in FINGERS for j in (1, 2, 3))
    beside = max(bones[a, i][2] + bones[b, j][2] - _between(*bones[a, i][:2], *bones[b, j][:2]) for a, b in zip(FINGERS, tuple(FINGERS)[1:]) for i in (2, 3) for j in (2, 3))
    tips = np.stack([bones[n, 3][1] for n in FINGERS])
    palm = float((np.array([bones[n, 3][2] for n in FINGERS]) - hand.palm(tips)).max())
    return {k: max(0.0, v) * hand.L * 1000 for k, v in (("thumb", thumb), ("beside", beside), ("palm", palm))}


def defects(asset):
    """Counts of slivers, zero-area faces, loose vertices and non-manifold edges."""
    zero = sliver = loose = shared = total = 0
    for p in asset.parts:
        v, t = np.array(p.verts), triangles(p)
        _, a = _areas(v, t)
        l = np.stack([np.linalg.norm(v[t[:, i]] - v[t[:, i - 1]], axis=1) for i in range(3)], 1).max(1)
        zero += int((a < 1e-11).sum())
        sliver += int((a < 0.01 * l * l).sum())
        total += len(t)
        loose += len(v) - len({i for f in p.faces for i in f})
        e = np.concatenate([np.array([(f[i], f[i - 1]) for i in range(len(f))]) for f in p.faces])
        _, n = np.unique(np.sort(e, axis=1), axis=0, return_counts=True)
        shared += int((n > 2).sum())
    return {"triangles": total, "zero_area": zero, "slivers": sliver, "loose": loose, "non_manifold": shared}


def eye_exposure(asset, shape=None, n=26):
    """Area of the left eye seen from straight ahead, in square millimetres, by finding what each of n x n rays meets first."""
    head = next(p for p in asset.parts if p.name == "head")
    v = np.array(head.verts) + (head.morphs[shape] if shape else 0)
    kind = np.array([r == "eye" for f, r in zip(head.faces, head.roles) if len(f) < 9 for _ in range(len(f) - 2)])
    t = triangles(head)
    ball = v[t[kind]].reshape(-1, 3)
    ball = ball[ball[:, 1] > 0]
    c, r = (ball.max(0) + ball.min(0)) / 2, 0.018
    a = v[t]
    near = (np.abs(a[..., 1:] - c[1:]).min(1) < r).all(1) & (a[..., 0].max(1) > c[0] - 0.004)
    a, kind = a[near], kind[near]
    g = np.linspace(-r, r, n)
    first, seen = np.full((n, n), -9.0), np.zeros((n, n), bool)
    Y, Z = np.meshgrid(c[1] + g, c[2] + g, indexing="ij")
    for q, eye in zip(a, kind):
        (x0, y0, z0), (x1, y1, z1), (x2, y2, z2) = q
        d = (y1 - y0) * (z2 - z0) - (y2 - y0) * (z1 - z0)
        if abs(d) < 1e-14:
            continue
        s = ((Y - y0) * (z2 - z0) - (y2 - y0) * (Z - z0)) / d
        u = ((y1 - y0) * (Z - z0) - (Y - y0) * (z1 - z0)) / d
        x = np.where((s >= 0) & (u >= 0) & (s + u <= 1), x0 + s * (x1 - x0) + u * (x2 - x0), -9.0)
        seen = np.where(x > first, eye, seen)
        first = np.maximum(first, x)
    return float(seen.sum() * (2 * r / (n - 1)) ** 2 * 1e6)
