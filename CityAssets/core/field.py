# SPDX-License-Identifier: Apache-2.0
"""Signed distance fields and radial surfaces: the sculpting layer for organic shapes.

Forms are described as smooth unions of simple solids. Quad grids are then projected onto the result along rays, so topology stays clean and
independent of the sculpture, and coarser levels of detail sample the same surface.
"""
from __future__ import annotations

import numpy as np

from .mesh import interpolate


def smooth(a, b, x):
    """Smoothstep from 0 at `a` to 1 at `b` (either order)."""
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def bump(x, centre, width):
    return np.exp(-(((np.asarray(x, float) - centre) / width) ** 2))


def smin(a, b, k):
    """Smooth union: the seam between two solids is filled over a distance of about `k`."""
    t = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b + (a - b) * t - k * t * (1 - t)


def smax(a, b, k):
    return -smin(-a, -b, k)


class Profile:
    """Smooth curve through (x, value) points, tabulated for speed."""

    def __init__(self, points):
        self.x = np.linspace(points[0][0], points[-1][0], 161)
        self.y = np.array([interpolate(points, t) for t in self.x])

    def __call__(self, x):
        return np.interp(x, self.x, self.y)


def ellipsoid(p, centre, radii, tilt=0.0):
    """`tilt` turns the solid about the Y axis, in radians."""
    q = p - np.asarray(centre, float)
    if tilt:
        c, s = np.cos(tilt), np.sin(tilt)
        q = np.stack((q[:, 0] * c - q[:, 2] * s, q[:, 1], q[:, 0] * s + q[:, 2] * c), 1)
    r = np.asarray(radii, float)
    a = np.sqrt(((q / r) ** 2).sum(1))
    b = np.sqrt(((q / (r * r)) ** 2).sum(1))
    return a * (a - 1) / np.maximum(b, 1e-9)


def cone(p, a, b, ra, rb):
    """Capsule whose radius changes from `ra` to `rb`."""
    a, d = np.asarray(a, float), np.asarray(b, float) - np.asarray(a, float)
    t = np.clip(((p - a) @ d) / (d @ d), 0, 1)
    return np.sqrt(((p - a - t[:, None] * d) ** 2).sum(1)) - (ra + (rb - ra) * t)


class Tube:
    """Solid around a segment with separate front, back, outer and inner radii that vary along it."""

    def __init__(self, a, b, rows, front=(1.0, 0.0, 0.0)):
        """`rows` holds (fraction, front, back, outer, inner)."""
        self.a, self.b = np.asarray(a, float), np.asarray(b, float)
        self.length = float(np.linalg.norm(self.b - self.a))
        self.d = (self.b - self.a) / self.length
        f = np.asarray(front, float)
        f = f - self.d * (f @ self.d)
        self.u = f / np.linalg.norm(f)
        self.v = np.cross(self.u, self.d)
        if self.v[1] < 0:
            self.v = -self.v
        self.lo, self.hi = rows[0][0], rows[-1][0]
        self.radii = [Profile([(r[0], r[i]) for r in rows]) for i in (1, 2, 3, 4)]

    def __call__(self, p):
        q = p - self.a
        t = (q @ self.d) / self.length
        u, v = q @ self.u, q @ self.v
        tc = np.clip(t, self.lo, self.hi)
        ru = np.where(u > 0, self.radii[0](tc), self.radii[1](tc))
        rv = np.where(v > 0, self.radii[2](tc), self.radii[3](tc))
        n = np.sqrt((u / ru) ** 2 + (v / rv) ** 2)
        d = np.where(n > 1e-6, np.sqrt(u * u + v * v) * (1 - 1 / np.maximum(n, 1e-6)), -np.minimum(ru, rv))
        beyond = np.abs(t - tc) * self.length
        return np.where(beyond > 0, np.sqrt(np.maximum(d, 0) ** 2 + beyond ** 2) + np.minimum(d, 0) * 0.0, d)


def cast(field, origin, direction, reach, samples=20, steps=12):
    """Distance along each ray to the outermost surface crossing within `reach`; zero where the ray never is inside."""
    origin, direction = np.broadcast_arrays(np.asarray(origin, float), np.asarray(direction, float))
    n = len(direction)
    r = np.linspace(0, 1, samples + 1)[1:] * reach
    if n <= 64:  # one call for all samples is much faster for a handful of rays
        inside = (field((origin[:, None] + direction[:, None] * r[None, :, None]).reshape(-1, 3)) < 0).reshape(n, samples)
    else:
        inside = np.stack([field(origin + direction * x) < 0 for x in r], 1)
    last = samples - 1 - np.argmax(inside[:, ::-1], 1)
    hit = inside.any(1)
    lo = np.where(hit, r[last], 0.0)
    hi = np.where(hit, np.where(last + 1 < samples, r[np.minimum(last + 1, samples - 1)], reach), r[0])
    if n <= 64:
        cells = 16
        for _ in range((steps + 3) // 4):
            t = lo[:, None] + (hi - lo)[:, None] * np.arange(1, cells)[None] / cells
            ins = (field((origin[:, None] + direction[:, None] * t[..., None]).reshape(-1, 3)) < 0).reshape(n, cells - 1)
            k = np.where(ins.any(1), cells - 1 - np.argmax(ins[:, ::-1], 1), 0)
            lo, hi = lo + (hi - lo) * k / cells, lo + (hi - lo) * (k + 1) / cells
        return (lo + hi) / 2
    for _ in range(steps):
        mid = (lo + hi) / 2
        ins = field(origin + direction * mid[:, None]) < 0
        lo, hi = np.where(ins, mid, lo), np.where(ins, hi, mid)
    return (lo + hi) / 2


def _slope(field, p, e):
    if len(p) <= 400:
        q = np.concatenate([p + s * d for d in np.eye(3) * e for s in (1, -1)])
        f = field(q).reshape(6, len(p))
        return np.stack((f[0] - f[1], f[2] - f[3], f[4] - f[5]), 1)
    return np.stack([field(p + d) - field(p - d) for d in np.eye(3) * e], 1)


def gradient(field, p, e=4e-4):
    g = _slope(field, p, e)
    return g / np.maximum(np.linalg.norm(g, axis=1, keepdims=True), 1e-12)


def settle(field, p, rounds=4):
    """Move points onto the surface along the field's gradient."""
    e = 4e-4
    for _ in range(rounds):
        g = _slope(field, p, e) / (2 * e)
        step = field(p)[:, None] * g / np.maximum((g ** 2).sum(1, keepdims=True), 0.05)
        n = np.linalg.norm(step, axis=1, keepdims=True)
        p = p - step * np.minimum(1, 0.006 / np.maximum(n, 1e-9))
    return p


# --- noise ----------------------------------------------------------------------------------------------------------------------------
def _hash(ix, iy, iz, seed):
    """Uniform 0..1 from lattice coordinates, in 32-bit wrapping arithmetic so that every platform agrees."""
    u = np.uint32
    h = ix.astype(u) * u(374761393) + iy.astype(u) * u(668265263) + iz.astype(u) * u(2147483647) + u(int(seed) * 1274126177 & 0xFFFFFFFF)
    h = (h ^ (h >> u(13))) * u(1274126177)
    h = (h ^ (h >> u(16))) * u(2246822519)
    return (h ^ (h >> u(15))) * (1 / 4294967295.0)


def noise(p, seed=0, wrap=None):
    """Value noise in -1..1. `wrap` makes the lattice periodic, for tiles."""
    p = np.asarray(p, float)
    i = np.floor(p)
    f = p - i
    f = f * f * f * (f * (f * 6 - 15) + 10)
    i = i.astype(np.int64)
    out = 0.0
    for c in range(8):
        o = ((c >> 0) & 1, (c >> 1) & 1, (c >> 2) & 1)
        j = [i[..., a] + o[a] for a in range(3)]
        if wrap:
            w3 = wrap if isinstance(wrap, tuple) else (wrap,) * 3
            j = [x % n for x, n in zip(j, w3)]
        w = 1.0
        for a in range(3):
            w = w * (f[..., a] if o[a] else 1 - f[..., a])
        out = out + w * _hash(*j, seed)
    return out * 2 - 1


def fbm(p, seed=0, octaves=4, wrap=None):
    p = np.asarray(p, float)
    total, amp = 0.0, 0.5
    for o in range(octaves):
        total = total + amp * noise(p * 2 ** o, seed + o * 17, wrap * 2 ** o if wrap else None)
        amp *= 0.5
    return total
