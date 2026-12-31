# SPDX-License-Identifier: Apache-2.0
"""Headwear. Everything is measured from the head it sits on, plus room for hair."""
from __future__ import annotations

import math

import numpy as np

from ..core.field import bump, cast, noise, smooth
from ..core.mesh import Mesh
from . import insignia
from .cloth import patch, solid, tube, wrap

#: local height of the brim above which hair is hidden
LINE = {"peaked_cap": 0.160, "cap": 0.158, "beret": 0.162, "hard_hat": 0.158, "fire_helmet": 0.150, "helmet": 0.146, "knit_cap": 0.150, "campaign_hat": 0.162, "sailor_cap": 0.162}
HEAD = "head"


class Hat:
    def __init__(self, hd, lod, room=0.0075, agency=None):
        self.hd, self.lod, self.room, self.agency = hd, lod, room, agency
        self.n = (56, 28, 14)[lod]
        self.az = 2 * np.pi * np.arange(self.n) / self.n
        self.d = np.stack((np.cos(self.az), np.sin(self.az), 0 * self.az), 1)
        o = np.broadcast_to((0.0, 0, 0.160), self.d.shape)
        r = cast(hd.field, o, self.d, 0.15, samples=22)
        self.r = (r + np.roll(r, 1) + np.roll(r, -1)) / 3 + room + (0, 0, 0.0035)[lod]  # flat sides cut across the curve

    def ring(self, z, grow=0.0, scale=1.0, tilt=0.0, shift=(0, 0)):
        """Outline of the head at the brim, scaled; `tilt` lowers the front (metres per metre)."""
        r = (self.r * scale + grow)[:, None]
        p = self.d * r + np.array((shift[0], shift[1], 0))
        # Behind the ears a hat comes down again to the bulge of the skull.
        return self.hd.world(np.stack((p[:, 0], p[:, 1], z - tilt * np.maximum(p[:, 0], -1.1 * p[:, 0] - 0.01)), 1))

    def bones(self, p):
        return [((HEAD, 1.0),)] * len(p)

    def dome(self, m, role, base, top, grow, tilt=0.0, steps=None, power=2.0, bulge=None):
        """Shell from the brim to the top of the head."""
        steps = steps or (14, 7, 4)[self.lod]
        rows = []
        for i in range(steps):
            t = i / steps * 0.985
            a = t * math.pi / 2
            s = math.cos(a) ** (2 / power)
            z = base + (top - base) * math.sin(a) ** (2 / power)
            p = self.ring(z, 0, 1.0, tilt * (1 - t))
            c = self.hd.world((0.0, 0, z))
            q = c + (p - c) * s
            q = q + self.d * grow * self.hd.scale * s
            if bulge is not None:
                q = q + bulge(self.az, t)
            rows.append(q)
        wrap(m, np.stack(rows), role, self.bones, inward=0.004, close=(True, False))

    def peak(self, m, role, z, reach, drop, half=62, tilt=0.12, rise=0.0, grow=0.0, thick=0.0025):
        """A curved visor in front."""
        n, k = (17, 9, 5)[self.lod], (6, 4, 2)[self.lod]
        a = np.radians(np.linspace(-half, half, n))
        r0 = np.interp(a, np.concatenate((self.az - 2 * np.pi, self.az)), np.tile(self.r, 2)) + grow
        P = np.empty((k + 1, n, 3))
        for i in range(k + 1):
            t = i / k
            out = reach * t * np.cos(a / math.radians(half) * math.pi / 2) ** 0.55
            x, y = (r0 + out) * np.cos(a), (r0 + out * 0.35) * np.sin(a)
            curve = 0.018 * (np.abs(a) / math.radians(half)) ** 2 * t
            P[i] = self.hd.world(np.stack((x, y, z - tilt * x - drop * t ** 1.4 - curve + rise), 1))
        N = np.cross(np.gradient(P, axis=0), np.gradient(P, axis=1))
        N /= np.maximum(np.linalg.norm(N, axis=2, keepdims=True), 1e-9)
        if N[..., 2].mean() < 0:
            N = -N
        patch(m, P, N, thick / 2, role, self.bones, depth=thick / 2)

    def badge(self, m, z, size, role="patch", uv=(0, .5, .5, 1), tilt=0.12, grow=0.006, face=0.0):
        """Emblem on the front of the hat; `face` leans it back."""
        x = float(np.interp(0, [0], [self.r[0]])) + grow
        s, t = np.meshgrid(np.linspace(-0.5, 0.5, 7), np.linspace(-0.5, 0.5, 7), indexing="ij")
        if self.agency:
            s, t = insignia.clip(insignia.MARKS[self.agency][1])(s, t)
        p = np.stack((x - 0.35 * (s * size) ** 2 / 0.05 - face * t * size, s * size, z - tilt * x + t * size), -1)
        n = np.array((math.cos(math.atan(face)), 0, math.sin(math.atan(face))))
        if role != "patch":
            uv = None
        patch(m, self.hd.world(p), np.broadcast_to(n, p.shape), 0.0025, role, self.bones, uv, depth=0.006)


def headgear(kind, hd, lod, seed=0, agency=None):
    badge = bool(agency)
    m = Mesh("headwear")
    s = hd.scale
    if kind == "peaked_cap":
        h = Hat(hd, lod, 0.0075, agency)
        lo, tilt = 0.155, 0.11
        band = [h.ring(lo, 0.0, 1, tilt), h.ring(lo + 0.018, 0.001, 1, tilt), h.ring(lo + 0.036, 0.001, 1, tilt)]
        wrap(m, np.stack(band), "hat_band", h.bones, inward=0.004)
        crown = []
        for t in np.linspace(0, 1, (9, 5, 3)[lod]):
            g = 0.002 + 0.034 * math.sin(t * math.pi / 2) ** 0.9
            lift = 0.030 * bump(h.az, 0, 0.9) + 0.030 * bump(h.az, 2 * np.pi, 0.9)  # front stands higher
            p = h.ring(lo + 0.034 + 0.036 * t, g, 1, tilt * (1 - t))
            p[:, 2] += lift * t * s
            crown.append(p)
        rim = crown[-1]
        c = rim.mean(0)
        for t in ((0.10, 0.35, 0.65, 0.90) if lod < 2 else (0.5,)):
            q = c + (rim - c) * (1 - t)
            q[:, 2] = rim[:, 2] * (1 - t) + c[2] * t + 0.011 * s * math.sin(t * math.pi / 2)
            crown.append(q)
        wrap(m, np.stack(crown), "hat", h.bones, inward=0.003, close=(True, False))
        h.peak(m, "peak", lo + 0.004, 0.056, 0.026, 60, tilt)
        if lod < 2:
            pts = [h.ring(lo + 0.010, 0.0045, 1, tilt)[i % h.n] for i in range(-h.n // 5, h.n // 5 + 1)]
            tube(m, pts, 0.0032, "cord", HEAD, 6)
            for sgn in (1, -1):
                a = pts[-1] if sgn > 0 else pts[0]
                n = a - hd.world((0, 0, 0.16))
                n[2] = 0
                m.cylinder(tuple(a - n / np.linalg.norm(n) * 0.002), tuple(a + n / np.linalg.norm(n) * 0.005), 0.0055, "buckle", 10, bone=HEAD)
        if badge:
            h.badge(m, lo + 0.058, 0.042, "patch", tilt=tilt, grow=0.018, face=-0.45)
    elif kind in ("cap", "knit_cap"):
        h = Hat(hd, lod, 0.0085, agency)
        if kind == "cap":
            seam = lambda az, t: -0.0012 * s * (np.abs(np.sin(az * 3)) < 0.10)[:, None] * h.d
            h.dome(m, "hat", 0.158, 0.247, 0.002, 0.10, power=2.35, bulge=seam)
            h.peak(m, "hat", 0.159, 0.070, 0.016, 52, 0.10)
            if lod < 2:
                m.cylinder(tuple(hd.world((0, 0, 0.2455))), tuple(hd.world((0, 0, 0.250))), 0.006, "hat", 10, bone=HEAD)
            if badge:
                h.badge(m, 0.196, 0.046, "patch", tilt=0.10, grow=0.0040, face=0.16)
        else:
            rib = lambda az, t: 0.0011 * s * np.sin(az * 28)[:, None] * h.d if lod == 0 else 0 * h.d
            h.dome(m, "hat", 0.150, 0.250, 0.002, 0.10, power=2.1, bulge=rib)
            wrap(m, np.stack([h.ring(0.148, 0.005, 1, 0.10), h.ring(0.166, 0.0065, 1, 0.10), h.ring(0.183, 0.005, 1, 0.10)]), "hat", h.bones, inward=0.004)
            if badge:
                h.badge(m, 0.170, 0.034, "patch", tilt=0.10, grow=0.0085)
    elif kind == "beret":
        h = Hat(hd, lod, 0.0075, agency)
        wrap(m, np.stack([h.ring(0.160, 0, 1, 0.14), h.ring(0.174, 0.0008, 1, 0.14)]), "hat_band", h.bones, inward=0.004)
        rows = []
        for t in np.linspace(0, 1, (12, 7, 4)[lod]):
            a = t * math.pi * 0.94
            wide = 1 + 0.17 * math.sin(a) ** 0.8 if t < 0.5 else 0.05 + 1.12 * math.sin(a) ** 0.7
            z = 0.172 + 0.078 * ((1 - math.cos(a)) / 2) ** 0.8
            p = h.ring(z, 0.004 * math.sin(a), wide, 0.14 * (1 - t))
            y = (p[:, 1] - hd.base[1]) / s
            drape = smooth(-0.045, -0.10, y)
            p[:, 2] -= s * 0.066 * drape * math.sin(a / 0.94 / 2) ** 1.2
            p[:, 1] -= s * 0.012 * drape * math.sin(a)
            p += h.d * (0.0022 * noise(np.stack((h.az * 5, 0 * h.az + t * 5, 0 * h.az), 1), seed + 3) * math.sin(a))[:, None]
            rows.append(p)
        wrap(m, np.stack(rows), "hat", h.bones, inward=0.003, close=(True, False))
        if badge:
            q = Hat(hd, lod, 0.0075)
            c = hd.world((float(q.r[0]) * 0.93, 0.034, 0.182))
            solid(m, c, np.array((-0.38, 0.92, 0)), np.array((0, 0, 1.0)), np.array((0.92, 0.38, 0.0)), (0.026, 0.032, 0.006), "badge", HEAD, 0.004)
    elif kind == "campaign_hat":
        h = Hat(hd, lod, 0.0075, agency)
        dent = lambda az, t: (-0.010 * t * s * (bump(np.abs(np.sin(az)), 0.75, 0.25) * (np.cos(az) > 0)))[:, None] * h.d
        h.dome(m, "hat", 0.164, 0.262, 0.001, 0.05, power=3.0, bulge=dent)
        wrap(m, np.stack([h.ring(0.166, 0.002, 1, 0.05), h.ring(0.184, 0.002, 1, 0.05)]), "hat_band", h.bones, inward=0.003)
        rows = [h.ring(0.164 + 0.010 * abs(math.sin(0)) , g, 1, 0.05) for g in np.linspace(0, 0.068, 6)]
        for i, p in enumerate(rows):
            p[:, 2] += s * (0.010 * (i / 5) ** 2 * np.abs(np.sin(h.az)) ** 2 - 0.004 * (i / 5))
        low = [p - np.array((0, 0, 0.004)) for p in rows]
        wrap(m, np.stack(low + rows[::-1]), "hat", h.bones, inward=0)
        if badge:
            h.badge(m, 0.205, 0.036, "patch", tilt=0.05, grow=0.004)
    else:
        room = {"hard_hat": 0.019, "fire_helmet": 0.024, "helmet": 0.022}[kind]
        h = Hat(hd, lod, room, agency)
        line = LINE[kind]
        if kind == "hard_hat":
            ridge = lambda az, t: np.outer(0.0045 * s * (bump(np.abs(np.sin(az)), 0, 0.16)) * math.sin(t * math.pi), (0, 0, 1.0))
            h.dome(m, "hat", line, 0.268, 0.0, 0.05, power=2.3, bulge=ridge)
            wrap(m, np.stack([h.ring(line - 0.002, 0.0, 1, 0.05), h.ring(line - 0.004, 0.009, 1, 0.05), h.ring(line + 0.001, 0.009, 1, 0.05), h.ring(line + 0.004, 0.0, 1, 0.05)]), "hat", h.bones, inward=0)
            h.peak(m, "hat", line, 0.036, 0.008, 58, 0.05, grow=0.004, thick=0.004)
        elif kind == "fire_helmet":
            ribs = lambda az, t: h.d * (0.0035 * s * (np.abs(np.sin(az * 2)) < 0.13) * math.sin(math.pi * min(1, t + 0.2)))[:, None]
            h.dome(m, "hat", line, 0.285, 0.0, 0.02, power=2.3, bulge=ribs)
            back = 0.5 - 0.5 * np.cos(h.az)
            rows = []
            for g, z in ((0.0, -0.004), (0.020, -0.007), (0.034, -0.012), (0.034, -0.008), (0.020, 0.000), (0.0, 0.005)):
                p = h.ring(line + z, 0, 1, 0.02) + h.d * (g * s * (0.75 + 1.1 * back ** 2))[:, None]
                p[:, 2] -= 0.030 * s * g / 0.034 * back ** 2
                rows.append(p)
            wrap(m, np.stack(rows), "hat", h.bones, inward=0)
            if badge:
                h.badge(m, line + 0.062, 0.072, "patch", tilt=0.02, grow=0.012, face=0.12)
        else:  # response helmet: cut higher over the ears, with side rails and a folded visor
            side = np.abs(np.sin(h.az)) ** 4
            back = smooth(0.2, 1.0, -np.cos(h.az))
            rows = []
            steps = (15, 8, 4)[lod]
            for i in range(steps):
                t = i / steps * 0.985
                a = t * math.pi / 2
                f = math.cos(a) ** (2 / 2.25)
                z = line + (0.268 - line) * math.sin(a) ** (2 / 2.25)
                p = h.ring(z, 0, 1, 0.0)
                c = hd.world((0, 0, z))
                p = c + (p - c) * f
                p[:, 2] += s * (1 - t) ** 2 * (0.010 * side - 0.052 * back * (1 - 0.35 * side))
                rows.append(p)
            wrap(m, np.stack(rows), "hat", h.bones, inward=0.006, close=(True, False))
            if lod < 2:
                for y in (1, -1):
                    q = [hd.world(((h.r[h.n // 4] + 0.004) * 0.62 * math.cos(b) * 1.5, y * (float(h.r[h.n // 4]) + 0.003) * (1 - 0.18 * math.cos(b) ** 2), 0.186)) for b in np.linspace(0.9, 2.2, 6)]
                    tube(m, q, 0.007, "polymer", HEAD, 6, 1.4)
            # Visor in the raised position
            n, k = (19, 11, 6)[lod], (6, 4, 2)[lod]
            b = np.radians(np.linspace(-72, 72, n))
            r0 = np.interp(b, np.concatenate((h.az - 2 * np.pi, h.az)), np.tile(h.r, 2)) + 0.012
            P = np.stack([hd.world(np.stack(((r0 - 0.020 * t ** 2) * np.cos(b) * (1.02 - 0.04 * t), (r0 - 0.012 * t ** 2) * np.sin(b), 0.170 + 0.078 * t + 0 * b), 1)) for t in np.linspace(0, 1, k + 1)])
            N = np.stack([np.cos(b), np.sin(b), 0.3 + 0 * b], 1)
            N = np.broadcast_to(N / np.linalg.norm(N, axis=1, keepdims=True), P.shape)
            patch(m, P, N, 0.0015, "lens", h.bones, depth=0.0015)
        if lod < 2:  # chin strap
            for y in (1, -1):
                pts = [hd.world(q) for q in ((0.018, y * 0.079, line), (0.022, y * 0.072, 0.095), (0.030, y * 0.062, 0.045), (0.050, y * 0.036, 0.004), (0.060, y * 0.000, -0.006))]
                tube(m, pts, 0.0022, "strap", HEAD, 6, 2.6)
    return m
