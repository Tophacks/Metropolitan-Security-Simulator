# SPDX-License-Identifier: Apache-2.0
"""The plain torso that worn equipment is shaped on. People differ from it; the attachment points of each person carry the difference as a scale."""
from __future__ import annotations

import math

from ..core.mesh import interpolate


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
