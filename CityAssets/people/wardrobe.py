# SPDX-License-Identifier: Apache-2.0
"""Clothing, equipment and insignia. Each piece is a function that adds itself to the outfit, so any combination can be worn by any body."""
from __future__ import annotations

import math

import numpy as np

from ..core.field import bump, cast, gradient, noise, settle, smooth
from ..core.mesh import Mesh
from . import insignia
from .cloth import Wear, block, limb_grid, panel, patch, solid, solidify, trunk_grid, tube, wrap

FRONT, BACK = np.array((0.0, 1.0, 0.0)), np.array((0.0, -1.0, 0.0))
UP = np.array((0.0, 0.0, 1.0))

#: kind -> room over the body, lowest edge, neckline, collar, flare, amount of folds
TOPS = {
    "shirt": dict(ease=0.0075, lo=0.560, neck="shirt", collar="shirt", placket=True, pockets="flap"),
    "polo": dict(ease=0.0075, lo=0.560, neck="shirt", collar="shirt", placket="short"),
    "tshirt": dict(ease=0.0070, lo=0.500, neck="crew", collar="band", flare=0.006),
    "sweater": dict(ease=0.0130, lo=0.520, neck="crew", collar="band", under="shirt", hem="rib"),
    "jacket": dict(ease=0.0160, lo=0.455, neck="deep", collar="lapel", flare=0.004, under="shirt", pockets="low", buttons=2),
    "tunic": dict(ease=0.0140, lo=0.462, neck="high", collar="stand", flare=0.006, placket="hidden", pockets="flap", buttons=5),
    "parka": dict(ease=0.0270, lo=0.470, neck="high", collar="high", flare=0.010, placket="wide", pockets="low", folds=1.05),
    "coat": dict(ease=0.0210, lo=0.400, neck="deep", collar="lapel", flare=0.030, under="shirt", buttons=3, pockets="low", folds=1.3),
    "turnout": dict(ease=0.0290, lo=0.445, neck="high", collar="high", flare=0.016, placket="wide", pockets="low", folds=1.05),
    "coverall": dict(ease=0.0135, lo=0.560, neck="shirt", collar="shirt", placket=True, pockets="flap", folds=1.15),
    "base": dict(ease=0.0015, lo=0.560, neck="crew", collar=None, folds=0.0),
}


def neckline(kind, k):
    def f(az):
        a = np.abs((az + np.pi) % (2 * np.pi) - np.pi)
        if kind == "deep":
            t = np.clip(a / 1.0, 0, 1)
            low = 0.705 + (0.838 - 0.705) * t ** 0.92
            return (0.128 * (1 - t) + 0.066 * t) * k, np.where(a < 1.0, low, 0.838 + 0.010 * smooth(1.0, 2.4, a))
        front = {"shirt": 0.822, "crew": 0.818, "high": 0.834}[kind]
        return np.full(len(az), 0.066 * k), front + (0.850 - front) * smooth(0.3, 2.0, a)
    return f


class Outfit:
    def __init__(self, bd, hd, lod, seed, outfit, agency):
        self.bd, self.hd, self.lod, self.seed, self.o, self.agency = bd, hd, lod, seed % 9973, outfit, agency
        self.k, self.h, self.sk = bd.k, bd.h, bd.skeleton
        self.parts = {}
        self.gear = list(outfit.get("gear", []))
        self.fine = lod < 2

    def part(self, name):
        return self.parts.setdefault(name, Mesh(name))

    # Weight functions for the regions of the body
    def trunk(self, p):
        return self.bd.weights(p)

    def arm(self, p):
        return self.bd.weights(p, "arm")

    def leg(self, p):
        return self.bd.weights(p, "trousers")

    def ray(self, wear, az, f, side=None):
        """Point on a garment around the torso at azimuth `az` (degrees) and height fraction `f`."""
        a = math.radians(az)
        d = np.array([[math.cos(a), math.sin(a), 0.0]])
        o = np.array([[0.0, 0.0, f * self.h]])
        return (o + d * cast(wear, o, d, 0.40 * self.k, samples=30)[:, None])[0]

    # --- tops -------------------------------------------------------------------------------------------------------------------------
    def top(self):
        kind = self.o.get("top", "shirt")
        t = {"folds": 1.0, "flare": 0.0, **TOPS[kind]}
        m, k, lod = self.part("top"), self.k, self.lod
        self.kind = kind
        self.wear = wear = Wear(self.bd, "top", t["ease"] * (1 if kind == "base" else k), t["folds"], self.seed, t["flare"], loose=float(t["lo"] < 0.55))
        if t.get("under"):
            self.under(t)
        rows, cols = ((62, 84), (26, 40), (11, 18))[lod]
        G = trunk_grid(self.bd, wear, t["lo"], neckline(t["neck"], k), rows, cols)
        self.grid = G
        yoke = self.o.get("yoke")
        role = (lambda i, j: "yoke" if G[i, j, 2] > 0.765 * self.h else "top") if yoke else "top"
        wrap(m, G, role, self.trunk, inward=t["ease"] * k + 0.006 if t.get("under") else 0.010, close=(True, True), level=bool(t.get("under")))
        self.sleeves(t)
        if t["collar"] == "shirt":
            self.shirt_collar(m, G[-1], "collar", 0.13 if "tie" in self.gear else 0.30)
        elif t["collar"] in ("stand", "high", "band"):
            self.stand_collar(m, G[-1], {"stand": 0.040, "high": 0.046, "band": 0.014}[t["collar"]], {"stand": 0.004, "high": 0.010, "band": 0.003}[t["collar"]], t["collar"])
        elif t["collar"] == "lapel":
            self.lapels(m, G)
        if not self.fine:
            return
        self.closures(m, t, wear)

    def closures(self, m, t, wear):
        k, h = self.k, self.h
        top = 0.815 if t["neck"] != "high" else 0.828
        if t.get("placket"):
            lo = {"short": 0.755}.get(t["placket"], t["lo"] + 0.045 if t["lo"] < 0.55 else 0.606)
            wide = {"wide": 0.062, "hidden": 0.018}.get(t["placket"], 0.032) * k
            z = np.linspace(lo, top, 15) * h
            c = np.stack([self.ray(wear, 0, q / h) for q in z])
            P = np.stack([c + np.array((0, y, 0)) for y in np.linspace(-wide / 2, wide / 2, 4)], 0)
            P = settle(wear, P.reshape(-1, 3), 3).reshape(P.shape)
            patch(m, P, gradient(wear, P.reshape(-1, 3)).reshape(P.shape), 0.0016, "placket" if t["placket"] == "wide" else "top", self.trunk)
            if t["placket"] in (True, "short"):
                for q in np.linspace(lo + 0.012, top - 0.004, 6 if t["placket"] is True else 2):
                    self.button(m, wear, self.ray(wear, 0, q), 0.0052)
        for i in range(t.get("buttons", 0)):
            n = t["buttons"]
            f = {2: (0.600, 0.665), 3: (0.560, 0.620, 0.680), 5: (0.600, 0.648, 0.696, 0.744, 0.792)}[n][i]
            self.button(m, wear, self.ray(wear, 4 if n < 5 else 0, f), 0.0085 if n == 5 else 0.0072, "badge" if n == 5 else "button", 0.0035)
        covered = self.o.get("vest") in ("duty", "armour", "life_jacket", "hi_vis")
        if t.get("pockets") == "flap" and not covered:
            for y in (1, -1):
                at = self.ray(wear, 34 * y, 0.728)
                panel(m, wear, at, FRONT, UP, (0.108 * k, 0.118 * k), "pocket", self.trunk, 0.0022, (7, 7), lambda s, t: (s, t + 0.10 * np.abs(s) * (t < -0.3)))
                panel(m, wear, at + UP * 0.050 * k, FRONT, UP, (0.114 * k, 0.040 * k), "pocket", self.trunk, 0.0046, (7, 4), lambda s, t: (s, t - 0.55 * (0.5 - np.abs(s)) * (0.5 - t)))
                if y < 0 or "medals" not in self.gear:
                    self.button(m, wear, at + UP * 0.034 * k, 0.0055, lift=0.005)
        elif t.get("pockets") == "low":
            for y in (1, -1):
                panel(m, wear, self.ray(wear, 48 * y, 0.545), np.array((-0.55 * y, 0.83, 0)) * 1.0, UP, (0.125 * k, 0.046 * k), "pocket", self.trunk, 0.0040, (7, 4))
        if self.o.get("epaulettes"):
            self.epaulettes(m, wear)
        if self.agency and self.o.get("patch", True):
            self.sleeve_marks(m)

    def button(self, m, wear, at, r, role="button", lift=0.0015):
        p = settle(wear, np.array([at], float), 5)
        n = gradient(wear, p)[0]
        a = p[0] + n * lift
        m.cylinder(tuple(a), tuple(a + n * 0.0028), r * self.k, role, 10 if self.lod == 0 else 6, bone=[self.trunk(p)[0]] * (2 * (10 if self.lod == 0 else 6)))

    def under(self, t):
        """Shirt front, collar and cuffs that show beneath a jacket or sweater."""
        m = self.part("top")
        w = Wear(self.bd, "top", 0.0062 * self.k, 0.35, self.seed + 3)
        rows, cols = ((26, 56), (10, 24), (6, 14))[self.lod]
        G = trunk_grid(self.bd, w, 0.66, neckline("shirt", self.k), rows, cols, split=0.6)
        wrap(m, G, "shirt", self.trunk)
        self.under_wear, self.under_grid = w, G
        self.shirt_collar(m, G[-1], "shirt", 0.10 if "tie" in self.gear else 0.26)
        if self.fine and "gloves" not in self.gear:
            for s in "lr":
                c = Wear(self.bd, "arm", 0.0095 * self.k, 0)
                wrap(m, limb_grid([f"upperarm_{s}", f"lowerarm_{s}"], self.sk, c, 1.84, 1.962, 3, (24, 14)[self.lod], 0.10), "shirt", self.arm, 0.004)

    def sleeves(self, t):
        m, k, lod = self.part("top"), self.k, self.lod
        long = self.o.get("sleeves", "long") != "short"
        end = 1.935 if long else 0.66
        if self.kind == "base":
            end = 0.42
        self.sleeve_end = end
        flare = 0.0 if long else 0.004
        ease = lambda p: t["ease"] * k * (0.80 if self.kind != "base" else 1.0) * (0.45 + 0.55 * smooth(0.0, 0.055 * k, self._down(p))) + 0.002 * k + flare
        w = self.arm_wear = Wear(self.bd, "arm", ease, t["folds"], self.seed + 11)
        rows, cols = ((64 if long else 24, 34), (22 if long else 10, 18), (8 if long else 4, 9))[lod]
        self.arms = {}
        for s in "lr":
            # Start just inside the shoulder: any earlier and the first ring would close to a point.
            joint, down = np.array(self.sk.head[f"upperarm_{s}"]), np.array(self.sk.head[f"lowerarm_{s}"]) - np.array(self.sk.head[f"upperarm_{s}"])
            tries = np.linspace(-0.12, 0.0, 49)
            start = float(tries[np.argmax(w(joint + down * tries[:, None]) < -0.012 * k)])
            ts = np.linspace(start, end, rows) if lod < 2 else np.array([start, (start + 0.05) / 2, 0.05, 0.14] + ([0.80, 1.0, 1.2] if long else []) + [end])
            G = limb_grid([f"upperarm_{s}", f"lowerarm_{s}"], self.sk, w, start, end, ts, cols, 0.105 * k + t["ease"])
            self.arms[s] = G
            wrap(m, G, "top", self.arm, 0.005)
            if self.fine and self.kind not in ("base", "tshirt"):
                a, b = (1.80, 1.940) if long else (end - 0.055, end + 0.004)
                c = Wear(self.bd, "arm", lambda p: ease(p) + 0.0022, t["folds"], self.seed + 11)
                rib = "cuff"
                wrap(m, limb_grid([f"upperarm_{s}", f"lowerarm_{s}"], self.sk, c, a, b, 4, cols, 0.105 * k + t["ease"]), rib, self.arm, 0.004)

    def _down(self, p):
        """Distance below the shoulder joint along the upper arm."""
        a, b = (np.array(self.sk.head[q]) for q in ("upperarm_l", "lowerarm_l"))
        d = (b - a) / np.linalg.norm(b - a)
        return (np.stack((p[:, 0], np.abs(p[:, 1]), p[:, 2]), 1) - a) @ d

    def shirt_collar(self, m, ring, role, gap):
        n = (44, 24, 12)[self.lod]
        az = np.linspace(gap, 2 * np.pi - gap, n)
        src = 2 * np.pi * np.arange(len(ring)) / len(ring)
        at = np.stack([np.interp(az, np.append(src, 2 * np.pi), np.append(ring[:, i], ring[0, i])) for i in range(3)], 1)
        out = np.stack((np.cos(az), np.sin(az), 0 * az), 1)
        k = self.k
        a = np.minimum(az, 2 * np.pi - az)
        tip = smooth(1.15, gap, a)[:, None]
        back = smooth(1.2, 2.6, a)[:, None]
        c = np.array((-0.010 * k, 0, 0))
        stand = 0.030 + 0.008 * back
        r = np.linalg.norm((at - c)[:, :2], axis=1, keepdims=True)
        inner = at - out * 0.004
        top = at + UP * stand * k - out * 0.004 * k
        fold = at + UP * (stand + 0.003) * k + out * 0.004 * k
        side = np.sign(np.sin(az))[:, None] * FRONT
        low = at + out * (0.013 + 0.012 * tip) * k + UP * (-0.006 - 0.034 * tip + 0.004 * back) * k + side * 0.026 * tip * k + np.array((1.0, 0, 0)) * 0.010 * tip * k
        mid = (fold + low) / 2 + out * 0.004 * k
        if self.o.get("vest") in ("duty", "armour", "life_jacket"):
            room = {"duty": 0.016, "armour": 0.026, "life_jacket": 0.034}[self.o["vest"]] * k + 0.009
            over = lambda q: q + gradient(self.wear, q) * np.maximum(0, room - self.wear(q))[:, None] * np.sqrt(tip)
            low, mid = over(low), over(mid)  # the points of the collar lie over the carrier's straps
        under = low - out * 0.0035 * k + UP * 0.001
        rings = [[tuple(x[i]) for x in (inner - UP * 0.010 * k, top, fold, mid, low, under, at + out * 0.003 * k)] for i in range(n)]
        bones = self.trunk(np.array(rings).reshape(-1, 3))
        m.loft(rings, role, True, bone=bones)

    def stand_collar(self, m, ring, height, thick, kind):
        k = self.k
        src = 2 * np.pi * np.arange(len(ring)) / len(ring)
        gap = 0.05 if kind != "band" else 0.0
        n = (48, 26, 12)[self.lod]
        az = np.linspace(gap, 2 * np.pi - gap, n, endpoint=kind != "band")
        at = np.stack([np.interp(az, np.append(src, 2 * np.pi), np.append(ring[:, i], ring[0, i])) for i in range(3)], 1)
        out = np.stack((np.cos(az), np.sin(az), 0 * az), 1)
        wave = 1 + (0.10 * noise(np.stack((az * 2, 0 * az, 0 * az), 1), self.seed) if kind == "high" else 0)
        lean = {"stand": -0.10, "high": 0.18, "band": -0.05}[kind]
        rows = [at - UP * 0.010 * k + out * thick * k, at + UP * 0.45 * height * k + out * (thick + lean * height * 0.45) * k, at + UP * (height * wave)[:, None] * k + out * (thick + lean * height) * k if kind == "high" else at + UP * height * k + out * (thick + lean * height) * k]
        if kind != "band":  # the chin rests inside the collar, not through it
            for r in rows[1:]:
                q = self.hd.local(r)
                near = np.maximum(0, 0.012 - self.hd.field(q)) * (np.abs(az - math.pi) > 1.6)
                near = np.minimum(near, 0.010)
                near = (np.roll(near, 1) + 2 * near + np.roll(near, -1)) / 4
                r += np.array((1.0, 0, -0.5)) * (near * self.hd.scale)[:, None]
        role = "collar"
        if kind == "band":
            wrap(m, np.stack(rows), role, self.trunk, 0.004)
            return
        inn = [r - out * max(thick, 0.004) * 1.1 for r in rows[::-1]]
        rings = [[tuple(x[i]) for x in rows + inn] for i in range(n)]
        m.loft(rings, role, True, bone=self.trunk(np.array(rings).reshape(-1, 3)))

    def lapels(self, m, G):
        k, rows, cols = self.k, *G.shape[:2]
        wide = 1.15 if self.kind == "coat" else 1.0
        if self.lod == 2:
            return
        n, w = (26, 15)[self.lod], (6, 4)[self.lod]
        rowsback = min(22 if self.lod == 0 else 12, rows)
        for y in (1, -1):
            a = np.concatenate((np.linspace(0.05, 0.60, n // 2), np.linspace(0.63, math.pi, n - n // 2)))
            size = np.interp(a, (0.05, 0.16, 0.56, 0.60, 0.64, 0.80, 1.3, math.pi), (0.004, 0.040, 0.086, 0.080, 0.050, 0.056, 0.048, 0.046)) * k * wide
            P = np.empty((n, w, 3))
            for i, (q, s) in enumerate(zip(a, size)):
                j = (y * q / (2 * np.pi) * cols) % cols
                j0, f = int(j), j - int(j)
                line = (G[::-1][:rowsback, j0] * (1 - f) + G[::-1][:rowsback, (j0 + 1) % cols] * f)
                run = np.concatenate(([0], np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))))
                for c in range(w):
                    x = s * c / (w - 1)
                    P[i, c] = [np.interp(x, run, line[:, d]) for d in range(3)]
            N = gradient(self.wear, P.reshape(-1, 3)).reshape(P.shape)
            lift = 0.0045 + 0.004 * np.sin(np.linspace(0, math.pi, w))[None, :, None] + 0.010 * smooth(1.1, 2.2, a)[:, None, None] * np.linspace(1, 0.1, w)[None, :, None]
            patch(m, P + N * lift, N, 0.0, "collar", self.trunk, depth=0.007)

    def epaulettes(self, m, wear):
        k, h = self.k, self.h
        for y in (1, -1):
            sh = np.array(self.sk.head["upperarm_l" if y > 0 else "upperarm_r"])
            a, b = np.array((-0.012 * k, y * 0.080 * k, 0.850 * h)), sh + np.array((0, y * 0.004 * k, 0.055 * k))
            c, v = (a + b) / 2, b - a
            size = np.linalg.norm(v)
            panel(m, wear, c, np.array((1.0, 0, 0)), v, (0.050 * k, size), "epaulette", self.trunk, 0.0050, (5, 9), lambda s, t: (s * (1.06 - 0.30 * smooth(-0.30, -0.5, t)), t))
            self.button(m, wear, a + v * 0.13, 0.0060, "badge", 0.0050)
            mark, count = insignia_rank(self.o.get("rank"))
            if mark in ("bar", "pip"):
                for i in range(count):
                    at = a + v * (0.86 - 0.17 * i)
                    p = settle(wear, np.array([at]), 6)
                    n = gradient(wear, p)[0]
                    d = v / size
                    r = np.cross(d, n)
                    r /= np.linalg.norm(r)
                    d = np.cross(n, r)
                    if mark == "pip":
                        r, d = (r + d) / math.sqrt(2), (d - r) / math.sqrt(2)
                    solid(m, p[0] + n * 0.0065, r, d, n, ((0.036, 0.007) if mark == "bar" else (0.0135, 0.0135)) + (0.004,), "rank", self.trunk, 0.0015)

    def sleeve_marks(self, m):
        k, w = self.k, self.arm_wear
        for s, y in (("l", 1), ("r", -1)):
            a, b = (np.array(self.sk.head[f"{q}_{s}"]) for q in ("upperarm", "lowerarm"))
            d = (b - a) / np.linalg.norm(b - a)
            out = np.array((0, y * -d[2], abs(d[1])))
            u = np.array((-1.0 * y, 0, 0))
            at = a + (b - a) * 0.36 + out * 0.055 * k
            panel(m, w, at, u, -d, (0.076 * k, 0.076 * k), "patch", self.arm, 0.0034, (9, 9), insignia.clip(insignia.MARKS[self.agency][1]), insignia.PATCH)
            mark, count = insignia_rank(self.o.get("rank"))
            if mark == "chevron":
                for i in range(count):
                    at = a + (b - a) * (0.60 + 0.060 * i) + out * 0.052 * k
                    if 0.60 + 0.06 * i + 0.05 > self.sleeve_end:
                        continue
                    panel(m, w, at, u, -d, (0.070 * k, 0.0085 * k), "rank", self.arm, 0.0022, (9, 2), lambda s, t: (s, t - np.abs(s) * 4.6 + 1.2))

    def tuck(self, head):
        """Draw the foot of the neck in under the garment, so that no skin shows through the collar or the upper back."""
        inner = bool(TOPS[self.kind].get("under"))
        wear = self.under_wear if inner else self.wear
        edge = neckline("shirt" if inner else TOPS[self.kind]["neck"], self.k)
        v = np.array(head.verts)
        low = np.nonzero(v[:, 2] < 0.875 * self.h)[0]
        p = v[low]
        for _ in range(4):
            line = edge(np.arctan2(p[:, 1], p[:, 0] + 0.012 * self.k))[1] * self.h
            share = smooth(0.016, -0.002, p[:, 2] - line)
            deep = 0.003 + 0.004 * smooth(0.0, -0.02, p[:, 2] - line)
            p = p - gradient(wear, p) * (np.maximum(0, wear(p) + deep) * share)[:, None]
        v[low] = p
        head.verts = [tuple(x) for x in v]

    # --- trousers ---------------------------------------------------------------------------------------------------------------------
    def bottom(self):
        kind = self.o.get("bottom", "trousers")
        m, k, h, lod, bd = self.part("bottom"), self.k, self.h, self.lod, self.bd
        boots = self.o.get("shoes", "oxford") in ("boots", "heavy_boots")
        ease = {"trousers": 0.0105, "cargo": 0.0115, "turnout": 0.030, "shorts": 0.0020, "slacks": 0.0095}[kind] * k
        folds = {"shorts": 0.0, "slacks": 0.7, "turnout": 1.6}.get(kind, 1.1)
        tucked = kind == "cargo" and self.o.get("shoes") == "heavy_boots"  # everybody else wears the trousers over the boot
        hem = {"shorts": 0.400}.get(kind, 0.125 if tucked else 0.032)
        low = lambda p: smooth(0.40, 0.10, p[:, 2] / h)
        spread = {"trousers": 0.007, "slacks": 0.006, "turnout": 0.012, "cargo": 0.006, "shorts": 0.0}[kind] * k
        # Straight legs: cloth hangs from the thigh instead of hugging the calf.
        room = lambda p: ease + (spread + 0.010 * k * bump(p[:, 2] / h, 0.09, 0.06) * (kind != "shorts")) * low(p) + (0.004 * k * bump(p[:, 2] / h, 0.17, 0.04) if tucked else 0) - (0.008 * k * smooth(0.165, 0.130, p[:, 2] / h) if tucked else 0)
        hips = Wear(bd, "hips", ease, 0.0 if kind == "shorts" else 0.6, self.seed + 21)
        half, inner = ((20, 9), (12, 5), (6, 3))[lod]
        top, crotch = 0.606, 0.468
        rows = (12, 7, 3)[lod]
        cols = 2 * half
        # Columns run from the front centre round the left side to the back centre and return on the right.
        az = np.pi * np.arange(cols) / half
        ring = np.stack((np.cos(az), np.sin(az), 0 * az), 1)
        zs = np.linspace(top, crotch, rows)
        O = np.stack([np.broadcast_to((-0.006 * k, 0, z * h), (cols, 3)) for z in zs])
        D = np.broadcast_to(ring, O.shape)
        H = O + D * cast(hips, O.reshape(-1, 3), D.reshape(-1, 3), 0.36 * k, samples=18).reshape(rows, cols, 1)
        if half > 6:  # cloth spans the hollow between the thighs instead of following it
            reach = half // 5
            for centre, way in ((0, 1), (half, -1)):
                for i in range(rows // 2, rows):
                    a, b = H[i][(centre - reach) % cols], H[i][(centre + reach) % cols]
                    for n in range(1 - reach, reach):
                        straight = a[0] + (b[0] - a[0]) * (n + reach) / (2 * reach)
                        j = (centre + n) % cols
                        H[i][j][0] = way * max(way * H[i][j][0], way * straight)
        verts, faces, roles = [tuple(x) for x in H.reshape(-1, 3)], [], []
        for i in range(rows - 1):
            for j in range(cols):
                q = (j + 1) % cols
                faces.append((i * cols + j, (i + 1) * cols + j, (i + 1) * cols + q, i * cols + q))
        # Waistband turned inward
        inn = len(verts)
        c = H[0].mean(0)
        verts += [tuple(c + (x - c) * 0.93 - UP * 0.012) for x in H[0]]
        faces += [(inn + j, j, (j + 1) % cols, inn + (j + 1) % cols) for j in range(cols)] + [tuple(inn + j for j in range(cols))]
        f0, b0 = H[-1][0], H[-1][half]
        bridge = []
        for i in range(1, inner + 1):
            t = i / (inner + 1)
            bridge.append((b0 * (1 - t) + f0 * t) * np.array((1, 0, 1)) - UP * 0.012 * k * math.sin(math.pi * t) ** 0.7)
        mid = len(verts)
        verts += [tuple(x) for x in bridge]
        self.legs = {}
        lrows = (76, 26, 8)[lod]
        zl = crotch - 0.018 - (crotch - 0.018 - hem) * np.linspace(0, 1, lrows)
        for s, y in (("l", 1), ("r", -1)):
            head = [(rows - 1) * cols + (j if y > 0 else (-j) % cols) for j in range(half + 1)] + [mid + i for i in range(inner)]
            count = len(head)
            hy = self.sk.head[f"thigh_{s}"][1]
            axis = np.array((0.0, hy, 0.0))
            rel = np.array([verts[i] for i in head]) - axis
            ang = np.unwrap(np.arctan2(rel[:, 1] * y, rel[:, 0]))
            even = ang[0] + 2 * np.pi * np.arange(count) / count
            wear = Wear(bd, "leg", room, folds, self.seed + 23, side=y)
            O, D = [], []
            kz, az_ = self.sk.head[f"calf_{s}"], self.sk.head[f"foot_{s}"]
            for i, z in enumerate(np.maximum(zl, 0.046)):  # the leg ends at the ankle; a longer hem keeps the width it has there
                x = np.interp(z * h, (az_[2], kz[2], self.sk.head[f"thigh_{s}"][2]), (az_[0], kz[0], 0.0))
                a = ang + (even - ang) * float(smooth(0, 0.5, i / lrows))
                O.append(np.broadcast_to((x, hy, z * h), (count, 3)))
                D.append(np.stack((np.cos(a), np.sin(a) * y, 0 * a), 1))
            O, D = np.stack(O), np.stack(D)
            G = O + D * cast(wear, O.reshape(-1, 3), D.reshape(-1, 3), 0.17 * k, samples=16).reshape(lrows, count, 1)
            if kind != "shorts":
                G, wear = self.hang(G, zl, wear)
            G[..., 2] = zl[:, None] * h
            if half > 6:  # let the seat run out into the inseam gradually
                reach = half // 3
                for centre, way in ((0, 1), (half, -1)):
                    seat = H[-1][centre][0]
                    for i in range(int((zl > crotch - 0.075).sum())):
                        for n in range(reach):
                            q = G[i][centre + n if way > 0 else centre - n]
                            q[0] += way * max(0.0, way * (seat - q[0])) * float(smooth(crotch - 0.075, crotch - 0.005, zl[i])) * float(smooth(reach, 0, n))
            self.legs[s] = (G, wear)
            start = len(verts)
            verts += [tuple(x) for x in G.reshape(-1, 3)]
            before = head
            order = 1 if y > 0 else -1
            for i in range(lrows):
                now = [start + i * count + j for j in range(count)]
                faces += [(before[j], now[j], now[(j + 1) % count], before[(j + 1) % count])[::order] for j in range(count)]
                before = now
            turn = len(verts)
            c = G[-1].mean(0)
            verts += [tuple(c + (x - c) * 0.90 + UP * 0.012) for x in G[-1]]
            faces += [(before[j], turn + j, turn + (j + 1) % count, before[(j + 1) % count])[::order] for j in range(count)] + [tuple(turn + j for j in range(count))[::-order]]
        pts = np.array(verts)
        m.add(verts, faces, "legs", True, self.leg(pts))
        self.hips, self.waist = hips, H
        if self.fine and kind != "shorts":
            self.leg_details(m, kind)

    def hang(self, G, z, wear):
        """Cloth falls in a straight line from the thigh to the calf and the hem; it does not follow the hollow of the knee."""
        c = G.mean(1, keepdims=True)
        d = (G - c) * (1, 1, 0)
        r = np.linalg.norm(d, axis=2)
        soft = r.copy()  # the outline without its folds
        for _ in range(max(1, len(z) // 12)):
            soft[1:-1] = (soft[:-2] + 2 * soft[1:-1] + soft[2:]) / 4
        at = -np.asarray(z)
        straight = np.empty_like(soft)
        for j in range(soft.shape[1]):
            top = []
            for i in range(len(at)):  # upper convex hull of the outline
                while len(top) > 1 and (soft[top[-1], j] - soft[top[-2], j]) * (at[i] - at[top[-2]]) <= (soft[i, j] - soft[top[-2], j]) * (at[top[-1]] - at[top[-2]]):
                    top.pop()
                top.append(i)
            straight[:, j] = np.interp(at, at[top], soft[top, j])
        share = 0.80 * smooth(0.44, 0.36, np.asarray(z))[:, None]
        grown = r + (straight - soft) * share
        G = c + d * (grown / np.maximum(r, 1e-6))[..., None]
        if wear.side:
            G[..., 1] = np.where(G[..., 1] * wear.side < 0.0004, 0.0004 * wear.side, G[..., 1])
        # The same change as a surface, for pockets, pads and bands.
        up = np.asarray(z)[::-1]
        ang = np.unwrap(np.arctan2(d[..., 1], d[..., 0]), axis=1)
        turn = np.linspace(-math.pi, math.pi, 25)
        more = np.stack([np.interp(turn, *(q[np.argsort(ang_)] for ang_ in [(ang[i] + math.pi) % (2 * math.pi) - math.pi] for q in (ang_, (grown - r)[i])), period=2 * math.pi) for i in range(len(z))])[::-1]
        mid = c[::-1, 0]

        def hung(p):
            f = np.clip(np.interp(p[:, 2] / self.h, up, np.arange(len(up))), 0, len(up) - 1.001)
            i = f.astype(int)
            t = f - i
            o = mid[i] * (1 - t)[:, None] + mid[i + 1] * t[:, None]
            a = np.clip((np.arctan2(p[:, 1] - o[:, 1], p[:, 0] - o[:, 0]) + math.pi) / (2 * math.pi) * 24, 0, 23.999)
            j = a.astype(int)
            u = a - j
            e = (more[i, j] * (1 - u) + more[i, j + 1] * u) * (1 - t) + (more[i + 1, j] * (1 - u) + more[i + 1, j + 1] * u) * t
            return wear(p) - e * (p[:, 2] / self.h < up[-1])
        return G, hung

    def leg_details(self, m, kind):
        k, h = self.k, self.h
        stripe = self.o.get("stripe")
        for s, y in (("l", 1), ("r", -1)):
            G, wear = self.legs[s]
            if stripe:
                z = np.linspace(0.575, 0.045, (40, 20)[self.lod])
                x0 = np.interp(z * h, (self.sk.head[f"foot_{s}"][2], self.sk.head[f"calf_{s}"][2], 0.52 * h), (self.sk.head[f"foot_{s}"][0], self.sk.head[f"calf_{s}"][0], 0))
                O = np.stack((x0, 0 * z + self.sk.head[f"thigh_{s}"][1], z * h), 1)
                D = np.broadcast_to((0.0, y, 0), O.shape)
                f = lambda p: np.where(p[:, 2] > 0.50 * h, self.hips(p), wear(p))
                c = O + D * cast(f, O, D, 0.17 * k, samples=24)[:, None]
                P = np.stack([c + np.array((x, 0, 0)) for x in np.linspace(-0.012, 0.012, 3) * k], 1)
                P = settle(f, P.reshape(-1, 3), 3).reshape(P.shape)
                patch(m, P, gradient(f, P.reshape(-1, 3)).reshape(P.shape), 0.0018, "trouser_stripe", self.leg)
            if kind == "cargo":
                hy = self.sk.head[f"thigh_{s}"][1]
                at = np.array((0.0, hy + y * 0.10 * k, 0.385 * h))
                panel(m, wear, at, np.array((1.0, 0, 0)), UP, (0.135 * k, 0.150 * k), "legs", self.leg, 0.0100, (6, 6), depth=0.004)
                panel(m, wear, at + UP * 0.070 * k, np.array((1.0, 0, 0)), UP, (0.145 * k, 0.045 * k), "legs", self.leg, 0.0140, (6, 3), depth=0.004)
        if kind in ("trousers", "slacks"):
            for y in (1, -1):
                panel(m, self.hips, self.ray(self.hips, 62 * y, 0.560), np.array((-0.75, 0.62 * y, 0.62)), np.array((0.2, 0, 1.0)), (0.115 * k, 0.005), "legs", self.leg, 0.0016, (6, 2))
        if self.o.get("top") not in ("jacket", "coat", "parka", "turnout", "tunic", "tshirt", "sweater"):
            for a in (22, 78, 150, 180, 210, 282, 338):
                p = self.ray(self.hips, a, 0.592)
                n = gradient(self.hips, p[None])[0]
                block(m, self.hips, p, (0.010, 0.046 * k, 0.0045), "legs", self.leg, 0.0015, 0.001)

    # --- equipment --------------------------------------------------------------------------------------------------------------------
    def around(self, wear, f0, f1, extra, role, m, rows=3, grow=0.004):
        cols = (72, 40, 18)[self.lod]
        az = 2 * np.pi * np.arange(cols) / cols
        ring = np.stack((np.cos(az), np.sin(az), 0 * az), 1)
        w = lambda p: wear(p) - extra
        zs = np.linspace(f0, f1, rows) * self.h
        O = np.stack([np.broadcast_to((0.0, 0, z), (cols, 3)) for z in zs])
        D = np.broadcast_to(ring, O.shape)
        G = O + D * cast(w, O.reshape(-1, 3), D.reshape(-1, 3), 0.40 * self.k, samples=18).reshape(rows, cols, 1)
        wrap(m, G, role, self.trunk, grow)
        return w

    def belt(self):
        m, k = self.part("gear"), self.k
        over = self.o.get("top") in ("parka", "turnout", "tunic", "sweater", "coat")
        base = self.wear if over else self.hips
        f = 0.612 if self.o.get("top") == "tunic" else 0.592
        w = self.around(base, f - 0.0125, f + 0.0125, 0.0045, "belt", m)
        if not self.fine:
            return
        block(m, w, self.ray(w, 0, f), (0.054 * k, 0.040 * k, 0.010), "buckle", self.trunk, 0.004)
        kit = self.o.get("pouches", "duty" if "belt" in self.gear else None)
        table = {"duty": [(38, 0.050, 0.070, 0.034), (-36, 0.050, 0.070, 0.034), (62, 0.042, 0.085, 0.032), (-88, 0.062, 0.150, 0.042), (96, 0.052, 0.110, 0.036), (150, 0.060, 0.060, 0.034), (-150, 0.055, 0.075, 0.036)],
                 "light": [(48, 0.046, 0.080, 0.030), (-70, 0.050, 0.100, 0.034)], "none": []}[kit or "none"]
        for a, wide, tall, deep in table:
            at = self.ray(w, a, f - (tall - 0.05) / 2 / self.h - 0.004)
            c, r, u, n = block(m, w, at, (wide * k, tall * k, deep), "pouch", self.hip_bones, 0.007)
            solid(m, c + u * tall * k * 0.30 + n * deep * 0.46, r, u, n, (wide * k * 1.05, tall * k * 0.42, 0.006), "pouch", self.hip_bones, 0.003)
            solid(m, c + u * tall * k * 0.16 + n * (deep * 0.52), r, u, n, (0.010, 0.010, 0.004), "buckle", self.hip_bones, 0.002)

    def hip_bones(self, p):
        """Hard kit on the belt follows the pelvis so that it does not bend with the leg."""
        return [(("pelvis", 1.0),)] * len(p)

    def chest_bones(self, p):
        return [(("spine_03", 1.0),)] * len(p)

    def vest(self):
        kind = self.o.get("vest")
        if not kind:
            return
        m, k, h, lod = self.part("vest"), self.k, self.h, self.lod
        rows, cols = ((40, 72), (20, 36), (12, 24))[lod]
        extra, lo, thick = {"duty": (0.016, 0.625, 0.010), "armour": (0.026, 0.610, 0.016), "hi_vis": (0.009, 0.535, 0.005), "life_jacket": (0.034, 0.620, 0.026)}[kind]
        inner = self.wear
        full = extra
        extra = lambda p: full * (0.40 + 0.60 * smooth(0.97, 0.72, np.abs(p[:, 1]) / np.maximum(np.hypot(p[:, 0], p[:, 1]), 1e-6)))  # slimmer under the arms
        if kind == "hi_vis":
            w = lambda p: inner(p) - extra(p) * k - 0.022 * k * smooth(0.632, 0.604, p[:, 2] / h)
        elif kind == "life_jacket":  # foam slabs with stitched channels
            w = lambda p: inner(p) - extra(p) * k * (0.80 + 0.20 * np.abs(np.sin(p[:, 2] / h * math.pi / 0.052)) ** 0.5)
        else:  # carriers are stiff and bridge folds
            stiff = Wear(self.bd, "vest", inner.ease if callable(inner.ease) else inner.ease + 0.002, 0.15, self.seed)
            w = lambda p: stiff(p) - extra(p) * k
        G = trunk_grid(self.bd, w, lo, neckline("deep" if kind == "hi_vis" else "shirt", k), rows, cols)
        c = (G[:-1] + G[1:]) / 2
        c = (c + np.roll(c, -1, 1)) / 2
        ay, f, front = np.abs(c[..., 1]) / k, c[..., 2] / h, c[..., 0] > 0
        # Cut along the grid itself so that every edge is a clean line: columns for the straps, rows for the top of each panel.
        low = int(round(rows * 0.64))
        level = np.broadcast_to(((np.arange(rows) + 0.5 - low) / (rows - low))[:, None], ay.shape)
        turn = np.degrees(np.abs((2 * np.pi * (np.arange(cols) + 0.5) / cols + np.pi) % (2 * np.pi) - np.pi))[None] * np.ones_like(ay)
        arm = (level < -0.30) | (turn < 58) | (turn > 124)
        if kind == "hi_vis":
            keep = arm
            band = lambda i, j: "vest_band" if 0.575 < f[i, j] < 0.602 or 0.640 < f[i, j] < 0.667 or (f[i, j] > 0.667 and (26 < turn[i, j] < 42 or 138 < turn[i, j] < 154)) else "vest"
        else:
            strap = ((turn > 32) & (turn < 58)) | ((turn > 124) & (turn < 152))
            keep = arm & ((level < np.where(front, 0.30, 0.50)) | strap)
            if kind == "life_jacket":
                keep &= ~((ay < 0.004) & front)
            band = "vest"
        solidify(m, G, keep, thick * k, band, self.trunk)
        self.outer = w
        if not self.fine:
            return
        # Straps, pouches and lettering
        word = bool(self.agency)
        if kind in ("duty", "armour"):
            for y in (1, -1):
                if kind == "duty" and y > 0:
                    pass
                at = self.ray(w, 40 * y, 0.655)
                for i in range(2 if kind == "armour" else 1):
                    q = self.ray(w, (22 + 26 * i) * y if kind == "armour" else 36 * y, 0.650)
                    cc, r, u, n = block(m, w, q, (0.066 * k, 0.105 * k, 0.030), "vest", self.chest_bones if False else self.trunk, 0.008)
                    solid(m, cc + u * 0.032 * k + n * 0.014, r, u, n, (0.069 * k, 0.045 * k, 0.006), "vest", self.trunk, 0.003)
            for q in (0.690, 0.712):
                for y in (1, -1):
                    panel(m, w, self.ray(w, 38 * y, q), np.array((-0.4 * y, 0.9, 0)), UP, (0.110 * k, 0.018 * k), "strap", self.trunk, 0.0022, (6, 2))
            if word:
                panel(m, w, self.ray(w, 0, 0.752), FRONT, UP, (0.150 * k, 0.030 * k), "lettering", self.trunk, 0.0024, (9, 3), None, insignia.TAPE)
        elif kind == "life_jacket":
            for q in (0.645, 0.700):
                self.around(lambda p: w(p), q - 0.007, q + 0.007, 0.0025, "strap", m, 2, 0.003)
                block(m, w, self.ray(w, 0, q), (0.050 * k, 0.034 * k, 0.016), "polymer", self.trunk, 0.004)
            for y in (1, -1):
                panel(m, w, self.ray(w, 38 * y, 0.752), np.array((-0.5 * y, 0.85, 0)), UP, (0.080 * k, 0.026 * k), "vest_band", self.trunk, 0.002, (5, 3))
        if word:
            at = self.ray(w, 180, 0.748 if kind != "hi_vis" else 0.715)
            panel(m, w, at, BACK, UP, (0.250 * k, 0.0625 * k), "lettering", self.trunk, 0.0026, (13, 5), None, insignia.LETTERS)

    def surface(self):
        return getattr(self, "outer", None) or self.wear

    def chest(self):
        """Badge, name tape, radio, ribbons, cords and other pieces worn on the chest."""
        if not self.fine:
            return
        m, k, h, w, g = self.part("gear"), self.k, self.h, self.surface(), self.gear
        if "badge" in g:
            self.badge(m, w, self.ray(w, 30, 0.768 if self.o.get("vest") else 0.785))
        if "name" in g and self.agency:
            panel(m, w, self.ray(w, -33, 0.768), np.array((0.45, 0.9, 0)), UP, (0.084 * k, 0.0165 * k), "lettering", self.trunk, 0.0026, (7, 3), None, insignia.TAPE)
        if "ribbons" in g:
            panel(m, w, self.ray(w, 33, 0.768), np.array((-0.45, 0.9, 0)), UP, (0.088 * k, 0.024 * k), "lettering", self.trunk, 0.0030, (7, 3), None, insignia.RIBBONS)
        if "medals" in g:
            for i in range(3):
                at = self.ray(w, 24 + 9 * i, 0.764)
                panel(m, w, at, np.array((-0.45, 0.9, 0)), UP, (0.026 * k, 0.040 * k), "lettering", self.trunk, 0.0030, (3, 4), None, (i / 6, 0.01, (i + 1) / 6, 0.12))
                p = settle(w, (at - UP * 0.034 * k)[None], 6)
                n = gradient(w, p)[0]
                m.cylinder(tuple(p[0] + n * 0.001), tuple(p[0] + n * 0.006), 0.0145 * k, "badge", 16, bone=[self.trunk(p)[0]] * 32)
        if "radio" in g:
            at = self.ray(w, -34, 0.738)
            c, r, u, n = block(m, w, at, (0.056 * k, 0.108 * k, 0.034), "polymer", self.chest_bones, 0.006)
            solid(m, c + n * 0.018 + u * 0.022 * k, r, u, n, (0.036 * k, 0.026 * k, 0.003), "lens", self.chest_bones, 0.002)
            for q in range(3):
                solid(m, c + n * 0.0178 - u * (0.008 + 0.011 * q) * k, r, u, n, (0.036 * k, 0.003, 0.003), "strap", self.chest_bones, 0.001)
            a = c + u * 0.054 * k + r * 0.016 * k
            m.cylinder(tuple(a), tuple(a + u * 0.020 * k), 0.0065, "polymer", 10, bone="spine_03")
            m.cylinder(tuple(a), tuple(a + u * 0.120 * k - n * 0.004), 0.0042, "polymer", 8, 0.0030, bone="spine_03")
            # Speaker microphone on the shoulder strap with a coiled lead
            q = settle(w, np.array([(0.05 * k, -0.092 * k, 0.812 * h)]), 8)[0]
            mc, mr, mu, mn = block(m, w, q, (0.040 * k, 0.052 * k, 0.024), "polymer", self.chest_bones, 0.006)
            solid(m, mc + mn * 0.0125, mr, mu, mn, (0.026 * k, 0.030 * k, 0.003), "strap", self.chest_bones, 0.004)
            t = np.linspace(0, 1, 70 if self.lod == 0 else 18)
            A, B = mc - mu * 0.027 * k, c + u * 0.050 * k - r * 0.018 * k
            path = A + (B - A) * t[:, None] + (n * 0.018 - r * 0.020 * k) * np.sin(math.pi * t)[:, None]
            if self.lod == 0:
                path = path + 0.0042 * (np.cos(t * 75)[:, None] * r + np.sin(t * 75)[:, None] * n)
            tube(m, path, 0.0017, "polymer", self.chest_bones, 5)
        if "camera" in g:
            c, r, u, n = block(m, w, self.ray(w, 0, 0.700), (0.044 * k, 0.062 * k, 0.018), "polymer", self.chest_bones, 0.006)
            m.cylinder(tuple(c + n * 0.008 + u * 0.014), tuple(c + n * 0.0125 + u * 0.014), 0.0085, "lens", 14, bone="spine_03")
        if "cord" in g:
            for i, sag in enumerate((0.045, 0.070)):
                a, b = np.array((0.03 * k, -0.118 * k, 0.836 * h)), self.ray(w, -12, 0.785 - 0.01 * i)
                t = np.linspace(0, 1, 22)[:, None]
                p = a + (b - a) * t - UP * sag * k * np.sin(math.pi * t)
                p = settle(w, p, 9)
                p = p + gradient(w, p) * 0.013  # over the pocket flaps
                tube(m, p, 0.0034, "cord", self.trunk, 6)
        if "lanyard" in g:
            low = self.ray(w, 0, 0.660) + np.array((0.008, 0, 0))
            for y in (1, -1):
                a = np.array((0.030 * k, y * 0.066 * k, 0.843 * h))
                t = np.linspace(0, 1, 16)[:, None]
                p = settle(w, a + (low - a) * t, 5)
                p = p + gradient(w, p) * 0.005
                tube(m, p, 0.0022, "lanyard", self.trunk, 6, 2.2)
            solid(m, low - UP * 0.050 * k, FRONT, UP, np.array((1.0, 0, 0)), (0.058 * k, 0.088 * k, 0.004), "polymer", self.trunk, 0.003)
            solid(m, low - UP * 0.050 * k + np.array((0.0022, 0, 0)), FRONT, UP, np.array((1.0, 0, 0)), (0.050 * k, 0.076 * k, 0.002), "shirt", self.trunk, 0.002)
        if "tie" in g:
            self.tie(m)

    def badge(self, m, w, at):
        """Metal badge in the outline of the agency's patch with its emblem raised in the middle."""
        k = self.k
        p = settle(w, np.array([at]), 8)
        n = gradient(w, p)[0]
        r = np.cross(UP, n)
        r /= np.linalg.norm(r)
        u = np.cross(n, r)
        shape = insignia.MARKS[self.agency][1] if self.agency else "circle"
        cnt = 28 if self.lod == 0 else 14
        a = 2 * np.pi * np.arange(cnt) / cnt
        q = np.linspace(0, 1.3, 260)
        rad = []
        for t in a:
            inside = insignia.outline(shape, q * math.cos(t), q * math.sin(t)) < 0
            rad.append(q[inside].max())
        rad = np.array(rad) * 0.029 * k
        ring = lambda s, z: [tuple(p[0] + r * x * s + u * y * s + n * z) for x, y in zip(np.cos(a) * rad, np.sin(a) * rad)]
        rows = [ring(1.0, -0.004), ring(1.0, 0.0035), ring(0.92, 0.0060), ring(0.80, 0.0060), ring(0.76, 0.0042), ring(0.52, 0.0050), ring(0.46, 0.0078)]
        m.loft(rows, "badge", True, bone=[self.trunk(p)[0]] * (cnt * len(rows)))
        if self.agency:
            s, t = np.meshgrid(np.linspace(-1, 1, 3), np.linspace(-1, 1, 3), indexing="ij")
            d = 0.0100 * k
            P = p[0] + r * (s * d)[..., None] + u * (t * d)[..., None] + n * 0.0080
            patch(m, P, np.broadcast_to(n, P.shape), 0.0006, "lettering", lambda x: [self.trunk(p)[0]] * len(x), insignia.EMBLEM, 0.001)

    def tie(self, m):
        w = getattr(self, "under_wear", None) or self.wear
        k, h = self.k, self.h
        low = 0.625 if w is self.wear else 0.675
        z = np.linspace(0.812, low, 14)
        c = np.stack([self.ray(w, 0, f) for f in z])
        wide = np.interp(z, (low, low + 0.022, 0.805, 0.812), (0.006, 0.076, 0.030, 0.026)) * k / 2
        P = np.stack([c + FRONT * (wide * s)[:, None] + np.array((1.0, 0, 0)) * 0.0045 * (1 - 0.7 * abs(s)) for s in (-1, -0.5, 0, 0.5, 1)], 1)
        N = np.broadcast_to((1.0, 0, 0.05), P.shape)
        patch(m, P, N, 0.0035, "tie", self.trunk, depth=0.002)
        a = c[0] + UP * 0.012 * k + np.array((0.007, 0, 0))
        solid(m, a, FRONT, UP, np.array((1.0, 0, -0.15)), (0.036 * k, 0.034 * k, 0.018), "tie", self.trunk, 0.008)

    def back(self):
        m, k, h, g, w = self.part("gear"), self.k, self.h, self.gear, self.surface()
        x = np.array((1.0, 0, 0))
        at = self.ray(w, 180, 0.70)
        if "bag" in g:
            c = np.array((at[0] - 0.070, 0, 0.690 * h))
            solid(m, c, FRONT, UP, x, (0.300 * k, 0.420 * k, 0.150), "bag", self.chest_bones, 0.035)
            solid(m, c - x * 0.080 - UP * 0.050 * k, FRONT, UP, x, (0.230 * k, 0.220 * k, 0.040), "bag", self.chest_bones, 0.015)
            solid(m, c - x * 0.078 + UP * 0.125 * k, FRONT, UP, x, (0.250 * k, 0.026, 0.006), "vest_band", self.chest_bones, 0.002)
            if self.fine:
                cross = c - x * 0.1015 - UP * 0.050 * k
                for a, b in ((0.090, 0.030), (0.030, 0.090)):
                    solid(m, cross, FRONT, UP, x, (a * k, b * k, 0.004), "vest_band", self.chest_bones, 0.001)
        if "air_tank" in g:
            c = at[0] - 0.090
            n = (24, 14, 8)[self.lod]
            rows = [(0.565, 0.030), (0.570, 0.060), (0.580, 0.078), (0.595, 0.084), (0.745, 0.084), (0.762, 0.074), (0.772, 0.050), (0.778, 0.020)]
            rings = [[(c + r * k * math.cos(a), r * k * math.sin(a), f * h) for a in np.linspace(0, 2 * math.pi, n, endpoint=False)] for f, r in rows]
            m.loft(rings, "tank", True, bone="spine_02")
            solid(m, np.array((at[0] - 0.012, 0, 0.675 * h)), FRONT, UP, x, (0.240 * k, 0.400 * k, 0.026), "polymer", "spine_02", 0.012)
            if self.fine:
                m.cylinder((c, 0, 0.548 * h), (c, 0, 0.567 * h), 0.022, "buckle", 12, bone="spine_02")
                for q in (0.62, 0.72):
                    rings = [[(c + 0.0865 * k * math.cos(a), 0.0865 * k * math.sin(a), q * h + d) for a in np.linspace(0, 2 * math.pi, n, endpoint=False)] for d in (-0.012, 0.012)]
                    m.loft(rings, "strap", False, bone="spine_02")
        if ("bag" in g or "air_tank" in g) and self.fine:
            for y in (1, -1):
                pts = np.array([(at[0] + 0.004, y * 0.085 * k, 0.785 * h), (-0.03 * k, y * 0.100 * k, 0.842 * h), (0.07 * k, y * 0.100 * k, 0.800 * h), (0.12 * k, y * 0.105 * k, 0.72 * h), (0.09 * k, y * 0.140 * k, 0.65 * h), (-0.03 * k, y * 0.150 * k, 0.625 * h), (at[0], y * 0.090 * k, 0.620 * h)])
                t = np.linspace(0, 6, 34)
                P = np.stack([np.interp(t, range(7), pts[:, i]) for i in range(3)], 1)
                P = settle(w, P, 7)
                n = gradient(w, P)
                d = np.gradient(P, axis=0)
                side = np.cross(n, d)
                side /= np.linalg.norm(side, axis=1, keepdims=True)
                Q = np.stack([P + side * e for e in (-0.016 * k, 0.0, 0.016 * k)], 1)
                patch(m, Q, np.repeat(n[:, None], 3, 1), 0.0070, "strap", self.trunk, depth=0.003)

    def gaiter(self):
        """A knitted tube worn over the neck, the mouth and the nose."""
        m, hd, n = self.part("gear"), self.hd, (40, 24, 12)[self.lod]
        az = 2 * np.pi * np.arange(n) / n
        front = 0.5 + 0.5 * np.cos(az)
        rows = (15, 8, 4)[self.lod]
        ring = np.stack((np.cos(az), np.sin(az), 0 * az), 1)
        z = -0.074 + (0.060 + 0.036 * front ** 1.5 + 0.074) * np.linspace(0, 1, rows)[:, None]
        O = np.stack((np.full_like(z, -0.004), 0 * z, z), 2)
        D = np.broadcast_to(ring, O.shape)
        r = cast(hd.field, O.reshape(-1, 3), D.reshape(-1, 3), 0.16, samples=30).reshape(rows, n)
        chin = int(np.argmin(np.abs(z[:, 0] - 0.012)))
        t = np.linspace(0, 1, chin + 1)[:, None]
        r[:chin + 1] = np.maximum(r[:chin + 1], r[0] + (r[chin] - r[0]) * t ** 1.5)  # hangs from the chin to the neck
        for i in range(chin + 1, rows - 1):  # and is stretched from the chin over the lips to the nose
            for j in range(i + 1, rows):
                for q in range(chin, i):
                    r[i] = np.maximum(r[i], r[q] + (r[j] - r[q]) * (i - q) / (j - q))
        wide = np.maximum(r, np.maximum(np.roll(r, 1, 1), np.roll(r, -1, 1)) - 0.004)  # a knit does not sink in beside the nose
        r = np.maximum(r, (np.roll(wide, 1, 1) + 2 * wide + np.roll(wide, -1, 1)) / 4)
        slack = 0.0022 * np.sin(np.linspace(0, 1, rows) * 19)[:, None] * smooth(0.03, -0.02, z)
        P = hd.world(O + D * (r + 0.0074 + slack)[..., None])
        wrap(m, P, "gaiter", lambda p: [(("head", float(s)), ("neck_01", float(1 - s))) for s in smooth(-0.045, 0.0, (p[:, 2] - hd.base[2]) / hd.scale)], inward=0.003)

    def bands(self):
        """Reflective bands on protective clothing."""
        m, k = self.part("gear"), self.k
        for f in (0.505, 0.655):
            self.around(self.wear, f - 0.011, f + 0.011, 0.0050, "vest_band", m, 3, 0.003)
        cols = (30, 18, 9)[self.lod]
        for s in "lr":
            w = lambda p: self.arm_wear(p) - 0.0024
            wrap(m, limb_grid([f"upperarm_{s}", f"lowerarm_{s}"], self.sk, w, 1.60, 1.74, 3, cols, 0.14 * k), "vest_band", self.arm, 0.003)
            G, wear = self.legs[s]
            z = np.linspace(0.170, 0.198, 3) * self.h
            a = 2 * np.pi * np.arange(cols) / cols
            c = np.array(self.sk.head[f"calf_{s}"])
            O = np.stack([np.broadcast_to((c[0] - 0.008 * k, c[1], q), (cols, 3)) for q in z])
            D = np.broadcast_to(np.stack((np.cos(a), np.sin(a), 0 * a), 1), O.shape)
            P = O + D * cast(lambda p: wear(p) - 0.0024, O.reshape(-1, 3), D.reshape(-1, 3), 0.17 * k, samples=20).reshape(3, cols, 1)
            wrap(m, P, "vest_band", self.leg, 0.003)

    def pads(self):
        """Knee, elbow and shoulder protection for response teams."""
        if not self.fine:
            return
        m, k = self.part("gear"), self.k
        n, few = ((9, 9), (7, 7)) if self.lod == 0 else ((5, 5), (4, 4))
        for s, y in (("l", 1), ("r", -1)):
            _, wear = self.legs[s]
            c = np.array(self.sk.head[f"calf_{s}"])
            one = lambda p, s=s: [((f"calf_{s}", 0.65), (f"thigh_{s}", 0.35))] * len(p)

            def cup(field, at, way, wide, tall, high):
                """The field with a rounded bulge at `at`, which gives a pad its domed shape."""
                at, way = np.asarray(at), np.asarray(way, float) / np.linalg.norm(way)
                side = np.cross(way, (1.0, 0, 0)) if abs(way[0]) < 0.8 else np.cross(way, (0, 1.0, 0))
                side /= np.linalg.norm(side)
                return lambda p: field(p) - high * np.maximum(0, 1 - ((p - at) @ side / wide) ** 2 - ((p - at) @ way / tall) ** 2) ** 0.7
            at = c + np.array((0.075 * k, 0, 0.006))
            soft = cup(wear, at, UP, 0.082 * k, 0.110 * k, 0.018)
            panel(m, soft, at, FRONT, UP, (0.138 * k, 0.185 * k), "strap", one, 0.004, n, lambda a, b: (a * (1 - 0.9 * b * b), b), depth=0.010)
            panel(m, soft, at, FRONT, UP, (0.104 * k, 0.135 * k), "polymer", one, 0.011, n, lambda a, b: (a * (1 - 1.1 * b * b), b * (1 - 0.35 * a * a)), depth=0.008)
            for dz in (-0.055, 0.060):  # straps round the back of the knee
                q = c + np.array((0, 0, dz * k))
                turn = np.radians(np.linspace(62, 298, (16, 9)[self.lod]))
                O = np.broadcast_to(q, (len(turn), 3))
                D = np.stack((np.cos(turn), np.sin(turn), 0 * turn), 1)
                e = O + D * cast(wear, O, D, 0.17 * k, samples=20)[:, None]
                P = np.stack([e + UP * u for u in (-0.013 * k, 0.013 * k)], 1)
                patch(m, P, np.repeat(D[:, None], 2, 1), 0.0035, "strap", one, depth=0.004)
            e = np.array(self.sk.head[f"lowerarm_{s}"])
            a = np.array(self.sk.head[f"upperarm_{s}"])
            d = (e - a) / np.linalg.norm(e - a)
            el = lambda p, s=s: [((f"lowerarm_{s}", 0.6), (f"upperarm_{s}", 0.4))] * len(p)
            at = e + np.array((-0.06 * k, 0, 0))
            panel(m, cup(self.arm_wear, at, d, 0.055 * k, 0.080 * k, 0.010), at, np.cross(d, (1.0, 0, 0)), d, (0.078 * k, 0.120 * k), "strap", el, 0.005, few, lambda a, b: (a * (1 - 0.9 * b * b), b), depth=0.006)


def insignia_rank(rank):
    """'chevron:3' -> ('chevron', 3)"""
    if not rank:
        return None, 0
    kind, _, n = rank.partition(":")
    return kind, int(n or 1)
