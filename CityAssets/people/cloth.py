# SPDX-License-Identifier: Apache-2.0
"""Tools for laying garments, panels and straps over a body field."""
from __future__ import annotations

import math

import numpy as np

from ..core.field import bump, cast, fbm, gradient, noise, settle, smooth


def wrap(m, P, role, bones, inward=0.012, close=(True, True), uv=True, level=False):
    """Add a grid of rows x columns that is closed around its columns. Open ends are turned inward by `inward` metres and capped,
    which gives hems a visible thickness and keeps the solid closed; `level` turns them straight toward the body's axis. `role` may be a function of (row, column)."""
    rows, cols = P.shape[:2]
    rings = [P[i] for i in range(rows)]
    if inward:
        def turned(ring, nxt):
            c = ring.mean(0)
            d = ring - c
            if level:
                d = d * np.array((1, 1, 0))
                return ring - d * np.minimum(1, inward / np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-6))
            step = (nxt - ring).mean(0)
            step = step / max(1e-9, np.linalg.norm(step))
            return c + d * (1 - inward / np.maximum(np.linalg.norm(d, axis=1, keepdims=True), inward * 1.01)) + step * inward * 0.7
        if close[0]:
            rings.insert(0, turned(P[0], P[1]))
        if close[1]:
            rings.append(turned(P[-1], P[-2]))
            if level:  # a second turn deep inside, so that nothing spans an open neckline
                rings.append(rings[-1] * np.array((0.3, 0.3, 1)))
    G = np.stack(rings)
    n = len(G)
    faces, roles, uvs = [], [], []
    f = role if callable(role) else lambda i, j: role
    lead = 1 if inward and close[0] else 0
    around = np.linalg.norm(np.roll(G, -1, 1) - G, axis=2).mean(0)
    u = np.concatenate(([0], np.cumsum(around)))
    v = np.concatenate(([0], np.cumsum(np.linalg.norm(G[1:] - G[:-1], axis=2).mean(1))))
    for i in range(n - 1):
        for j in range(cols):
            k = (j + 1) % cols
            faces.append((i * cols + j, i * cols + k, (i + 1) * cols + k, (i + 1) * cols + j))
            roles.append(f(min(max(i - lead, 0), rows - 2), j))
            uvs.append(((u[j], v[i]), (u[j + 1], v[i]), (u[j + 1], v[i + 1]), (u[j], v[i + 1])))
    for ring, flip in ((0, True), (n - 1, False)):
        loop = [ring * cols + j for j in range(cols)]
        faces.append(tuple(loop[::-1] if flip else loop))
        roles.append(f(0 if flip else rows - 2, 0))
        uvs.append(None)
    pts = G.reshape(-1, 3)
    m.add(pts.tolist(), faces, roles, True, bones(pts), uvs if uv else None, uv_per_vertex=False)
    return G


def patch(m, P, normal, lift, role, bones, uv=None, depth=0.003, smooth_=True):
    """A thin closed solid over a surface grid: raised by `lift`, with sides that run `depth` below the surface."""
    a, b = P.shape[:2]
    top, low = P + normal * lift, P - normal * depth
    pts = np.concatenate((top.reshape(-1, 3), low.reshape(-1, 3)))
    n = a * b
    at = lambda i, j: i * b + j
    faces = [(at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)) for i in range(a - 1) for j in range(b - 1)]
    span = lambda q: [np.concatenate(([0], np.cumsum(np.linalg.norm(np.diff(q.mean(1 - ax), axis=0), axis=1)))) for ax in (0, 1)]
    if uv is None:
        su, sv = span(top)
        tex = np.stack(np.meshgrid(su, sv, indexing="ij"), -1)
    else:
        tex = np.stack(np.meshgrid(np.linspace(uv[0], uv[2], a), np.linspace(uv[1], uv[3], b), indexing="ij"), -1)
    corners = [tuple(tuple(tex[i, j]) for i, j in ((i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1))) for i in range(a - 1) for j in range(b - 1)]
    under = [tuple(n + v for v in f)[::-1] for f in faces]
    edge = [at(i, 0) for i in range(a)] + [at(a - 1, j) for j in range(1, b)] + [at(i, b - 1) for i in range(a - 2, -1, -1)] + [at(0, j) for j in range(b - 2, 0, -1)]
    where = {}
    for i in range(a):
        for j in range(b):
            where[at(i, j)] = tuple(tex[i, j])
    sides = [(edge[(k + 1) % len(edge)], edge[k], n + edge[k], n + edge[(k + 1) % len(edge)]) for k in range(len(edge))]
    rim = [(where[f[0]], where[f[1]], where[f[1]], where[f[0]]) for f in sides]
    m.add(pts.tolist(), faces + under + sides, role, smooth_, bones(pts), corners + [c[::-1] for c in corners] + rim, uv_per_vertex=False)


def panel(m, field, at, u, v, size, role, bones, lift=0.0025, grid=(5, 5), shape=None, uv=None, depth=0.003, normal=None):
    """Lay a shaped piece of size (width along u, height along v) on the surface nearest to `at`."""
    u, v = (np.asarray(x, float) / np.linalg.norm(x) for x in (u, v))
    s, t = np.meshgrid(np.linspace(-0.5, 0.5, grid[0]), np.linspace(-0.5, 0.5, grid[1]), indexing="ij")
    if shape:
        s, t = shape(s, t)
    q = np.asarray(at, float) + s[..., None] * size[0] * u + t[..., None] * size[1] * v
    q = settle(field, q.reshape(-1, 3), 7)
    n = gradient(field, q) if normal is None else np.broadcast_to(normal, q.shape)
    patch(m, q.reshape(*s.shape, 3), n.reshape(*s.shape, 3), lift, role, bones, uv, depth)


def block(m, field, at, size, role, bones, bevel=0.006, sink=0.004, up=(0, 0, 1), tilt=0.0):
    """A rounded box of (width, height, depth) sitting on the surface nearest to `at`; returns its centre and outward direction."""
    p = settle(field, np.array([at], float), 8)
    n = gradient(field, p)[0]
    p = p[0]
    up = np.asarray(up, float)
    r = np.cross(up, n)
    r /= np.linalg.norm(r)
    w = np.cross(n, r)
    if tilt:
        r, w = r * math.cos(tilt) + w * math.sin(tilt), w * math.cos(tilt) - r * math.sin(tilt)
    c = p + n * (size[2] / 2 - sink)
    solid(m, c, r, w, n, size, role, bones, bevel)
    return c, r, w, n


def solid(m, c, r, w, n, size, role, bones, bevel=0.005):
    """Box with rounded edges on given axes: width along r, height along w, depth along n."""
    hx, hy, hz = (s / 2 for s in size)
    b = min(bevel, hx * 0.9, hy * 0.9, hz * 0.9)
    rings = []
    for z, cut in ((-hz, b * 0.6), (-hz + b * 0.6, 0), (hz - b, 0), (hz - b * 0.3, b * 0.45), (hz, b * 1.1)):
        x, y = hx - cut, hy - cut
        e = b
        pts = [(x, -y + e), (x, y - e), (x - e * 0.3, y - e * 0.3), (x - e, y), (-x + e, y), (-x + e * 0.3, y - e * 0.3), (-x, y - e), (-x, -y + e), (-x + e * 0.3, -y + e * 0.3), (-x + e, -y), (x - e, -y), (x - e * 0.3, -y + e * 0.3)]
        rings.append([tuple(np.asarray(c) + r * a + w * q + n * z) for a, q in pts])
    bone = bones if isinstance(bones, str) else [bones(np.array([c]))[0]] * (len(rings) * 12)
    m.loft(rings, role, True, bone=bone)


def tube(m, pts, radius, role, bones, n=8, flat=1.0):
    """Cord, hose or strap through points."""
    pts = np.asarray(pts, float)
    d = np.gradient(pts, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    ref = np.array((0.0, 0, 1)) if abs(d[0][2]) < 0.8 else np.array((1.0, 0, 0))
    rings = []
    for p, t in zip(pts, d):
        a = np.cross(ref, t)
        a /= max(1e-9, np.linalg.norm(a))
        b = np.cross(t, a)
        ref = b
        k = 2 * np.pi * np.arange(n) / n
        rings.append([tuple(x) for x in p + radius * (np.cos(k)[:, None] * a + flat * np.sin(k)[:, None] * b)])
    allp = np.array(rings).reshape(-1, 3)
    m.loft(rings, role, True, bone=bones if isinstance(bones, str) else bones(allp))


def crease(n):
    """Turns even waves into cloth: rounded ridges that meet in narrow valleys. Mean about zero."""
    r = np.sqrt(n * n * 2.2 + 0.030)
    return np.minimum(r, 1.0) * 1.7 - 0.85


class Wear:
    """A garment surface: the body, plus room, plus folds. Panels and pockets attach to the same surface."""

    def __init__(self, bd, base, ease, folds=1.0, seed=0, flare=0.0, side=0, loose=0.0):
        self.bd, self.base, self.ease, self.amount, self.seed, self.flare, self.side, self.loose = bd, base, ease, folds, seed, flare, side, loose

    def folds(self, p):
        """Slack bunches where a joint bends or a garment is gathered, along lines around the limb, and hangs in long creases elsewhere."""
        bd, k, h = self.bd, self.bd.k, self.bd.h
        x, ay, z = p[:, 0] / k, np.abs(p[:, 1]) / k, p[:, 2] / h
        side = np.sign(p[:, 1])
        wob = 0.35 * noise(np.stack((x * 11 + side * 4, ay * 11, z * 7), 1), self.seed + 1)
        big = 0.5 + 0.5 * noise(np.stack((x * 8 + side * 6, ay * 8, z * 9), 1), self.seed + 8)  # some places crease, others lie flat
        line = lambda u, v, w, n: crease(noise(np.stack((u, v, w), 1), self.seed + n))
        if self.base == "leg":
            knee, crotch, hem = bump(z, 0.285, 0.055), bump(z, 0.470, 0.040), bump(z, 0.075, 0.050)
            front = smooth(-0.02, 0.05, x)
            rings = line(x * 8 + side * 9, ay * 8, z * 40 + x * 20 + ay * 9 + wob * 5, 2)
            fan = line(x * 10 + side * 5, ay * 10 + z * 14, z * 34 - ay * 60, 9)  # from the crotch outward
            down = line(x * 24 + side * 3, ay * 24, z * 4.5 + wob, 3)
            pull = line(x * 7 + side * 8 + ay * 5, ay * 9, z * 30 + x * 26 * side + wob * 4, 12)  # slanting across the thigh
            return k * (0.0062 * bump(z, 0.395, 0.050) * (0.35 + 0.65 * big) * pull + (0.0088 * knee * (1.25 - 0.6 * front) + 0.0100 * hem + 0.0022 * big) * rings + 0.0085 * crotch * front * fan + (0.0028 + 0.0036 * big) * down)
        if self.base == "arm":
            s, e, w = (np.array(bd.skeleton.head[b]) for b in ("upperarm_l", "lowerarm_l", "hand_l"))
            q = p * np.stack((np.ones(len(p)), side, np.ones(len(p))), 1) - s
            a = q @ (w - s) / np.linalg.norm(w - s) ** 2
            elbow, cuff, cap = bump(a, 0.54, 0.14), bump(a, 0.93, 0.09), bump(a, 0.10, 0.10)
            rings = line(x * 8 + side * 9, z * 7, a * 14 + x * 12 + wob * 2, 4)
            down = line(x * 22 + side * 2, (z + a) * 14, a * 3.5 + wob, 10)
            return k * ((0.0090 * elbow + 0.0062 * cuff + 0.0022 * big + 0.0010) * rings + (0.0026 + 0.0022 * cap + 0.0024 * big) * down)
        waist, pit = bump(z, 0.600, 0.045), np.exp(-(((ay - 0.135) / 0.065) ** 2 + ((z - 0.745) / 0.055) ** 2))
        long = line(x * 14 + side * 5, p[:, 1] / k * 14, z * 5 + wob, 5)
        slant = line(x * 6 + side * 7, (z * 1.75 - 0.9 * ay) * 25 + wob, ay * 5, 6)
        across = line(x * 5 + 2, p[:, 1] / k * 5, z * 52 + 10 * ay + wob * 2, 7)
        drape = smooth(0.71, 0.58, z)
        return k * ((0.0016 + 0.0060 * drape * (0.4 + 0.6 * big)) * long + (0.0085 * pit + 0.0026 * big * smooth(0.64, 0.72, z)) * slant + 0.0075 * waist * big * across)

    def __call__(self, p):
        bd = self.bd
        if self.base == "leg":
            d = _blend(bd.leg(p), bd.trunk(p), 0.030 * bd.k)
        elif self.base == "arm":
            d = bd.arm(p)
        else:
            d = bd.trunk(p) if self.base == "vest" else bd.shoulders(p)
            low = p[:, 2] < 0.56 * bd.h
            if low.any():
                d = np.where(low, _blend(d, bd.leg(p), 0.03 * bd.k), d)
        ease = self.ease(p) if callable(self.ease) else self.ease
        if self.loose:  # cloth hangs from the chest and passes outside the waistband instead of following the waist
            f = p[:, 2] / bd.h
            ease = ease + self.loose * bd.k * (0.009 * smooth(0.645, 0.600, f) + 0.012 * bump(f, 0.635, 0.045) * (p[:, 0] > -0.02))
        elif self.base == "top":  # tucked in: pulled flat under the waistband
            ease = ease * (1 - 0.95 * smooth(0.618, 0.603, p[:, 2] / bd.h))
        if self.flare:
            ease = ease + self.flare * smooth(0.60, 0.42, p[:, 2] / bd.h)
        d = d - ease - (self.amount * self.folds(p) if self.amount else 0)
        return np.maximum(d, 0.0004 - p[:, 1] * self.side) if self.side else d  # legs meet at the middle plane


def _blend(a, b, k):
    t = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b + (a - b) * t - k * t * (1 - t)


def trunk_grid(bd, wear, lo, neck, rows, cols, split=0.36):
    """Points of a garment around the torso from height fraction `lo` up to the neckline. `neck(az)` gives (radius, height fraction)."""
    k, h = bd.k, bd.h
    az = 2 * np.pi * np.arange(cols) / cols
    r, zf = neck(az)
    pit = np.minimum(0.752, zf - 0.008)  # under a low neckline the rows stop at its edge
    level = np.minimum(0.668, pit - 0.02)  # rows stay level up to here, so that stripes and hems run straight
    low = int(round(rows * (1 - split)))
    O, D = [], []
    ring = np.stack((np.cos(az), np.sin(az), 0 * az), 1)
    axis = lambda f: np.stack((0 * az, 0 * az, f * h), 1)
    for i in range(low):
        f = lo + (0.752 - lo) * i / low
        O.append(axis(np.where(f > level, level + (f - level) * (pit - level) / (0.752 - level), f)))
        D.append(ring)
    target = np.stack((r * np.cos(az) - 0.012 * k, r * np.sin(az), (zf - pit) * h), 1)
    target /= np.linalg.norm(target, axis=1, keepdims=True)
    for i in range(rows - low + 1):
        t = i / (rows - low)
        d = ring * (1 - t) + target * t
        O.append(axis(pit))
        D.append(d / np.linalg.norm(d, axis=1, keepdims=True))
    O, D = np.stack(O), np.stack(D)
    dist = cast(wear, O.reshape(-1, 3), D.reshape(-1, 3), 0.36 * k, samples=18, steps=11)
    G = O + D * dist.reshape(len(O), cols, 1)
    if lo < 0.52 and cols > 20:  # a loose hem hangs across the gap between the legs
        reach = cols // 8
        for centre, way in ((0, 1), (cols // 2, -1)):
            for i in np.nonzero(O[:, centre, 2] < 0.53 * h)[0]:
                a, b = G[i, (centre - reach) % cols, 0], G[i, (centre + reach) % cols, 0]
                share = float(smooth(0.53, 0.49, O[i, centre, 2] / h))
                for n in range(1 - reach, reach):
                    j = (centre + n) % cols
                    straight = a + (b - a) * (n + reach) / (2 * reach)
                    G[i, j, 0] += way * max(0.0, way * (straight - G[i, j, 0])) * share
    return G


def limb_grid(bones, sk, wear, t0, t1, rows, cols, reach, start=(1.0, 0, 0)):
    """Points of a sleeve or a leg along a chain of bones; t counts bones along the chain."""
    pts = [np.array(sk.head[b]) for b in bones] + [np.array(sk.tail[bones[-1]])]
    ts = np.linspace(t0, t1, rows) if np.isscalar(rows) else np.asarray(rows)
    O, D = [], []
    seg = [(b - a) for a, b in zip(pts, pts[1:])]
    dirs = [s / np.linalg.norm(s) for s in seg]
    for t in ts:
        i = int(np.clip(math.floor(t), 0, len(seg) - 1))
        c = pts[i] + seg[i] * (t - i)
        d = dirs[i]
        if len(dirs) > 1:
            w = float(smooth(0.70, 1.30, t))
            d = dirs[0] * (1 - w) + dirs[1] * w
            d = d / np.linalg.norm(d)
        u = np.asarray(start, float) - d * (np.asarray(start, float) @ d)
        u /= np.linalg.norm(u)
        v = np.cross(d, u)
        a = 2 * np.pi * np.arange(cols) / cols
        O.append(np.broadcast_to(c, (cols, 3)))
        D.append(np.cos(a)[:, None] * u + np.sin(a)[:, None] * v)
    O, D = np.stack(O), np.stack(D)
    dist = cast(wear, O.reshape(-1, 3), D.reshape(-1, 3), reach, samples=14, steps=11)
    return O + D * dist.reshape(len(O), cols, 1)


def solidify(m, P, keep, thick, role, bones, field=None):
    """Cut pieces out of a wrapped grid and give what is left a thickness. `keep(row, column)` is an array of kept faces."""
    rows, cols = P.shape[:2]
    du = np.roll(P, -1, 1) - np.roll(P, 1, 1)
    dv = np.gradient(P, axis=0)
    n = np.cross(du, dv)
    n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-9)
    pts = np.concatenate((P.reshape(-1, 3), (P - n * thick).reshape(-1, 3)))
    N = rows * cols
    at = lambda i, j: i * cols + j % cols
    f = role if callable(role) else lambda i, j: role
    faces, roles = [], []
    border = {}
    for i, j in zip(*np.nonzero(keep)):
        q = (at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j))
        faces += [q, tuple(N + x for x in q)[::-1]]
        roles += [f(i, j)] * 2
        for a, b in zip(q, q[1:] + q[:1]):
            if (b, a) in border:
                del border[(b, a)]
            else:
                border[(a, b)] = f(i, j)
    for (a, b), r in border.items():
        faces.append((b, a, N + a, N + b))
        roles.append(r)
    m.add(pts.tolist(), faces, roles, True, bones(pts))
