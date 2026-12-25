# SPDX-License-Identifier: Apache-2.0
"""Hair: a combed shell that follows the scalp, with strand cards over it to break up the outline, and beards from the same cards."""
from __future__ import annotations

import math

import numpy as np

from ..core.field import bump, cast, ellipsoid, gradient, noise, settle, smin, smooth
from ..core.mesh import Mesh
from .skin import hairline

#: style -> thickness and length of a lock in metres, number of locks, how the hair falls. `end` is the height the ends reach, in head units.
STYLES = {
    "crop": dict(thick=0.0050, card=0.013, part=0.0, cards=1300, wide=0.0065),
    "short": dict(thick=0.0130, card=0.036, part=0.35, cards=1100, wide=0.0085),
    "swept": dict(thick=0.0170, card=0.060, part=0.0, back=True, cards=900, wide=0.0090),
    "curly": dict(thick=0.0190, card=0.036, part=0.0, curl=True, cards=1150, wide=0.0052),
    "bun": dict(thick=0.0080, card=0.075, part=0.0, back=True, tie=(-0.104, 0, 0.122), cards=650, wide=0.0090, bun=True),
    "ponytail": dict(thick=0.0080, card=0.075, part=0.0, back=True, tie=(-0.104, 0, 0.152), cards=650, wide=0.0090, tail=True),
    "bob": dict(thick=0.0120, card=0.30, part=0.45, cards=680, wide=0.0120, end=0.004),
    "long": dict(thick=0.0120, card=0.45, part=0.20, cards=680, wide=0.0130, end=-0.115),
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
    if st.get("tie"):
        d = np.array(st["tie"]) - p
        return d / np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-6)
    if st.get("back"):
        return np.stack((-np.ones(len(p)), 0.12 * p[:, 1] / 0.07, -0.25 - 0.4 * down), 1)
    if "end" in st:  # away from the parting, back past the temples, then down
        front = smooth(0.02, 0.08, p[:, 0])
        return np.stack((-0.25 - 0.75 * front * (0.4 + down), side * (1.0 - 0.8 * down), -0.25 - 1.3 * down), 1)
    front = smooth(0.0, 0.07, p[:, 0])
    return np.stack((0.55 * front - 0.35 * (1 - front), side * (1.0 - 0.75 * down), -0.35 - 1.2 * down), 1)


def hair_parts(hd, bd, style, lod, seed, recede=0.0, hat=None):
    """`hat` is the local height above which headwear covers the hair. Returns (solid mesh, card mesh)."""
    st = STYLES[style]
    if hat:
        st = {**st, "thick": min(st["thick"], 0.007), "cards": int(st["cards"] * 0.6), "curl": False, "card": min(st["card"], 0.030) if not st.get("back") else st["card"]}
    shell, cards = Mesh("hair"), Mesh("hair_strands", sheet=True)
    cols, rows = ((72, 34), (40, 18), (18, 8))[lod]

    def swell(p):
        """Height of the hair above the scalp."""
        inside = hairline(p, recede)
        t = st["thick"] * (0.50 + 0.50 * smooth(0.13, 0.215, p[:, 2])) * smooth(-0.002, 0.030, inside)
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
    up = swell(base) * (0.62 if lod < 2 else 0.9)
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
        c = np.array(st["tie"]) + np.array((-0.012, 0, 0))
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
                at, w = _tail(t * 0.9)
                at, w = c + at, float(w) * (0.88 if lod < 2 else 1.0)
                b = 2 * np.pi * np.arange(q) / q
                rings.append([tuple(x) for x in hd.world(at + np.stack((np.cos(b) * w * 0.8, np.sin(b) * w, 0 * b), 1) * (1 + 0.10 * np.sin(b * 5)[:, None]))])
            shell.loft(rings, "scalp", True, bone="head")
    if "end" in st:
        _curtain(shell, hd, bd, st, lod, seed)

    count = int(st["cards"] * (1.0, 0.27, 0)[lod])
    if count:
        _locks(cards, hd, bd, st, base, n, recede, count, seed, hat, swell, lod)
        if st.get("bun") or st.get("tail"):
            _tied(cards, hd, st, c, seed, lod)
    return [shell] + ([cards] if cards.faces else [])


def _edge(hd, a, recede):
    x = np.array([[math.cos(a), math.sin(a), 0.0]])
    z = -hairline(x, recede)[0]
    return z - 0.004


def _with_ears(hd):
    """The head with room for the ears, which loose hair lies over."""
    return lambda p: smin(hd.field(p), ellipsoid(np.stack((p[:, 0], np.abs(p[:, 1]), p[:, 2]), 1), (-0.010, 0.0700, 0.0985), (0.024, 0.0165, 0.034)), 0.012)


def _clear(hd, bd, q, gap):
    """Push points of loose hair out of the neck, shoulders and back."""
    w = hd.world(q)
    d = bd.trunk(w)
    return hd.local(w + gradient(bd.trunk, w) * np.maximum(0, gap - d)[:, None])


def _curtain(m, hd, bd, st, lod, seed):
    """Solid hair under the loose locks, around the back and sides of the head, so that nothing shows between them."""
    cols, rows = ((44, 18), (22, 9), (14, 6))[lod]
    a = np.linspace(math.radians(76 if lod < 2 else 66), math.radians(284 if lod < 2 else 294), cols)
    dirs = np.stack((np.cos(a), np.sin(a), 0 * a), 1)
    near = _with_ears(hd)
    edge = np.sin(np.linspace(0.10, math.pi - 0.10, cols)) ** 0.5
    out, inn = [], []
    for i in range(rows + 1):
        t = i / rows
        start = 0.170 if lod < 2 else 0.188
        z = start + (st["end"] + 0.012 - start) * t
        o = np.broadcast_to((-0.010, 0, max(z, 0.098)), (cols, 3))
        r = cast(near, o, dirs, 0.17, samples=24)
        r = r + (0.0030 * smooth(0.0, 0.22, t) - 0.004 * smooth(0.10, 0.0, t) if lod < 2 else 0.0085)
        r = r + 0.0016 * noise(np.stack((a * 14, 0 * a + t * 1.5, 0 * a), 1), seed + 5) - 0.006 * smooth(0.80, 1.0, t)
        lift = 0.0 if lod < 2 else max(z - 0.150, 0)  # meets the crown further out
        r = r - 0.35 * lift
        q = np.stack((-0.010 + r * dirs[:, 0], r * dirs[:, 1], np.full(cols, z)), 1)
        q = _clear(hd, bd, q, 0.012) if z < 0.03 else q
        out.append(hd.world(q))
        inn.append(hd.world(q - dirs * (0.0075 * edge * (1 - 0.4 * t))[:, None]))
    pts = np.concatenate((np.stack(out).reshape(-1, 3), np.stack(inn).reshape(-1, 3)))
    N = (rows + 1) * cols
    at = lambda i, j: i * cols + j
    faces = []
    for i in range(rows):
        for j in range(cols - 1):
            faces += [(at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)), (N + at(i, j), N + at(i, j + 1), N + at(i + 1, j + 1), N + at(i + 1, j))]
    rim = [at(i, 0) for i in range(rows + 1)] + [at(rows, j) for j in range(1, cols)] + [at(i, cols - 1) for i in range(rows - 1, -1, -1)] + [at(0, j) for j in range(cols - 2, 0, -1)]
    faces += [(rim[(k + 1) % len(rim)], rim[k], N + rim[k], N + rim[(k + 1) % len(rim)]) for k in range(len(rim))]
    m.add(pts.tolist(), faces, "scalp", True, _hang(hd, pts))


def _hang(hd, pts):
    """Loose hair follows the head, and the back where it rests on it."""
    share = smooth(hd.base[2] - 0.045, hd.base[2] - 0.13, np.asarray(pts)[:, 2]) * 0.7
    return [(("head", 1.0),) if s < 0.004 else (("head", 1 - s), ("spine_03", s)) for s in share.tolist()]


def _ribbon(m, hd, path, normal, width, seed, bones=None):
    """Add locks: `path` (count, steps, 3) with outward `normal`s, both in head units. Shading follows the head, rounded a little across each lock."""
    count, steps = path.shape[:2]
    along = np.gradient(path, axis=1)
    side = np.cross(normal, along)
    side /= np.maximum(np.linalg.norm(side, axis=2, keepdims=True), 1e-9)
    roll = (_random(seed + 71, count, 1) - 0.5)[:, None, None] * 0.7
    lean = side + normal * roll
    t = np.linspace(0, 1, steps)
    w = (np.asarray(width)[:, None] * (0.80 + 0.35 * np.sin(np.pi * np.minimum(1, t * 1.3 + 0.1)) - 0.30 * t ** 3))[..., None] / 2
    pts = np.stack((path - lean * w, path + lean * w), 2)
    nn = np.stack((normal - side * 0.42, normal + side * 0.42), 2)
    nn /= np.linalg.norm(nn, axis=3, keepdims=True)
    column = (_random(seed + 72, count, 2) * 4).astype(int) / 4.0
    base = np.arange(count)[:, None] * steps * 2 + np.arange(steps - 1)[None] * 2
    quads = np.stack((base, base + 2, base + 3, base + 1), -1).reshape(-1, 4)  # wound to face the same way as the shading
    uv = np.empty((count, steps, 2, 2))
    uv[..., 0, 0], uv[..., 1, 0] = column[:, None] + 0.004, column[:, None] + 0.246
    uv[..., 1] = t[None, :, None] * 0.97
    world = hd.world(pts.reshape(-1, 3))
    m.add(world.tolist(), [tuple(f) for f in quads.tolist()], "hair", True, bones(world) if bones else "head", [tuple(c) for c in uv.reshape(-1, 2).tolist()])
    m.shading += [tuple(x) for x in nn.reshape(-1, 3).tolist()]


def _resample(path, length, steps):
    """Points at equal distances along each path, up to its `length`."""
    d = np.linalg.norm(np.diff(path, axis=1), axis=2)
    s = np.concatenate((np.zeros((len(path), 1)), np.cumsum(d, 1)), 1)
    want = np.minimum(length, s[:, -1])[:, None] * np.linspace(0, 1, steps)[None]
    i = np.clip((s[:, None, :] <= want[..., None]).sum(2) - 1, 0, path.shape[1] - 2)
    rows = np.arange(len(path))[:, None]
    f = (want - s[rows, i]) / np.maximum(s[rows, i + 1] - s[rows, i], 1e-9)
    return path[rows, i] * (1 - f[..., None]) + path[rows, i + 1] * f[..., None]


def _locks(m, hd, bd, st, base, normal, recede, count, seed, hat, swell, lod):
    """Locks that start on the scalp and are traced over the head in the direction the hair is combed."""
    inside = hairline(base, recede)
    ok = np.nonzero((inside > 0.0005) & ((base[:, 2] < hat - 0.004) if hat else (inside > 0)))[0]
    if not len(ok):
        return
    loose, top = "end" in st, base[ok][:, 2]
    weight = (0.35 + 1.3 * bump(inside[ok], 0.003, 0.010) + 0.6 * smooth(0.15, 0.21, top) + 1.2 * smooth(0.02, 0.06, base[ok][:, 0]) * smooth(0.165, 0.185, top)) * np.maximum(0.15, np.sqrt(np.maximum(0, 1 - ((top - 0.12) / 0.115) ** 2)))
    if loose:
        weight = weight * (0.15 + smooth(0.10, 0.17, top) + 3.5 * bump(base[ok][:, 1], 0.045 * st["part"], 0.012) * smooth(0.165, 0.18, top) + 1.6 * bump(base[ok][:, 0], -0.055, 0.030) * smooth(0.145, 0.165, top))
    if not loose:  # nothing sprouts from the side of the neck behind the ear
        weight = weight * np.where((base[ok][:, 2] < 0.072) & (np.abs(base[ok][:, 1]) > 0.040), 0.0, 1.0)
    order = np.cumsum(weight) / weight.sum()
    pick = ok[np.minimum(np.searchsorted(order, _random(seed + 60, count, 1)), len(ok) - 1)]
    jit = np.stack([_random(seed + 61, count, k) for k in range(3)], 1) - 0.5
    root = settle(hd.field, base[pick] + jit * 0.012, 3)
    layer = _random(seed + 68, count, 4)
    size = st["card"] * (0.70 + 0.55 * _random(seed + 65, count, 1))
    # Short hair at the hairline, so that it does not begin as a step.
    size = size * (1 if loose or st.get("back") else 0.45 + 0.55 * smooth(0.002, 0.022, hairline(root, recede))) * (1 if loose else 0.45 + 0.55 * smooth(0.060, 0.120, root[:, 2]))
    width = st["wide"] * (0.75 + 0.5 * _random(seed + 66, count, 2)) * (1 if lod == 0 else 1.7)
    if st.get("curl"):
        return _curls(m, hd, st, root, size, width, layer, swell, seed, lod)
    surface = _with_ears(hd) if loose else hd.field
    tilt = 0.22 * noise(root * 55, seed + 63) + 0.16 * (_random(seed + 62, count, 1) - 0.5)
    march = 34 if loose else 10
    step = (st["card"] * 1.25) / march
    q, path = root + gradient(hd.field, root) * (0.0005 + 0.66 * np.maximum(swell(root), 0))[:, None], []
    heading = None
    side = np.where(root[:, 1] > 0.045 * st["part"], 1.0, -1.0)
    end = st.get("end", 0) + 0.012 * (_random(seed + 69, count, 5) - 0.5)
    done = np.zeros(count, bool)
    for i in range(march + 1):
        g = gradient(surface, q)
        path.append(q)
        if loose:  # the parting is decided at the root, not wherever the lock happens to be
            f = flow(np.stack((q[:, 0], np.abs(q[:, 1]) * side + 0.045 * st["part"] + side * 1e-4, q[:, 2]), 1), st)
        else:
            f = flow(q, st)
        f = f + np.cross(g, f) * tilt[:, None]
        fall = smooth(0.128, 0.095, q[:, 2]) if loose else np.zeros(count)
        f = f - g * (f * g).sum(1, keepdims=True) * (1 - fall)[:, None]
        f = f / np.maximum(np.linalg.norm(f, axis=1, keepdims=True), 1e-6)
        f = f * (1 - fall)[:, None] + np.array((0.0, 0.0, -1.0)) * fall[:, None]
        heading = f if heading is None else heading * 0.45 + f * 0.55
        heading = heading / np.maximum(np.linalg.norm(heading, axis=1, keepdims=True), 1e-6)
        move = np.where(done, 0.0, step)
        q = q + heading * move[:, None]
        t = min(1.0, (i + 1) * step / (0.35 * st["card"] if not loose else 0.05))
        thick = np.maximum(swell(np.where(q[:, 2:] > 0.10, q, np.array((-0.05, 0, 0.17)))), 0.0012) if not loose else st["thick"] * (0.55 + 0.45 * smooth(0.13, 0.20, q[:, 2]))
        lift = 0.0005 + np.maximum(thick * (0.62 + 0.46 * layer) * math.sin(t * math.pi / 2), 0.66 * np.maximum(swell(np.where(q[:, 2:] > 0.10, q, np.array((-0.05, 0, 0.17)))) if loose else thick, 0))  # never under the shell
        d = surface(q)
        g = gradient(surface, q)
        q = q + g * (np.where(fall > 0.5, np.maximum(0, lift - d), lift - d) * (~done))[:, None]
        if loose:
            low = (q[:, 2] < 0.04) & ~done
            if low.any():
                q[low] = _clear(hd, bd, q[low], 0.015 + 0.007 * layer[low].mean())
            done |= q[:, 2] < end
    path = np.stack(path, 1)
    steps = (11, 6)[lod] if loose else (5, 3)[lod] if st["card"] > 0.02 else (3, 2)[lod]
    length = np.full(count, 9.0) if loose else size
    if loose or st.get("back"):  # hair combed away never ends on the forehead: a lock that would cross it stops short
        dense = path.reshape(-1, 3)
        on = ((hairline(dense, recede) < (-0.012 if loose else -0.003)) & (dense[:, 0] > (0.045 if loose else 0.0))).reshape(count, -1)
        run = np.concatenate((np.zeros((count, 1)), np.cumsum(np.linalg.norm(np.diff(path, axis=1), axis=2), 1)), 1)
        length = np.minimum(length, np.where(on.any(1), run[np.arange(count), np.maximum(on.argmax(1) - 1, 0)], 9.0))
    path = _resample(path, length, steps)
    flat = path.reshape(-1, 3)
    normals = gradient(surface, flat)
    if loose:  # below the jaw the head no longer says which way is out
        away = flat - np.array((-0.012, 0, 0))
        away[:, 2] = 0
        away /= np.maximum(np.linalg.norm(away, axis=1, keepdims=True), 1e-6)
        low = smooth(0.09, 0.05, flat[:, 2])[:, None]
        normals = normals * (1 - low) + away * low
    normals = normals.reshape(path.shape)
    normals /= np.maximum(np.linalg.norm(normals, axis=2, keepdims=True), 1e-9)
    keep = np.linalg.norm(np.diff(path, axis=1), axis=2).sum(1) > 0.006
    _ribbon(m, hd, path[keep], normals[keep], width[keep], seed, (lambda w: _hang(hd, w)) if loose else None)


def _curls(m, hd, st, root, size, width, layer, swell, seed, lod):
    count, steps = len(root), (9, 5)[lod]
    n = gradient(hd.field, root)
    e = np.stack([_random(seed + 64, count, k) - 0.5 for k in range(3)], 1)
    e = e - n * (e * n).sum(1, keepdims=True)
    e /= np.maximum(np.linalg.norm(e, axis=1, keepdims=True), 1e-6)
    thick = np.maximum(swell(root), 0.002)
    r = np.minimum(size * 0.135, 0.0058)
    path, normals = [], []
    f = np.cross(n, e)
    for t in np.linspace(0, 1, steps):  # rings lying on the head, so that the coil is seen from outside
        a = 2 * math.pi * 1.35 * t + 5 * layer
        spin = e * np.cos(a)[:, None] + f * np.sin(a)[:, None]
        high = thick * (0.68 + 0.42 * layer) + 0.0008 + 0.0022 * np.sin(a * 0.5 + 3 * layer)
        path.append(settle(hd.field, root + e * (size * 0.22 * (t - 0.5))[:, None] + spin * r[:, None], 1) + n * high[:, None])
        normals.append(n + spin * 0.45)
    normals = np.stack(normals, 1)
    _ribbon(m, hd, np.stack(path, 1), normals / np.linalg.norm(normals, axis=2, keepdims=True), width, seed)


def _tied(m, hd, st, c, seed, lod):
    """Locks around the bun or down the tail."""
    count, steps = (90, 34)[lod], (10, 6)[lod]
    u, v, w = (_random(seed + 90, count, k) for k in range(3))
    t = np.linspace(0, 1, steps)[None]
    if st.get("bun"):
        a = 2 * math.pi * u[:, None] + 2.6 * t                                    # wound round the axis of the bun
        b = np.arccos(np.clip(1 - 1.75 * v[:, None], -1, 1)) + 0.25 * (t - 0.5)
        d = np.stack((-np.cos(b), np.cos(a) * np.sin(b), np.sin(a) * np.sin(b)), 2)
        path = c + d * np.array((0.026, 0.036, 0.034)) * (1.03 + 0.05 * w[:, None, None])
    else:
        a = 2 * math.pi * u[:, None] + 0.5 * (w[:, None] - 0.5) * t
        s = np.clip(t * (0.75 + 0.30 * v[:, None]), 0, 1.02)
        at, wide = _tail(s)
        d = np.stack((np.cos(a), np.sin(a), 0 * a), 2)
        path = c + at + d * (wide * (0.95 + 0.20 * w[:, None]))[..., None]
    _ribbon(m, hd, path, d, st["wide"] * (1.0 + 0.6 * v) * (1 if lod == 0 else 1.7), seed + 5)


def _tail(t):
    """Middle and half-width of a ponytail at share t of its length."""
    t = np.asarray(t, float)
    at = np.stack((-0.026 * np.sin(np.minimum(1, t * 1.8) * math.pi / 2) + 0.010 * t, 0 * t, 0.012 * np.sin(np.minimum(1, t * 3) * math.pi) - 0.185 * t ** 1.15), -1)
    return at, 0.0085 + 0.0125 * np.sin(np.minimum(1, t * 1.7) * math.pi / 2) * (1 - 0.75 * np.maximum(0, t) ** 3)


def head_scarf(hd, bd, lod, seed):
    """A draped headscarf that frames the face and gathers around the neck."""
    from .cloth import wrap
    m = Mesh("hair")
    cols, rows = ((72, 26), (36, 13), (18, 7))[lod]
    # Cloth spans the hollows between ears, jaw and neck instead of following them.
    near = lambda p: smin(_with_ears(hd)(p), ellipsoid(p, (-0.024, 0.0, 0.062), (0.078, 0.0830, 0.105)), 0.022)
    c = np.array((0.0, 0.0, 0.112))
    # The hood: rings around the direction of view, from the back of the head to the face, then turned under.
    phi = np.linspace(0, 2 * math.pi, cols, endpoint=False)
    up = np.cos(phi)
    face = np.interp(up, (-1, -0.6, 0, 0.7, 1), (1.02, 0.98, 1.00, 0.86, 0.74))
    rings = []
    for t, depth in [(t, 0.0065) for t in np.linspace(0, 1, rows) ** 0.8] + [(1.0, 0.0030), (0.90, -0.0080)]:
        th = (math.pi - 0.06) * (1 - t) + face * t
        d = np.stack((np.cos(th), np.sin(th) * np.sin(phi), np.sin(th) * up), 1)
        r = np.minimum(cast(near, np.broadcast_to(c, d.shape), d, 0.19, samples=26), 0.140)
        fold = 0.0032 * noise(np.stack((phi * 0 + th * 7, np.sin(phi) * 1.5, up * 1.5), 1), seed + 3) * math.sin(math.pi * min(t, 0.96)) ** 0.5
        rings.append(hd.world(c + d * (r + depth + (fold if depth > 0.004 else 0))[:, None]))
    wrap(m, np.stack(rings), "hair_cloth", lambda p: bd.weights(p), inward=0)
    # The end of the scarf, wound around the neck and resting on the shoulders.
    a = np.linspace(0, 2 * math.pi, cols, endpoint=False)
    rings, rows = [], (18, 9, 5)[lod]
    for t in np.linspace(0, 1, rows + 1):
        r = float(np.interp(t, (0, 0.18, 0.40, 0.85, 1), (0.040, 0.082, 0.098, 0.124, 0.110)))
        z = float(np.interp(t, (0, 0.18, 0.40, 0.85, 1), (0.016, 0.022, -0.004, -0.084, -0.090)))
        fold = 0.0060 * noise(np.stack((np.cos(a) * 1.2, np.sin(a) * 1.2, np.full(cols, z * 75) + 1.6 * np.cos(a - 0.6)), 1), seed + 4) * min(1, 4 * t) * min(1, 6 * (1 - t))
        q = np.stack((-0.022 + (r + fold) * np.cos(a), (r * 0.98 + fold) * np.sin(a), z - 0.026 * np.cos(a) * (1 - 0.6 * t)), 1)
        w = hd.world(q)
        if t < 0.95:
            w = w + gradient(bd.trunk, w) * (np.maximum(0, 0.043 - bd.trunk(w)) * smooth(0.12, 0.45, t))[:, None]
        rings.append(w)
    wrap(m, np.stack(rings), "hair_cloth", lambda p: bd.weights(p), inward=0)
    return m


def beard(hd, lod, seed, length):
    """Short locks over the jaw, chin and upper lip that move with the mouth."""
    m = Mesh("beard", sheet=True)
    n = int(1200 * (1, 0.32, 0)[lod])
    if not n:
        return m
    u, v = _random(seed + 80, n, 1), _random(seed + 81, n, 2)
    az = (u * 2 - 1) * 1.45
    z = -0.004 + 0.052 * v + 0.034 * smooth(0.65, 1.3, np.abs(az)) * v
    lip = u < 0.16                                                                # moustache
    az, z = np.where(lip, (u / 0.16 * 2 - 1) * 0.30, az), np.where(lip, 0.0575 + 0.0085 * v, z)
    o = np.stack((0 * az, 0 * az, z), 1)
    d = np.stack((np.cos(az), np.sin(az), 0 * az), 1)
    root = o + d * cast(hd.field, o, d, 0.16, samples=24, steps=10)[:, None]
    ay = np.abs(root[:, 1])
    mouth = (ay < hd.half + 0.002) & (np.abs(root[:, 2] - 0.046) < 0.0112)
    bare = (ay > 0.0045) & (ay < hd.half * 0.72) & (root[:, 2] < 0.046) & (root[:, 2] > 0.030)   # beside the tuft under the lip
    keep = ~(mouth | bare)
    root, lip = root[keep], lip[keep]
    c = len(root)
    size = length * (0.7 + 0.6 * _random(seed + 83, c, 5)) * np.where(lip, 0.75, 1.0)
    aim = np.where(lip[:, None], np.stack((0.1 + 0 * size, 1.1 * np.sign(root[:, 1]), -0.75 + 0 * size), 1), np.stack((0.25 + 0 * size, -0.25 * np.sign(root[:, 1]), -1.0 + 0 * size), 1))
    aim = aim + 0.45 * np.stack([_random(seed + 82, c, k) - 0.5 for k in range(3)], 1)
    steps = (4, 3)[lod]
    q, path = root + gradient(hd.field, root) * 0.0003, []
    for i in range(steps):
        path.append(q)
        g = gradient(hd.field, q)
        f = aim - g * (aim * g).sum(1, keepdims=True) * 0.9
        q = q + f / np.maximum(np.linalg.norm(f, axis=1, keepdims=True), 1e-6) * (size / (steps - 1))[:, None]
        lift = 0.0008 + 0.22 * size * (i + 1) / (steps - 1)
        q = q + gradient(hd.field, q) * np.maximum(0, lift - hd.field(q))[:, None]
    path = np.stack(path, 1)
    normals = gradient(hd.field, path.reshape(-1, 3)).reshape(path.shape)
    _ribbon(m, hd, path, normals, np.full(c, 0.0062 if lod == 0 else 0.0115), seed + 9)
    # The skin at the root carries the whole lock.
    for name, f in hd.shapes(lod).items():
        delta = np.repeat(f(root), steps * 2, axis=0) * hd.scale
        if np.abs(delta).max() > 1e-5:
            m.morphs[name] = delta
    return m
