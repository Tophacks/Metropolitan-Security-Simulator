# SPDX-License-Identifier: Apache-2.0
"""Bare arms and legs, and footwear."""
from __future__ import annotations

import math

import numpy as np

from ..core.field import cast, cone, ellipsoid, settle, smin, smooth
from .cloth import Wear, limb_grid, panel, wrap


def bare_arms(m, bd, lod, t0, t1=1.92):
    wear = Wear(bd, "arm", 0.0, 0)
    for side in "lr":
        G = limb_grid([f"upperarm_{side}", f"lowerarm_{side}"], bd.skeleton, wear, t0, t1, (22, 12, 6)[lod], (20, 12, 7)[lod], 0.12 * bd.k)
        wrap(m, G, "skin", lambda p: bd.weights(p, "arm"), inward=0.004)


def bare_legs(m, bd, lod, t0, t1):
    for side in "lr":
        G = limb_grid([f"thigh_{side}", f"calf_{side}"], bd.skeleton, Wear(bd, "leg", 0.0, 0, side=1 if side == "l" else -1), t0, t1, (26, 14, 7)[lod], (22, 14, 8)[lod], 0.14 * bd.k)
        wrap(m, G, "skin", lambda p: bd.weights(p, "leg"), inward=0)


STYLES = {  # shaft height as a fraction of stature, room over the leg, sole thickness, toe height, toe width, heel block
    "oxford": dict(top=0.052, sole=0.012, heel=0.024, toe=0.022, wide=0.040, long=0.205),
    "trainers": dict(top=0.054, sole=0.026, heel=0.030, toe=0.026, wide=0.043, long=0.200),
    "boots": dict(top=0.150, sole=0.022, heel=0.032, toe=0.030, wide=0.045, long=0.204),
    "heavy_boots": dict(top=0.205, sole=0.026, heel=0.034, toe=0.034, wide=0.050, long=0.210),
}


def footwear(m, bd, lod, style="oxford"):
    k, h, sk, s = bd.k, bd.h, bd.skeleton, STYLES[style]
    slim = 0.90 + 0.12 * bd.p["frame"]

    def bones(p):
        out = []
        for w, q in zip(bd.weights(p, "leg"), p):
            t = float(smooth(0.088 * k, 0.128 * k, q[0])) * float(smooth(0.075, 0.060, q[2]))
            d = dict(w)
            for a in list(d):
                if a.startswith("foot") and t > 0.004:
                    d["ball" + a[4:]] = d[a] * t
                    d[a] *= 1 - t
            for a in [a for a in d if not a.startswith(("foot", "ball", "calf"))]:
                d.pop(a)
            total = sum(d.values())
            out.append(tuple((a, v / total) for a, v in d.items() if v > 0))
        return out

    for side, y in (("l", 1), ("r", -1)):
        hy = sk.head[f"foot_{side}"][1]
        out = 0.10 * y  # toes point slightly outward
        base = np.array((0.0, hy, 0.0))
        turn = np.array([[math.cos(out), -math.sin(out), 0], [math.sin(out), math.cos(out), 0], [0, 0, 1]])
        toe, wide, long = s["toe"], s["wide"] * slim, s["long"]
        sole = s["sole"]

        def field(p):
            q = (p - base) @ turn / k
            z = q[:, 2] - sole
            v = np.stack((q[:, 0], q[:, 1] * y, z), 1)
            # Inner edge is straighter than the outer edge.
            v[:, 1] = v[:, 1] - 0.006 * smooth(0.02, 0.12, v[:, 0]) + 0.010 * smooth(0.13, 0.20, v[:, 0])
            d = ellipsoid(v, (-0.034, 0, 0.026), (0.040, 0.034 * slim, 0.046))
            d = smin(d, ellipsoid(v, (0.030, 0.002, 0.024), (0.080, 0.036 * slim, 0.040)), 0.03)
            d = smin(d, ellipsoid(v, (long - 0.092, 0, 0.012), (0.090, wide, toe + 0.010)), 0.03)
            d = smin(d, cone(v, (0.070, 0, 0.022), (-0.008, 0, 0.082), 0.026, 0.036 * slim), 0.03)
            if s["top"] > 0.06:
                up = np.stack((p[:, 0], p[:, 1], p[:, 2]), 1)
                d = smin(d * k, np.maximum.reduce([bd.leg(up) - 0.007, 0.045 * h - p[:, 2], 0.004 - p[:, 1] * y]), 0.03 * k) / k
            else:
                d = smin(d, cone(v, (-0.014, 0, 0.040), (-0.014, 0, 0.12), 0.041 * slim, 0.040 * slim), 0.02)
            return d * k

        cols = (34, 20, 10)[lod]
        top = s["top"] * h
        zs = np.concatenate((np.linspace(sole + 0.001, 0.075, (12, 7, 4)[lod]) * k, np.linspace(0.085 * k, top, (10, 5, 2)[lod])[0 if top > 0.10 * k else 99:]))
        if top < 0.10 * k:
            zs = np.append(zs, top)
        zs = np.sort(zs)
        a = 2 * np.pi * np.arange(cols) / cols
        D = np.stack((np.cos(a), np.sin(a), 0 * a), 1) @ turn.T
        rows = []
        for z in zs:
            cx = 0.045 + (-0.012 - 0.045) * float(smooth(0.045, 0.085, z / k))
            c = base + turn @ np.array((cx * k, 0, 0)) + np.array((0, 0, z))
            rows.append(c + D * cast(field, np.broadcast_to(c, D.shape), D, 0.20 * k, samples=20, steps=11)[:, None])
        G = np.stack(rows)
        if lod < 2:
            for _ in range(2):  # spread rows over the instep
                q = G.copy()
                q[1:-1] = (G[:-2] + G[2:]) / 2
                G = settle(field, (G * 0.5 + q * 0.5).reshape(-1, 3), 2).reshape(G.shape)
        wrap(m, G, "shoes", bones, inward=0.006, close=(False, True))
        # Welt and sole with a raised heel and arch
        c = base + turn @ np.array((0.045 * k, 0, 0))
        edge = G[0]
        d = edge - np.array((c[0], c[1], 0)) * np.array((1, 1, 0))
        d[:, 2] = 0
        r = np.linalg.norm(d, axis=1, keepdims=True)
        d = d / r
        flat = lambda grow, z: np.concatenate((c[None, :2] + d[:, :2] * (r + grow), np.broadcast_to(z, (cols,))[:, None]), 1)
        local = (edge - base) @ turn / k
        arch = 0.007 * k * np.exp(-(((local[:, 0] - 0.022) / 0.022) ** 2)) * (lod < 2)
        spring = 0.007 * k * smooth(0.13, 0.20, local[:, 0])
        rings = np.stack([flat(-0.010, arch + spring), flat(0.0015, arch * 0.8 + spring + 0.002), flat(0.0040, sole * k * 0.45 + spring * 0.7), flat(0.0040, sole * k * 0.95 + spring * 0.4), flat(0.0010, sole * k + 0.0035 + spring * 0.3), flat(-0.008, sole * k + 0.004)])
        if lod == 2:
            rings = rings[[1, 3, 5]]
        wrap(m, rings, "sole", bones, inward=0)
        if lod < 2:
            count = 5 if style == "oxford" else 6
            for i in range(count):
                t = i / (count - 1)
                hi = 0.030 if s["top"] < 0.06 else 0.075
                x0 = 0.088 - (0.050 if s["top"] < 0.06 else 0.075) * t
                z0 = sole + 0.052 + hi * t
                at = base + turn @ (np.array((x0, 0, z0)) * k)
                panel(m, field, at, turn @ np.array((0, 1.0, 0)), turn @ np.array((-0.6, 0, 0.8)), (0.034 * k, 0.0045), "laces", bones, 0.0030, (5, 2))
            if style != "trainers":  # toe cap seam
                panel(m, field, base + turn @ (np.array((long - 0.070, 0, sole + 0.055)) * k), turn @ np.array((0, 1.0, 0)), turn @ np.array((1.0, 0, -0.2)), (0.080 * k, 0.004), "shoes", bones, 0.0014, (9, 2))
