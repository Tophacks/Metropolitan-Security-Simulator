# SPDX-License-Identifier: Apache-2.0
"""Hair: a combed shell that follows the scalp, with strand cards over it to break up the outline, and beards from the same cards."""
from __future__ import annotations

import math

import numpy as np

from ..core.field import bump, cast, fbm, gradient, noise, settle, smooth
from ..core.mesh import Mesh
from .skin import hairline

#: style -> thickness in metres, length of cards in metres, how the hair falls
STYLES = {
    "crop": dict(thick=0.005, card=0.012, part=0.0, cards=260), "short": dict(thick=0.013, card=0.034, part=0.35, cards=460), "swept": dict(thick=0.020, card=0.048, part=0.0, back=True, cards=460), "curly": dict(thick=0.024, card=0.020, part=0.0, curl=True, cards=620),
    "bun": dict(thick=0.009, card=0.040, part=0.0, back=True, cards=300, bun=True), "bob": dict(thick=0.017, card=0.055, part=0.25, cards=420, fall=0.13), "long": dict(thick=0.017, card=0.070, part=0.10, cards=440, fall=0.27), "ponytail": dict(thick=0.009, card=0.040, part=0.0, back=True, cards=300, tail=True),
}


def _random(seed, n, k):
    """Uniform numbers from the lattice hash: identical on every platform."""
    i = np.arange(n)
    from ..core.field import _hash
    return _hash(i, i * 0 + k, i * 0 + 7, seed)


def flow(p, st):
    """Direction hair lies in at a point on the scalp."""
    part = 0.045 * st["part"]
    side = np.where(p[:, 1] > part, 1.0, -1.0)
    down = smooth(0.225, 0.150, p[:, 2])
    if st.get("back"):
        return np.stack((-np.ones(len(p)), 0.12 * p[:, 1] / 0.07, -0.25 - 0.4 * down), 1)
    front = smooth(0.0, 0.07, p[:, 0])
    return np.stack((0.55 * front - 0.35 * (1 - front), side * (1.0 - 0.75 * down), -0.35 - 1.2 * down), 1)


def hair_parts(hd, bd, style, lod, seed, recede=0.0, hat=None):
    """`hat` is the local height above which headwear covers the hair. Returns (solid mesh, card mesh)."""
    st = STYLES[style]
    if hat:
        st = {**st, "thick": min(st["thick"], 0.007), "cards": st["cards"] // 2, "curl": False}
    shell, cards = Mesh("hair"), Mesh("hair_strands", sheet=True)
    cols, rows = ((72, 34), (40, 18), (18, 8))[lod]

    def swell(p):
        """Height of the hair above the scalp."""
        inside = hairline(p, recede)
        t = st["thick"] * (0.50 + 0.50 * smooth(0.13, 0.215, p[:, 2])) * smooth(-0.001, 0.020, inside)
        if st.get("curl"):
            t = t * (1 + 0.30 * noise(p * 95, seed + 2) + 0.18 * noise(p * 210, seed + 3))
        else:
            f = flow(p, st)
            f /= np.linalg.norm(f, axis=1, keepdims=True)
            across = np.cross(f, p - np.array((0, 0, 0.12)))
            across /= np.maximum(np.linalg.norm(across, axis=1, keepdims=True), 1e-6)
            u = (p * across).sum(1)
            t = t * (1 + 0.22 * noise(np.stack((u * 230, p[:, 0] * 14, p[:, 2] * 14), 1), seed + 2) + 0.12 * noise(np.stack((u * 520, p[:, 0] * 20, p[:, 2] * 20), 1), seed + 3))
            part = 0.045 * st["part"]
            if st["part"]:
                t = t * (1 - 0.65 * bump(p[:, 1], part, 0.0035) * smooth(0.18, 0.20, p[:, 2]))
        return t - 0.0016 * smooth(0.004, -0.004, inside)

    # Shell: rings from the crown down to just below the hairline.
    s = -1 + 2 * np.arange(cols) / cols
    az = math.pi * s
    z_edge = np.array([_edge(hd, a, recede) for a in az])
    O, D = [], []
    for i in range(rows + 1):
        t = (i + 0.35) / (rows + 0.35)
        top = np.array((0.0, 0.0, 0.118))
        el_edge = np.arctan2(z_edge - 0.118, 0.085)
        el = math.pi / 2 + (el_edge - math.pi / 2) * t
        D.append(np.stack((np.cos(az) * np.cos(el), np.sin(az) * np.cos(el), np.sin(el)), 1))
        O.append(np.broadcast_to(top, (cols, 3)))
    O, D = np.stack(O), np.stack(D)
    r = cast(hd.field, O.reshape(-1, 3), D.reshape(-1, 3), 0.17, samples=22, steps=11)
    base = O.reshape(-1, 3) + D.reshape(-1, 3) * r[:, None]
    n = gradient(hd.field, base)
    up = swell(base)
    P = (base + n * up[:, None]).reshape(rows + 1, cols, 3)
    pts = [tuple(x) for x in hd.world(P.reshape(-1, 3))]
    faces = [(i * cols + j, i * cols + (j + 1) % cols, (i + 1) * cols + (j + 1) % cols, (i + 1) * cols + j)[::-1] for i in range(rows) for j in range(cols)]
    crown = len(pts)
    pts.append(tuple(hd.world(P[0].mean(0) + np.array((0, 0, 0.0006)))))
    faces += [(crown, (j + 1) % cols, j)[::-1] for j in range(cols)]
    inner = len(pts)
    pts.append(tuple(hd.world(np.array((0.0, 0.0, 0.12)))))
    last = rows * cols
    faces += [(inner, last + j, last + (j + 1) % cols)[::-1] for j in range(cols)]
    shell.add(pts, faces, "scalp", True, "head")

    if st.get("bun") or st.get("tail"):
        c = np.array((-0.112, 0, 0.120 if st.get("bun") else 0.150))
        if st.get("bun"):
            q, m2 = (22, 12, 7)[lod], (12, 7, 4)[lod]
            rings = []
            for i in range(m2 + 1):
                a = math.pi * (0.04 + 0.92 * i / m2)
                b = 2 * np.pi * np.arange(q) / q
                d = np.stack((np.full(q, math.cos(a)), np.cos(b) * math.sin(a), np.sin(b) * math.sin(a)), 1)
                swirl = 1 + 0.05 * np.sin(b * 3 + a * 7) + 0.03 * noise(d * 9, seed + 9)
                rings.append([tuple(x) for x in hd.world(c + d * np.array((0.026, 0.036, 0.034)) * swirl[:, None])])
            shell.loft(rings, "scalp", True, bone="head")
        else:
            q, rings = (14, 9, 5)[lod], []
            for i in range(9 if lod < 2 else 4):
                t = i / (8 if lod < 2 else 3)
                at = c + np.array((-0.030 * math.sin(min(1, t * 1.6) * math.pi / 2) - 0.012 * t, 0, 0.010 * math.sin(t * 3) - 0.200 * t ** 1.3))
                w = 0.020 * (0.55 + 1.2 * t * (1 - t) * 2) * (1 - 0.6 * t ** 4)
                b = 2 * np.pi * np.arange(q) / q
                rings.append([tuple(x) for x in hd.world(at + np.stack((np.cos(b) * w * 0.8, np.sin(b) * w, 0 * b), 1) * (1 + 0.10 * np.sin(b * 5)[:, None]))])
            shell.loft(rings, "scalp", True, bone="head")
    if st.get("fall"):
        _curtain(shell, hd, bd, st, lod, seed)

    count = int(st["cards"] * (1.0, 0.35, 0)[lod])
    if count:
        _cards(cards, hd, bd, st, base, n, up, recede, count, seed, hat, swell, lod)
    return [shell] + ([cards] if cards.faces else [])


def _edge(hd, a, recede):
    x = np.array([[math.cos(a), math.sin(a), 0.0]])
    z = -hairline(x, recede)[0]
    return z - 0.004


def _curtain(m, hd, bd, st, lod, seed):
    """Hair that falls below the ears: a thick sheet around the back and sides of the head, parted at the face."""
    cols, rows = ((60, 26), (24, 9), (14, 5))[lod]
    a = np.linspace(math.radians(68), math.radians(292), cols)
    out, inn = [], []
    fall = st["fall"]
    for i in range(rows + 1):
        t = i / rows
        z = 0.175 - (0.175 + fall - 0.12) * t
        c, s = np.cos(a), np.sin(a)
        rx, ry = 0.112 - 0.004 * t, 0.085 + 0.008 * math.sin(math.pi * min(1, t * 1.1))
        wave = 0.0035 * noise(np.stack((a * 9, 0 * a + t * 1.6, 0 * a), 1), seed + 5) + 0.0018 * noise(np.stack((a * 34, 0 * a + t * 1.2, 0 * a), 1), seed + 6)
        r = 1 - 0.05 * smooth(0.75, 1.0, t)
        x, y = (rx * r + wave) * c - 0.012 + 0.030 * (c > 0) * c, (ry * r + wave) * s
        p = np.stack((x, y, np.full(cols, z) + 0.010 * t * noise(np.stack((a * 12, 0 * a, 0 * a), 1), seed + 8)), 1)
        # Lie on the shoulders and back instead of passing through them.
        w = hd.world(p)
        d = np.minimum(bd.trunk(w), 9)
        g = gradient(bd.trunk, w)
        w = w + g * np.maximum(0, 0.022 - d)[:, None] * smooth(0.45, 0.60, t)
        out.append(w)
        thick = 0.013 * (1 - 0.55 * t) * np.sin(np.linspace(0.12, math.pi - 0.12, cols))[:, None] ** 0.4 * hd.scale
        inward = np.stack((-c, -s, 0 * a), 1)
        inn.append(w + inward * thick)
    A, B = np.stack(out), np.stack(inn)
    pts = np.concatenate((A.reshape(-1, 3), B.reshape(-1, 3)))
    N = (rows + 1) * cols
    at = lambda i, j: i * cols + j
    faces = []
    for i in range(rows):
        for j in range(cols - 1):
            faces += [(at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)), (N + at(i, j), N + at(i, j + 1), N + at(i + 1, j + 1), N + at(i + 1, j))]
    edge = [at(i, 0) for i in range(rows + 1)] + [at(rows, j) for j in range(1, cols)] + [at(i, cols - 1) for i in range(rows - 1, -1, -1)] + [at(0, j) for j in range(cols - 2, 0, -1)]
    faces += [(edge[(k + 1) % len(edge)], edge[k], N + edge[k], N + edge[(k + 1) % len(edge)]) for k in range(len(edge))]
    z = pts[:, 2]
    share = smooth(hd.base[2] - 0.045, hd.base[2] - 0.13, z) * 0.7
    bones = [(("head", 1.0),) if s < 0.004 else (("head", 1 - s), ("spine_03", s)) for s in share.tolist()]
    m.add(pts.tolist(), faces, "scalp", True, bones)


def _cards(m, hd, bd, st, base, normal, up, recede, count, seed, hat, swell, lod):
    inside = hairline(base, recede)
    ok = np.nonzero((inside > 0.0015) & ((base[:, 2] < hat - 0.004) if hat else (inside > 0)))[0]
    if not len(ok):
        return
    # Prefer the hairline and the crown, where the outline shows.
    weight = 0.25 + 2.2 * bump(inside[ok], 0.004, 0.012) + 0.6 * smooth(0.17, 0.21, base[ok][:, 2])
    order = np.cumsum(weight) / weight.sum()
    pick = ok[np.minimum(np.searchsorted(order, _random(seed + 60, count, 1)), len(ok) - 1)]
    jit = np.stack([_random(seed + 61, count, k) for k in range(3)], 1) - 0.5
    root = base[pick] + jit * 0.008
    root = settle(hd.field, root, 2)
    n = normal[pick]
    f = flow(root, st)
    f = f + 0.55 * np.stack([_random(seed + 62, count, k) - 0.5 for k in range(3)], 1) + 0.25 * noise(root * 40, seed + 63)[:, None] * np.array((0.5, 1, 0.3))
    if st.get("curl"):
        f = np.stack([_random(seed + 64, count, k) - 0.5 for k in range(3)], 1)
    f = f - n * (f * n).sum(1, keepdims=True)
    f /= np.maximum(np.linalg.norm(f, axis=1, keepdims=True), 1e-6)
    size = st["card"] * (0.65 + 0.6 * _random(seed + 65, count, 1))
    width = np.minimum(0.011 + 0.006 * _random(seed + 66, count, 2), size * 0.75)
    side = np.cross(n, f)
    steps = 4 if lod == 0 else 2
    verts, faces, uv = [], [], []
    p, rise = root.copy(), swell(root)
    rows = []
    for i in range(steps + 1):
        t = i / steps
        lift = np.maximum(swell(p), 0) * (0.65 + 0.40 * min(1, t * 2)) + 0.0010 + st["thick"] * 0.22 * math.sin(math.pi * min(t, 0.9)) + (0.010 * math.sin(t * 3.0) if st.get("curl") else 0)
        g = gradient(hd.field, p)
        rows.append((p + g * lift[:, None], side * (width * (1 - 0.45 * t))[:, None] / 2))
        p = p + f * (size / steps)[:, None]
        p[:, 2] -= 0.10 * size / steps
        p = settle(hd.field, p, 2)
    shift = (_random(seed + 67, count, 3) * 4).astype(int) / 4.0
    # Hair combed back never ends on the forehead.
    stays = hairline(p, recede) > (-0.002 if st.get("back") else -0.05)
    for c in np.nonzero(stays)[0]:
        b = len(verts)
        for i, (q, w) in enumerate(rows):
            verts += [tuple(q[c] - w[c]), tuple(q[c] + w[c])]
            uv += [(shift[c], i / steps * 0.97), (shift[c] + 0.25, i / steps * 0.97)]
        faces += [(b + 2 * i, b + 2 * i + 1, b + 2 * i + 3, b + 2 * i + 2) for i in range(steps)]
    m.add([tuple(x) for x in hd.world(np.array(verts))], faces, "hair", True, "head", uv)


def head_scarf(hd, bd, lod, seed):
    """A draped headscarf that frames the face and gathers around the neck."""
    m = Mesh("hair")
    cols, rows = ((64, 40), (34, 20), (16, 9))[lod]
    a = np.linspace(-1, 1, cols + 1)[:-1] * math.pi
    rings = []
    for i in range(rows + 1):
        t = i / rows
        z = 0.226 + (-0.120 - 0.226) * t
        ang = np.abs(a)
        # The face stays open between the brow and the chin.
        d = np.stack((np.cos(a), np.sin(a), 0 * a), 1)
        dome = math.sqrt(max(0.0, 1 - max(0.0, (z - 0.120) / 0.112) ** 2))
        rx, ry = 0.112 * dome + 0.003, 0.092 * dome + 0.003
        low = float(smooth(0.05, -0.03, z))
        rx, ry = rx * (1 - low) + 0.098 * low + 0.035 * float(smooth(-0.04, -0.12, z)), ry * (1 - low) + 0.092 * low + 0.050 * float(smooth(-0.04, -0.12, z))
        fold = (0.0020 + 0.0065 * low) * noise(np.stack((a * 1.6 + z * 9, np.full(cols, z * 60) + 3 * np.cos(a), 0 * a), 1), seed + 3)
        p = np.stack((rx * np.cos(a) - 0.010, ry * np.sin(a), np.full(cols, z)), 1) + d * fold[:, None]
        opening = smooth(0.62, 0.50, ang) * smooth(0.178, 0.166, z) * smooth(0.004, 0.018, z)
        p[:, 0] -= 0.062 * opening
        rings.append(p)
    P = np.stack(rings)
    w = hd.world(P.reshape(-1, 3))
    d = bd.trunk(w)
    g = gradient(bd.trunk, w)
    w = w + g * np.maximum(0, 0.030 - d)[:, None]
    from .cloth import wrap
    wrap(m, w.reshape(P.shape), "hair_cloth", lambda p: bd.weights(p), inward=0)
    return m


def beard(hd, lod, seed, length):
    m = Mesh("beard", sheet=True)
    n = int(420 * (1, 0.35, 0)[lod])
    if not n:
        return m
    u, v = _random(seed + 80, n, 1), _random(seed + 81, n, 2)
    az = (u * 2 - 1) * 1.35
    z = 0.002 + 0.050 * v + 0.030 * smooth(0.6, 1.2, np.abs(az)) * v
    d = np.stack((np.cos(az), np.sin(az), 0 * az), 1)
    root = np.stack((0 * az, 0 * az, z), 1) + d * cast(hd.field, np.stack((0 * az, 0 * az, z), 1), d, 0.16, samples=24, steps=10)[:, None]
    near = (np.abs(root[:, 1]) < hd.half + 0.004) & (np.abs(root[:, 2] - 0.046) < 0.0135)
    root = root[~near]
    c = len(root)
    g = gradient(hd.field, root)
    f = np.stack((0.35 * np.ones(c), 0.3 * np.sign(root[:, 1]), -1.0 * np.ones(c)), 1) + 0.5 * np.stack([_random(seed + 82, c, k) - 0.5 for k in range(3)], 1)
    f /= np.linalg.norm(f, axis=1, keepdims=True)
    side = np.cross(g, f)
    side /= np.maximum(np.linalg.norm(side, axis=1, keepdims=True), 1e-6)
    size = length * (0.7 + 0.6 * _random(seed + 83, c, 5))
    verts, faces, uv = [], [], []
    for i in range(c):
        b = len(verts)
        for t in (0, 0.5, 1):
            p = root[i] + g[i] * (0.0006 + 0.35 * size[i] * t * (1.2 - t)) + f[i] * size[i] * t
            w = side[i] * 0.0065 * (1 - 0.4 * t)
            verts += [tuple(p - w), tuple(p + w)]
            uv += [((i % 4) / 4, t * 0.9), ((i % 4) / 4 + 0.25, t * 0.9)]
        faces += [(b, b + 1, b + 3, b + 2), (b + 2, b + 3, b + 5, b + 4)]
    m.add([tuple(x) for x in hd.world(np.array(verts))], faces, "hair", True, "head", uv)
    m.morphs = {}
    return m
