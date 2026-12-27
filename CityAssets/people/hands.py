# SPDX-License-Identifier: Apache-2.0
"""Hands as one closed surface: palm, webs, four fingers and a thumb that grows out of the side of the palm.

Everything is worked out for the left hand in units of hand length, with axes across (toward the thumb), along (toward the fingertips) and
out of the palm, and mirrored for the right. Skin is painted in the same coordinates, so creases sit on the joints of every hand.
"""
from __future__ import annotations

import math
from functools import lru_cache

import numpy as np

from ..core.field import bump, cast, cone, ellipsoid, fbm, noise, settle, smax, smin, smooth
from ..core.materials import FINISHES
from ..core.mesh import Mesh
from ..core.skeleton import FINGERS
from ..core.texture import normal_map, srgb
from .cloth import Wear, limb_grid, patch

NAMES = list(FINGERS) + ["thumb"]
#: radius of each finger as a fraction of hand length
RADIUS = {"index": 0.0470, "middle": 0.0480, "ring": 0.0455, "pinky": 0.0395, "thumb": 0.0560}
#: per level of detail: edges across the back of each finger, rows along the palm from wrist to webs, first and last row of the opening for the
#: thumb, rows along the fingers and along the thumb in units of phalanges
LEVELS = (
    (4, (0, 0.12, 0.22, 0.32, 0.42, 0.52, 0.62, 0.71, 0.79, 0.87, 0.94, 1), (4, 7), (0.64, 0.82, 0.94, 1.03, 1.16, 1.50, 1.82, 1.95, 2.05, 2.32, 2.62, 2.82, 2.94), (0.62, 0.82, 0.97, 1.10, 1.45, 1.82, 1.95, 2.06, 2.32, 2.62, 2.82, 2.94)),
    (2, (0, 0.18, 0.42, 0.57, 0.71, 0.87, 1), (2, 4), (0.72, 0.98, 1.45, 1.97, 2.45, 2.86), (0.75, 1.0, 1.5, 1.97, 2.45, 2.86)),
    (1, (0, 0.42, 0.71, 1), (1, 2), (1.0, 2.0, 2.80), (1.0, 2.0, 2.80)),
)
WRIST = -0.20


class Hand:
    def __init__(self, bd, grow=0.0):
        sk, self.L = bd.skeleton, 0.108 * bd.h
        self.body, self.grow = bd, grow / self.L
        self.w = np.array(sk.head["hand_l"])
        d = np.array(sk.tail["hand_l"]) - self.w
        d /= np.linalg.norm(d)
        x = np.array((1.0, 0, 0))
        self.axes = np.stack((x, d, np.cross(d, x)))  # the palm faces the thigh; these axes are left-handed, so faces are turned round below
        self.lean = 0.93 + 0.11 * bd.p["frame"] + 0.25 * max(0.0, bd.fat - 0.25)
        self.old = float(np.clip((bd.p.get("age", 35) - 35) / 40, 0, 1))
        self.joints = {n: self.local(np.array([sk.head[f"{n}_0{i}_l"] for i in (1, 2, 3)] + [sk.tail[f"{n}_03_l"]])) for n in NAMES}

    def local(self, p):
        return (np.asarray(p) - self.w) @ self.axes.T / self.L

    def world(self, q):
        return self.w + np.asarray(q) @ self.axes * self.L

    # --- fingers ----------------------------------------------------------------------------------------------------------------------
    def frame(self, name, s):
        """Middle line, direction, side and back of a finger at `s` phalanges from the knuckle."""
        b = self.joints[name]
        s = np.asarray(s, float)
        i = np.clip(np.floor(s).astype(int), 0, 2)
        c = b[i] + (b[i + 1] - b[i]) * (s - i)[..., None]
        dirs = b[1:] - b[:-1]
        dirs = dirs / np.linalg.norm(dirs, axis=1, keepdims=True)
        t = dirs[0] + (dirs[1] - dirs[0]) * smooth(0.75, 1.25, s)[..., None] + (dirs[2] - dirs[1]) * smooth(1.75, 2.25, s)[..., None]
        t = t / np.linalg.norm(t, axis=-1, keepdims=True)
        back = np.broadcast_to(np.array((0.72, 0.0, -0.72)) if name == "thumb" else np.array((0.0, 0.0, -1.0)), t.shape)
        back = back - t * (back * t).sum(-1, keepdims=True)
        back = back / np.linalg.norm(back, axis=-1, keepdims=True)
        side = np.cross(back, t)
        side = side * np.where(side[..., :1] < 0, -1, 1) if name != "thumb" else side
        return c, t, side, back

    def finger(self, name, s, phi):
        """Point on a finger; `phi` is 0 toward the thumb and a quarter turn on the back."""
        s, phi = np.broadcast_arrays(np.asarray(s, float), np.asarray(phi, float))
        c, t, side, back = self.frame(name, s)
        thumb = name == "thumb"
        r = np.interp(s, (0, 0.5, 0.86, 1.0, 1.16, 1.5, 1.86, 2.0, 2.14, 2.45, 2.70), (1.10, 1.03, 0.99, 1.02, 0.97, 0.935, 0.90, 0.92, 0.90, 0.90, 0.86) if not thumb else (1.24, 1.07, 0.98, 1.00, 0.93, 0.90, 0.93, 0.98, 0.98, 1.00, 0.93))
        r = r * np.sqrt(np.clip(1 - (np.maximum(0, s - 2.62) / 0.385) ** 2.3, 0.0025, 1))
        r = r * RADIUS[name] * self.lean
        cp, sp = np.cos(phi), np.sin(phi)
        front, rear = np.maximum(0, -sp), np.maximum(0, sp)
        pads = 0.10 * (bump(s, 0.55, 0.24) + bump(s, 1.5, 0.27) + 1.2 * bump(s, 2.45, 0.28)) - 0.07 * (bump(s, 1.0, 0.09) + bump(s, 2.0, 0.09))
        bones = 0.10 * bump(s, 1.0, 0.14) * (1 + 0.6 * self.old) + 0.04 * bump(s, 2.0, 0.12) - 0.05 * bump(s, 0.55, 0.22) - 0.04 * bump(s, 1.5, 0.22) - 0.12 * smooth(2.4, 2.9, s)
        wide = (1.04 if not thumb else 1.10) + 0.05 * bump(s, 1.0, 0.14) + 0.03 * bump(s, 2.0, 0.12)
        k = cp * wide
        z = sp * (0.93 + rear * bones + front * pads)
        rad = r + self.grow
        return c + rad[..., None] * (k[..., None] * side + z[..., None] * back)

    # --- palm -------------------------------------------------------------------------------------------------------------------------
    def palm(self, q):
        """Signed distance to the palm, in hand lengths."""
        f, g = self.lean, self.grow
        flat = np.array((1, 1, 1.22))
        e = q * flat
        at = lambda a, l, o=0.0: np.array((a, l, o)) * flat
        d = cone(e, at(0.0, -0.10), at(0.02, 0.14), 0.100 * f + g, 0.112 * f + g)
        for n, start, r0, r1 in (("index", 0.060, 0.074, 0.057), ("middle", 0.012, 0.076, 0.058), ("ring", -0.035, 0.074, 0.055), ("pinky", -0.080, 0.070, 0.050)):
            j = self.joints[n]
            d = smin(d, cone(e, at(start, 0.10), j[0] * flat, r0 * f + g, r1 * f + g), 0.060)
            d = smin(d, cone(e, j[0] * flat, (j[0] + (j[1] - j[0]) * 0.55) * flat, 1.10 * RADIUS[n] * f + g, 1.02 * RADIUS[n] * f + g), 0.022)
        t = self.joints["thumb"]
        d = smin(d, cone(e, at(0.075, 0.08, 0.035), (t[0] + (t[1] - t[0]) * 0.92) * flat, 0.070 * f + g, 0.056 * f + g), 0.065)
        d = smin(d, ellipsoid(q, (0.100, 0.215, 0.062), np.array((0.066, 0.125, 0.052)) * f + g), 0.045)      # ball of the thumb
        d = smin(d, ellipsoid(q, (-0.092, 0.215, 0.038), np.array((0.050, 0.150, 0.050)) * f + g), 0.045)     # heel on the other side
        d = smax(d, -ellipsoid(q, (-0.008, 0.330, 0.112 + g), (0.060, 0.130, 0.058)), 0.055)                    # hollow
        soft = 1.0 if g == 0 else 0.45  # gloves hide most of this
        for n in FINGERS:
            a = self.joints[n][0]
            d = smin(d, ellipsoid(q, a + np.array((0, -0.004, -0.036 * f - g)), np.array((0.030, 0.038, 0.026)) * (0.9 + 0.1 * soft)), 0.022)
            d = d - soft * (0.0055 + 0.004 * self.old) * _ridge(q, np.array((a[0] * 0.30, 0.05)), a[:2]) * smooth(0.0, -0.02, q[:, 2])
            d = d + soft * (0.0045 + 0.004 * self.old) * _ridge(q, np.array((a[0] * 0.35 - 0.045, 0.12)), a[:2] - np.array((0.052, 0.0)), 0.018) * smooth(0.0, -0.02, q[:, 2])
        arm = self.body.arm(self.world(q)) / self.L - g
        joined = smin(d, arm, 0.05)
        t = smooth(-0.13, 0.04, q[:, 1])
        return arm * (1 - t) + joined * t

    def weights(self, q, column=None):
        """Bone weights of palm points. `column` runs from 0 at the index finger's outer edge to 4 at the little finger's."""
        base = self.body.weights(self.world(q), "arm")
        t = self.joints["thumb"]
        u = (q - t[0]) @ (t[1] - t[0]) / ((t[1] - t[0]) ** 2).sum()
        off = np.linalg.norm(q - t[0] - np.clip(u, 0, 1)[:, None] * (t[1] - t[0]), axis=1)
        ball = 0.88 * smooth(0.135, 0.062, off) * smooth(-0.10, 0.55, u)
        out = []
        for i, w in enumerate(base):
            w = dict(w)
            hand = w.pop("hand_l", 0.0)
            share = {}
            c = min(max(column[i], 0.0), 4.0)
            near = [(min(int(c), 3), 1.0)] if abs(c - round(c)) > 1e-6 or round(c) in (0, 4) else [(int(round(c)) - 1, 0.5), (int(round(c)), 0.5)]
            for f, x in near:
                name = NAMES[f]
                b = self.joints[name]
                s = float((q[i] - b[0]) @ (b[1] - b[0]) / ((b[1] - b[0]) ** 2).sum())
                share[f"{name}_01_l"] = x * float(smooth(-0.34, 0.34, s))
            k = float(ball[i])
            share = {n: x * (1 - k) for n, x in share.items()}
            share["thumb_01_l"] = k
            w["hand_l"] = hand * max(0.0, 1 - sum(share.values()))
            for n, x in share.items():
                w[n] = w.get(n, 0) + hand * x
            top = sorted(((n, x) for n, x in w.items() if x > 0.004), key=lambda p: -p[1])[:4]
            total = sum(x for _, x in top)
            out.append(tuple((n, x / total) for n, x in top))
        return out

    def bones(self, name, s):
        """Bone weights around a finger at `s`."""
        near = lambda j, r: float(smooth(j - r, j + r, s))
        a1, a2, a3 = near(0.0, 0.34) if name != "thumb" else 1.0, near(1.0, 0.17), near(2.0, 0.17)
        w = [(n, x) for n, x in (("hand_l", 1 - a1), (f"{name}_01_l", a1 - a2), (f"{name}_02_l", a2 - a3), (f"{name}_03_l", a3)) if x > 0.004]
        total = sum(x for _, x in w)
        return tuple((n, x / total) for n, x in w)

    # --- surface ----------------------------------------------------------------------------------------------------------------------
    def build(self, lod, sleeve=None):
        """Vertices in hand space, faces, texture corners, weights and roles. With `sleeve`, the bare arm from there down is part of the surface."""
        m, along, hole, rows, thumb_rows = LEVELS[lod]
        C, n = 8 * m + 4, 2 * m + 4
        phi = 2 * math.pi * np.arange(n) / n
        ring = [[0] + list(range(1 + f * m, 2 + (f + 1) * m)) + [None] + list(range(3 + 4 * m + (3 - f) * m, 4 + 4 * m + (4 - f) * m)) for f in range(4)]
        for f in range(4):  # the middle of each web is a point of its own between two fingers
            ring[f][0] = 0 if f == 0 else C + f - 1
            ring[f][2 + m] = 2 + 4 * m if f == 3 else C + f
        web, seen = np.zeros((C + 3, 3)), np.zeros(C + 3)
        for f in range(4):
            sp = np.sin(phi)
            s = np.interp(sp, (-1, -0.45, 0, 0.45, 1), (0.60, 0.57, 0.50, 0.40, 0.30))
            s = s - 0.10 * ((f == 0) * (np.cos(phi) > 0.7) + (f == 3) * (np.cos(phi) < -0.7)) * (sp < 0.4)
            p = self.finger(NAMES[f], s, phi)
            for k, i in enumerate(ring[f]):
                web[i] += p[k]
                seen[i] += 1
        web /= seen[:, None]
        # Texture coordinate around the palm and finger column of every vertex, the same at every level of detail.
        u = np.zeros(C + 1)
        u[1:2 + 4 * m] = np.linspace(0.03, 0.47, 4 * m + 1)
        u[2 + 4 * m] = 0.5
        u[3 + 4 * m:4 + 8 * m] = np.linspace(0.53, 0.97, 4 * m + 1)
        u[C] = 1.0
        col = np.where(u <= 0.5, np.clip((u - 0.03) / 0.11, 0, 4), np.clip((0.97 - u) / 0.11, 0, 4))
        col = np.round(col, 9)
        a, R = np.array(along)[:, None], len(along)
        th = 2 * math.pi * u[:C]
        start = np.stack((0.118 * np.cos(th), np.full(C, WRIST), -0.085 * np.sin(th)), 1)
        t = smooth(0.10, 0.80, a)[..., None]
        P = np.concatenate((start[None, :, :1] * (1 - t) + web[None, :C, :1] * t, (WRIST + (web[None, :C, 1] - WRIST) * a)[..., None], start[None, :, 2:] * (1 - t) + web[None, :C, 2:] * t), 2)
        P[1:-1, :, 0] *= 1.02
        middle = np.stack((P[:-1, :, 0] * 0.45, P[:-1, :, 1], np.zeros((R - 1, C))), 2).reshape(-1, 3)
        out = P[:-1].reshape(-1, 3) - middle
        out /= np.linalg.norm(out, axis=1, keepdims=True)
        full = (middle + out * cast(self.palm, middle, out, 0.20 + self.grow, samples=16)[:, None]).reshape(R - 1, C, 3)
        keep = smooth(0.80, 0.55, a[:-1])[..., None]  # near the knuckles the rows already lie close to the skin
        P[:-1] = full * keep + P[:-1] * (1 - keep)
        # The opening for the thumb becomes a clean ring around its base, and the rows around it make room.
        i0, i1 = hole
        j0, width = (C - 2, 3) if m == 4 else (C - 1, 2)
        edge = [(i0, j0 + j) for j in range(width)] + [(i, j0 + width) for i in range(i0, i1)] + [(i1, j0 + width - j) for j in range(width)] + [(i, j0) for i in range(i1, i0, -1)]
        edge = [(i, j % C) for i, j in edge]
        base = settle(self.palm, self.finger("thumb", 0.40, phi), 8)
        now = np.array([P[e] for e in edge])
        orders = [np.roll(np.arange(n)[::way], k) for way in (1, -1) for k in range(n)]
        order = min(orders, key=lambda o: round(float(((now - base[o]) ** 2).sum()), 9))  # order[k] is the direction around the thumb of edge point k
        inner = {(i, j % C) for i in range(i0 + 1, i1) for j in range(j0 + 1, j0 + width)}
        loose = np.ones((R, C, 1))
        loose[0] = loose[-1] = 0
        for e in inner:
            loose[e] = 0
        for k, e in enumerate(edge):
            P[e] = base[order[k]]
            loose[e] = 0
        near = np.linalg.norm(P - base.mean(0), axis=2, keepdims=True)
        loose = loose * (0.25 + 0.75 * smooth(0.26, 0.12, near))
        for turn in range(1 if lod == 2 else 9):
            Q = P.copy()
            total = (P[:-2] + P[2:] + np.roll(P, 1, 1)[1:-1] + np.roll(P, -1, 1)[1:-1]) / 4
            Q[1:-1] += 0.6 * loose[1:-1] * (total - P[1:-1])
            for e in inner:  # not part of the surface: keep them from pulling their neighbours in
                Q[e] = base.mean(0)
            moved = settle(self.palm, Q[:-1].reshape(-1, 3), 3 if turn < 8 else 8).reshape(-1, C, 3)
            P = np.concatenate((np.where(loose[:-1] > 0, moved, P[:-1]), web[None, :C]))
        P[0] = settle(self.palm, P[0], 8)
        verts = list(P.reshape(-1, 3)) + list(web[C:])
        weights = self.weights(np.array(verts), np.concatenate((np.tile(col[:C], R), (1.0, 2.0, 3.0))))
        faces, uv = [], []
        at = lambda i, j: i * C + j % C
        gone = {(i, (j0 + j) % C) for i in range(i0, i1) for j in range(width)}
        for i in range(R - 1):
            for j in range(C):
                if (i, j) not in gone:
                    faces.append((at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j)))
                    uv.append(((u[j], along[i] / 2), (u[j + 1], along[i] / 2), (u[j + 1], along[i + 1] / 2), (u[j], along[i + 1] / 2)))
        faces.append(tuple(at(0, j) for j in reversed(range(C))))
        uv.append(tuple((u[j], 0.0) for j in reversed(range(C))))

        def tube(name, loop, first, levels):
            """Rings from an opening in the palm to the fingertip."""
            f = NAMES.index(name)
            tu = lambda k: (f + 0.02 + 0.96 * k / n) / 5
            tv = lambda s: 0.505 + 0.49 * np.clip((s - 0.2) / 2.85, 0, 1)
            prev, sv = list(loop), list(first)
            for s in levels:
                base = len(verts)
                # The first rows follow the slope of the web, then level out before the joint.
                s = first + (0.94 - first) * (s - 0.5) / 0.44 if s < 0.9 and name != "thumb" else np.full(n, s)
                verts.extend(self.finger(name, s, phi))
                weights.extend([self.bones(name, x) for x in s])
                now = list(range(base, base + n))
                for k in range(n):
                    q = (k + 1) % n
                    faces.append((prev[k], prev[q], now[q], now[k]))
                    uv.append(((tu(k), tv(sv[k])), (tu(k + 1), tv(sv[q])), (tu(k + 1), tv(s[q])), (tu(k), tv(s[k]))))
                prev, sv = now, s
            verts.append(self.finger(name, 3.0, 0.0) * 0.5 + self.finger(name, 3.0, math.pi) * 0.5)
            weights.append(self.bones(name, 3.0))
            for k in range(n):
                faces.append((prev[k], prev[(k + 1) % n], len(verts) - 1))
                uv.append(((tu(k), tv(sv[k])), (tu(k + 1), tv(sv[k])), (tu(k + 0.5), tv(3.05))))

        for f in range(4):
            b = self.joints[NAMES[f]]
            s = (web[ring[f]] - b[0]) @ (b[1] - b[0]) / ((b[1] - b[0]) ** 2).sum()
            tube(NAMES[f], [at(R - 1, i) if i < C else R * C + i - C for i in ring[f]], s, rows)
        loop = [0] * n
        for k, e in enumerate(edge):
            loop[order[k]] = at(*e)
        tube("thumb", loop, np.full(n, 0.40), thumb_rows)
        roles = ["hand"] * len(faces)
        verts = np.array(verts)
        if sleeve is not None:
            verts, faces, uv, weights, roles = self._forearm(sleeve, lod, C, verts, faces, uv, weights)
        return verts, faces, uv, weights, roles

    def _forearm(self, t0, lod, C, verts, faces, uv, weights):
        """Carry the surface on from the wrist up the bare arm to `t0`, sharing the vertices at the wrist. Hand faces stay first."""
        bd = self.body
        reach = np.linalg.norm(bd.skeleton.tail["lowerarm_l"] - np.array(bd.skeleton.head["lowerarm_l"]))
        rows = np.linspace(t0, 2 + WRIST * self.L / reach, (20, 10, 6)[lod])[:-1]
        G = limb_grid(["upperarm_l", "lowerarm_l"], bd.skeleton, Wear(bd, "arm", 0.0, 0), rows[0], rows[-1], rows, C, 0.12 * bd.k)[:, -np.arange(C) % C]
        n, first = len(rows), len(verts)
        ring = self.world(verts[:C])
        around = np.concatenate(([0], np.cumsum(np.linalg.norm(np.roll(ring, -1, 0) - ring, axis=1))))
        down = np.concatenate(([0], np.cumsum(np.linalg.norm(np.diff(np.concatenate((G, ring[None])).mean(1), axis=0), axis=1))))
        at = lambda i, j: first + i * C + j % C if i < n else j % C
        lid = next(k for k, f in enumerate(faces) if len(f) == C)
        faces, uv, roles = faces[:lid] + faces[lid + 1:], uv[:lid] + uv[lid + 1:], ["hand"] * (len(faces) - 1)
        for i in range(n):
            for j in range(C):
                faces.append((at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j)))
                uv.append(((around[j], down[i]), (around[j + 1], down[i]), (around[j + 1], down[i + 1]), (around[j], down[i + 1])))
        faces.append(tuple(at(0, j) for j in reversed(range(C))))
        uv.append(tuple(tuple(x) for x in (G[0] - G[0].mean(0))[::-1, :2]))
        roles += ["skin"] * (n * C + 1)
        flat = G.reshape(-1, 3)
        return np.concatenate((verts, self.local(flat))), faces, uv, weights + list(bd.weights(flat, "arm")), roles

    def nail(self, name, m, role):
        """A thin curved plate that starts under the skin and ends just past the fingertip."""
        across, t = np.meshgrid(np.linspace(-1, 1, 5), np.linspace(0, 1, 5), indexing="ij")
        s = 2.42 + (0.51 - 0.10 * across ** 2) * t
        spread = 0.76 * np.sqrt(np.clip(1 - 0.30 * np.maximum(0, (t - 0.72) / 0.28) ** 2 - 0.20 * np.maximum(0, (0.3 - t) / 0.3) ** 2, 0.1, 1))
        # The plate keeps the finger's width while the fingertip under it rounds off.
        level = np.minimum(s, 2.70)
        c, along, side, back = self.frame(name, s)
        ref = self.finger(name, level, math.pi / 2 + across * spread)
        c0 = self.frame(name, level)[0]
        P = ref - c0 + c - back * (0.006 * t ** 3)[..., None]
        N = P - c
        N = N / np.linalg.norm(N, axis=-1, keepdims=True)
        P = P + N * (-0.0022 + 0.0052 * smooth(0.0, 0.22, t) - 0.0010 * np.abs(across) ** 3)[..., None]
        bone = ((f"{name}_03_l", 1.0),)
        patch(m, self.world(P[::-1]), N[::-1] @ self.axes, 0.0002, role, lambda p: [bone] * len(p), depth=0.0007)


def _ridge(q, a, b, wide=0.012):
    """1 along a line on the back of the hand, fading to the sides and both ends."""
    d = b - a
    t = (q[:, :2] - a) @ d / (d @ d)
    off = np.linalg.norm(q[:, :2] - a - np.clip(t, 0, 1)[:, None] * d, axis=1)
    return bump(off, 0, wide) * smooth(-0.05, 0.30, t) * smooth(1.25, 0.95, t)


def hands(m, bd, lod, role="hand", nail="nail", grow=0.0, sleeve=None):
    """Add both hands to `m`. `grow` thickens them for gloves; `sleeve` is where a bare arm comes out of its sleeve, in bones from the shoulder."""
    hand = Hand(bd, grow)
    q, faces, uv, weights, roles = hand.build(lod, sleeve)
    faces, uv = [f[::-1] for f in faces], [c[::-1] for c in uv]
    left = Mesh("hand")
    left.add(hand.world(q), faces, [role if r == "hand" else r for r in roles], True, weights, [c if r != "hand" or role == "hand" else None for c, r in zip(uv, roles)], uv_per_vertex=False)  # other finishes tile over the surface
    if nail and lod == 0:
        for name in NAMES:
            hand.nail(name, left, nail)
    v = np.array(left.verts)
    m.add(v, left.faces, left.roles, True, left.bones, left.uvs or None, uv_per_vertex=False)
    swap = [tuple((b[:-2] + "_r" if b.endswith("_l") else b, x) for b, x in w) for w in left.bones]
    m.add(v * np.array((1, -1, 1)), [f[::-1] for f in left.faces], left.roles, True, swap, [c and c[::-1] for c in left.uvs] or None, uv_per_vertex=False)


# --- skin -----------------------------------------------------------------------------------------------------------------------------
@lru_cache(maxsize=4)
def _paint(size, tone, old, frame, seed):
    """Colour and relief of the hand texture: the palm in the lower half, five fingers side by side in the upper half."""
    base = np.array(FINISHES[tone]["color"])
    dark = float(np.clip(1 - base.mean() / 0.45, 0, 1))
    V, U = np.mgrid[0:size, 0:size]
    U, V = (U + 0.5) / size, (V + 0.5) / size  # rows run upward, like texture v
    fingers = V >= 0.5
    # On fingers: phalanges from the knuckle and angle around. On the palm: across and along in hand lengths.
    lane = np.clip((U * 5).astype(int), 0, 4)
    phi = 2 * math.pi * np.clip((U * 5 - lane - 0.02) / 0.96, 0, 1)
    s = 0.2 + np.clip((V - 0.505) / 0.49, 0, 1) * 2.85
    a = np.clip(V * 2, 0, 1)
    along = WRIST + 0.80 * a
    back_side = U <= 0.5
    c = np.where(back_side, (U - 0.03) / 0.11, (0.97 - U) / 0.11)
    across = 0.185 - 0.105 * c
    under = np.where(fingers, smooth(0.25, -0.35, np.sin(phi)), smooth(0.47, 0.54, U) * smooth(1.01, 0.96, U))
    under = np.where(fingers, under, under * smooth(0.12, 0.34, a))
    over = 1 - under
    pos = np.stack((np.where(fingers, np.cos(phi) * 4.5 + lane * 31, across * 95), np.where(fingers, s * 13 + 60, along * 95), np.where(fingers, np.sin(phi) * 4.5, np.where(back_side, 0, 40.0))), -1)
    fine, soft, mid = noise(pos * 3.1, seed), noise(pos * 0.16, seed + 1), noise(pos * 0.62, seed + 2)

    pale = np.array((0.60, 0.345, 0.265))
    colour = base + (pale - base) * ((0.12 + 0.50 * dark) * under)[..., None]
    knuckle = np.where(fingers, 1.0 * bump(s, 1.0, 0.17) + 0.7 * bump(s, 2.0, 0.13), 0.75 * bump(along, 0.495, 0.045) * np.clip(np.cos((c % 1.0 - 0.5) * math.pi), 0, 1) ** 1.5 * back_side) * over
    tip = np.where(fingers, smooth(2.35, 2.95, s) * (0.55 + 0.45 * under), 0)
    rosy = np.where(fingers, 0.25, 0.35 * bump(np.hypot(across - 0.10, along - 0.20), 0.09, 0.05) + 0.35 * bump(along, 0.46, 0.06)) * under
    red = (0.75 * knuckle + 0.60 * tip + rosy) * (0.8 - 0.35 * dark) + 0.16 * mid + 0.12 * soft
    colour = colour * np.stack((1 + 0.06 * red, 1 - 0.24 * red, 1 - 0.22 * red), -1) * (1 - (0.10 + 0.22 * dark) * knuckle)[..., None]
    veins = np.zeros_like(U)
    warp = 0.030 * noise(np.stack((along * 9, 0 * along, across * 5), -1), seed + 5)
    for x0, x1 in ((0.02, 0.075), (-0.02, -0.035), (-0.06, -0.130), (0.05, -0.035)):
        veins = np.maximum(veins, bump(across + warp, x0 + (x1 - x0) * (along - 0.05) / 0.4, 0.0075))
    veins = veins * smooth(0.02, 0.12, along) * smooth(0.46, 0.36, along) * back_side * ~fingers * (0.45 + 0.35 * old + 0.25 * frame)
    colour = colour * (1 - np.stack((0.20 * veins, 0.10 * veins, 0.05 * veins), -1) * (1 - 0.6 * dark))

    # Creases: lines across the joints on both sides, and the lines of the palm.
    wave = 0.030 * noise(np.stack((phi * 2.0, s * 1.2, lane * 7.0), -1), seed + 6)
    fold = sum(k * bump(s + wave * 0.6, at, w) for at, k, w in ((0.62, 0.45, 0.016), (0.985, 1.0, 0.014), (1.035, 0.7, 0.012), (1.985, 1.0, 0.014))) * under * fingers
    lines = np.maximum(0, np.sin((s + wave) * 2 * math.pi / 0.062)) ** 2
    rough = lines * (bump(s, 1.0, 0.12) + 0.75 * bump(s, 2.0, 0.075)) * smooth(0.1, 0.8, np.sin(phi)) * fingers
    line = lambda x, y, w=0.0042: bump(np.hypot(*_nearest(across, along, x, y)), 0, w)
    palm = np.maximum.reduce([line((-0.20, -0.10, 0.0, 0.060), (0.400, 0.405, 0.432, 0.500)), line((0.165, 0.08, -0.03, -0.13), (0.385, 0.372, 0.330, 0.270)), line((0.165, 0.085, 0.030, 0.012, 0.030), (0.380, 0.335, 0.250, 0.140, 0.040)), 0.6 * line((-0.02, -0.03, -0.028), (0.10, 0.22, 0.40), 0.003)])
    palm = palm * ~fingers * ~back_side * (0.62 + 0.38 * noise(pos * 0.22, seed + 9))
    wrist = (bump(along, 0.010, 0.0035) + 0.7 * bump(along, -0.022, 0.0035)) * ~fingers * ~back_side
    crease = np.maximum.reduce([fold, palm, 0.7 * wrist])
    colour = colour * (1 - np.stack((0.26 * crease, 0.40 * crease, 0.42 * crease), -1)) * (1 - 0.13 * rough)[..., None]
    spots = smooth(0.34, 0.52, fbm(pos * 0.9 + 9, seed + 8, 3)) * 0.8 * old * over
    colour = colour * (1 - np.stack((0.20 * spots, 0.32 * spots, 0.38 * spots), -1)) * (1 + 0.035 * fine)[..., None]
    fade = np.where(fingers, 1.0, smooth(0.02, 0.22, a))[..., None]  # meets the forearm in its plain colour
    colour = base + (colour - base) * fade

    h = 0.000045 * fine + 0.00005 * mid - 0.00050 * crease - (0.00022 + 0.00016 * old) * rough + 0.00035 * veins
    h = h - old * 0.00012 * np.maximum(0, np.sin((across * 1.2 + along + 0.02 * soft) * 2 * math.pi / 0.017)) ** 2 * over * ~fingers
    wide, tall = np.where(fingers, 0.055 * 5, 0.42), np.where(fingers, 0.092 * 2, 0.30)
    normal = normal_map(h * fade[..., 0], wide / size, tall / size, wrap=False)
    return srgb(np.clip(colour, 0, 1)), normal


def _nearest(x, y, px, py):
    """Offset from the nearest point of a polyline, smoothed by many short pieces."""
    t = np.linspace(0, len(px) - 1, 40)
    # Catmull-Rom through the points keeps the lines curved.
    def curve(v):
        v = np.array(v, float)
        e = np.concatenate(([2 * v[0] - v[1]], v, [2 * v[-1] - v[-2]]))
        i = np.minimum(t.astype(int), len(v) - 2)
        f = t - i
        a, b, c, d = e[i], e[i + 1], e[i + 2], e[i + 3]
        return 0.5 * (2 * b + (c - a) * f + (2 * a - 5 * b + 4 * c - d) * f ** 2 + (3 * b - a - 3 * c + d) * f ** 3)
    cx, cy = curve(px), curve(py)
    best, ox, oy = np.full(x.shape, 9.0), np.zeros(x.shape), np.zeros(x.shape)
    for ax, ay, bx, by in zip(cx, cy, cx[1:], cy[1:]):
        dx, dy = bx - ax, by - ay
        f = np.clip(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0, 1)
        ex, ey = x - ax - f * dx, y - ay - f * dy
        d = ex * ex + ey * ey
        near = d < best
        best, ox, oy = np.where(near, d, best), np.where(near, ex, ox), np.where(near, ey, oy)
    return ox, oy


def hand_images(bd, size, tone, seed):
    old = round(float(np.clip((bd.p.get("age", 35) - 35) / 40, 0, 1)), 3)
    key = (size, tone, old, round(float(bd.p["frame"]), 3), int(seed))
    return {"hand": lambda: _paint(*key)[0], "hand_normal": lambda: _paint(*key)[1]}
