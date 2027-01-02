# SPDX-License-Identifier: Apache-2.0
"""Paints faces and eyes. Every texel is mapped back to a position on the head, so colour follows the sculpture and its individual traits."""
from __future__ import annotations

import math
from functools import lru_cache

import numpy as np

from ..core.field import bump, fbm, noise, smooth
from ..core.materials import FINISHES
from ..core.mesh import interpolate
from ..core.texture import normal_map, srgb
from . import base as form
from .head import MOUTH_Z, average, layout

IRIS = {"brown": ((0.105, 0.040, 0.014), (0.030, 0.012, 0.006)), "dark": ((0.040, 0.017, 0.009), (0.012, 0.006, 0.004)), "hazel": ((0.190, 0.105, 0.030), (0.060, 0.050, 0.020)), "blue": ((0.130, 0.235, 0.360), (0.040, 0.085, 0.160)), "green": ((0.140, 0.190, 0.085), (0.045, 0.080, 0.045)), "grey": ((0.210, 0.250, 0.275), (0.070, 0.090, 0.110))}


def hairline(p, recede=0.0):
    """How far a point lies inside the hair-bearing scalp, in metres; negative on the face, ears and neck."""
    az = np.degrees(np.abs(np.arctan2(p[:, 1], p[:, 0])))
    line = [(0, 0.1745), (14, 0.1755), (28, 0.1750), (42, 0.1640), (54, 0.1480), (66, 0.1380), (74, 0.1130), (82, 0.1020), (90, 0.1240), (104, 0.1240), (114, 0.0980), (126, 0.0640), (150, 0.0480), (180, 0.0440)]
    x = np.linspace(0, 180, 181)
    z = np.interp(az, x, [interpolate(line, t) for t in x])
    z = z + recede * (0.026 * bump(az, 30, 15) + 0.010 * bump(az, 0, 16))
    return p[:, 2] - z


@lru_cache(maxsize=3)
def _chart(size):
    """For each texel of the face texture, the corners of the base it lies between and their shares; and how texels outside the layout borrow from inside."""
    d = form.data()
    keep = d.z["head_mouth"] == 0
    faces, corner = d.z["head_faces_0"].astype(int)[keep], d.z["head_uv_0"].astype(int)[keep]
    t, at = form.triangles(faces), layout(d.texture)[form.triangles(corner)]
    q = at * size - 0.5
    lo, hi = np.floor(q.min(1)).astype(int), np.ceil(q.max(1)).astype(int)
    owner, share = -np.ones((size, size), int), np.zeros((size, size, 3))
    for k in range(len(t)):
        (x0, y0), (x1, y1), (x2, y2) = q[k]
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-12:
            continue
        i0, i1, j0, j1 = max(0, lo[k, 0]), min(size - 1, hi[k, 0]), max(0, lo[k, 1]), min(size - 1, hi[k, 1])
        X, Y = np.meshgrid(np.arange(i0, i1 + 1), np.arange(j0, j1 + 1))
        b = ((X - x0) * (y2 - y0) - (x2 - x0) * (Y - y0)) / area
        c = ((x1 - x0) * (Y - y0) - (X - x0) * (y1 - y0)) / area
        a = 1 - b - c
        ok = (a >= -1e-6) & (b >= -1e-6) & (c >= -1e-6)
        owner[Y[ok], X[ok]] = k
        share[Y[ok], X[ok]] = np.stack((a[ok], b[ok], c[ok]), 1)
    source = np.arange(size * size).reshape(size, size)
    have = owner >= 0
    for _ in range(size // 24):  # spread outward, so that smaller copies of the texture do not pick up a foreign colour at the edge
        for axis, way in ((0, 1), (0, -1), (1, 1), (1, -1)):
            near, there = np.roll(source, way, axis), np.roll(have, way, axis)
            take = there & ~have
            source = np.where(take, near, source)
            have = have | take
    return t, owner, share, source, have


def spread(values, size):
    """Values at the points of the base as a picture in the layout of the face."""
    t, owner, share, source, have = _chart(size)
    v = np.asarray(values, float).reshape(len(values), -1)
    on = owner >= 0
    out = np.zeros((size, size, v.shape[1]))
    out[on] = (v[t[owner[on]]] * share[on][..., None]).sum(1)
    out = out.reshape(-1, v.shape[1])[source]
    out[~have] = out[have].mean(0)
    return out


def hollow(hd):
    """How shut in each point of the face is, 0 open to 1 deep in a fold: light reaches the corner of an eye or the side of a nose less."""
    d = form.data()
    v = hd.all
    f = form.triangles(d.faces)
    n = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    total = np.stack([np.bincount(f.ravel(), np.repeat(n[:, i], 3), len(v)) for i in range(3)], 1)
    total /= np.maximum(np.linalg.norm(total, axis=1, keepdims=True), 1e-12)
    used = np.unique(d.z["head_faces_0"].astype(int))
    near = form.Lattice(v, f, (-0.150, -0.105, -0.125), (0.135, 0.105, 0.240), 0.0035, 0.030)
    out = np.zeros(len(v))
    out[used] = sum(w * (1 - np.clip(near(v[used] + total[used] * r) / r, 0, 1)) for r, w in ((0.004, 0.40), (0.009, 0.35), (0.018, 0.25)))
    return out


def brow(y, z, hd):
    """Coverage of the eyebrow at (|y|, z)."""
    lift = 0.0007 * hd.g["brow"]
    line = np.interp(y, (0.008, 0.014, 0.036, 0.0500, 0.056), (0.1300, 0.1307, 0.1328 + 0.0008 * hd.g["brow_arch"], 0.1308, 0.1280)) + 0.0012 * (0.5 - hd.frame) - lift - 0.0010 * hd.frame
    thick = np.interp(y, (0.006, 0.013, 0.034, 0.053), (0.0022, 0.0042, 0.0032, 0.0006)) * (0.60 + 0.46 * hd.frame)
    return smooth(1.25, 0.55, np.abs(z - line) / np.maximum(thick, 1e-4)) * smooth(0.0065, 0.0125, y) * smooth(0.0555, 0.047, y)


@lru_cache(maxsize=4)
def _paint(key):
    hd, size, tone, hair, beard, recede, makeup, hairy = key.value
    p = spread(average(), size)
    shut = spread(hollow(hd), size).ravel()
    lip = spread(form.data().z["mask_lips"] / 255.0, size).ravel()
    q = p.reshape(-1, 3)
    x, y, z = q[:, 0], q[:, 1], q[:, 2]
    ay = np.abs(y)
    base = np.array(FINISHES[tone]["color"])
    dark = 1 - float(base.mean()) / 0.45
    hue = np.array(FINISHES[hair]["color"])
    g = lambda cy, cz, ry, rz: np.exp(-(((ay - cy) / ry) ** 2 + ((z - cz) / rz) ** 2)) * smooth(0.0, 0.03, x)
    mottling = fbm(q * 90, hd.seed, 3)
    fine = noise(q * 900, hd.seed + 3)
    old = hd.old

    red = 0.42 * g(0.038, 0.082, 0.026, 0.020) + 0.50 * g(0.0, 0.078, 0.014, 0.010) + 0.35 * g(0, 0.012, 0.018, 0.012) + 0.25 * g(0.0, 0.055, 0.03, 0.02) + 0.35 * g(0.012, 0.112, 0.006, 0.008) + 0.9 * g(0.066, 0.093, 0.012, 0.011)
    red = red * (0.75 - 0.45 * np.clip(dark, 0, 1)) + 0.22 * mottling
    sallow = 0.6 * g(0.030, 0.0985, 0.015, 0.0055) * (0.5 + 0.7 * old) + 0.35 * g(0.030, 0.1225, 0.016, 0.006)
    colour = np.broadcast_to(base, (len(q), 3)) * np.stack((1 + 0.10 * red, 1 - 0.23 * red, 1 - 0.23 * red), 1)
    colour = colour * (1 - np.stack((0.24 * sallow, 0.27 * sallow, 0.20 * sallow), 1))
    colour = colour * (1 + 0.055 * mottling[:, None] + 0.035 * fine[:, None])
    spots = smooth(0.50, 0.66, fbm(q * 230 + 9, hd.seed + 8, 2)) * (0.10 + 0.55 * old) * smooth(-0.02, 0.06, x)
    colour = colour * (1 - np.stack((0.20 * spots, 0.32 * spots, 0.38 * spots), 1))

    # Lips
    inside = smooth(0.30, 0.62, lip)
    mid = MOUTH_Z + 0.0004 * np.cos(np.clip(ay / 0.022, 0, 1) * math.pi)
    d = float(np.clip(dark, 0, 1))
    lipc = base * np.array((0.90, 0.54 + 0.22 * d, 0.54 + 0.26 * d)) * (1 - 0.10 * hd.frame) + np.array((0.012, 0.0, 0.002))
    if makeup:
        lipc = np.array((0.30, 0.045, 0.045)) * (0.5 + 0.6 * base.mean() / 0.4)
    lines = 0.5 + 0.5 * np.sin(y * 5200 + 2.5 * noise(q * 300, 5))
    lipc = lipc[None] * (0.90 + 0.12 * lines[:, None]) * (1 - 0.26 * bump(z, mid, 0.0013))[:, None]
    colour = colour + (lipc - colour) * (0.86 * inside)[:, None]

    # Less light, and a warmer one, reaches folds, nostrils and the corners of the eyes
    deep = smooth(0.10, 0.85, shut)[:, None]
    colour = colour * (1 - deep * np.array((0.42, 0.58, 0.62)))
    # Lash line and the crease above the lid
    ring = average()[form.data().z["lid_l"].astype(int)]
    c = ring.mean(0)
    order = np.argsort(np.arctan2(ring[:, 2] - c[2], ring[:, 1] - c[1]))
    e = np.stack((ay - c[1], z - c[2]), 1)
    edge = np.interp(np.arctan2(e[:, 1], e[:, 0]), np.arctan2(ring[:, 2] - c[2], ring[:, 1] - c[1])[order], np.hypot(ring[:, 1] - c[1], ring[:, 2] - c[2])[order], period=2 * math.pi)
    off = np.hypot(e[:, 0], e[:, 1]) - edge
    near = x > 0.05
    rim = near * np.where(e[:, 1] > 0, smooth(0.0016, 0.0002, off) * (0.42 + 0.40 * bool(makeup)), 0.30 * smooth(0.0011, 0.0001, off))
    colour = colour * (1 - rim)[:, None]

    # Hair on the face and the shaved look of a scalp under hair
    strokes = 0.5 + 0.5 * noise(np.stack((ay * 420 + z * 1300, z * 520 - ay * 160, 0 * z), 1), hd.seed + 21)
    b = brow(ay, z, hd) * (x > 0.02)
    cover = np.clip(b * (0.45 + 1.0 * strokes), 0, 1) * (0.90 - 0.15 * old)
    brow_colour = np.minimum(hue * 0.75 + base * 0.04, base * 0.75)
    colour = colour + (brow_colour - colour) * cover[:, None]
    stubble = 0.0 * z
    if beard > 0:
        zone = np.maximum.reduce([smooth(0.040, 0.020, z) * smooth(-0.052, -0.020, z), smooth(0.074, 0.050, z) * smooth(0.034, 0.046, ay + 0.35 * (0.05 - z)), bump(z, 0.0600, 0.0065) * smooth(0.034, 0.022, ay)])
        zone = zone * smooth(-0.022, 0.006, x) * (1 - inside) * smooth(0.004, 0.012, np.abs(z - 0.030) + 0.6 * ay)
        dots = smooth(0.05, 0.55, noise(q * 1500, hd.seed + 31)) * 0.65 + 0.35
        stubble = np.clip(zone * dots * beard, 0, 1)
        colour = colour + (hue * 0.8 + base * 0.10 - colour) * (0.72 * stubble)[:, None]
    if hairy:
        edge = hairline(q, recede) + 0.003 * noise(q * 160, hd.seed + 41)
        cover = smooth(-0.004, 0.007, edge) * 0.88
        colour = colour + (hue * 0.9 + base * 0.05 - colour) * cover[:, None]

    # Relief in metres: pores, lip lines and wrinkles
    front = smooth(0.0, 0.05, x)
    h = 0.000055 * fine * (1 - 0.4 * inside) + 0.000060 * noise(q * 430, hd.seed + 4)
    h = h + 0.000045 * lines * inside + 0.00010 * b * strokes
    w = lambda *a: noise(np.stack(a, 1), hd.seed + 51)
    forehead = np.maximum(0, np.sin((z + 0.0022 * w(ay * 40, z * 20, 0 * z)) * 2 * math.pi / 0.0078)) ** 3 * smooth(0.140, 0.150, z) * smooth(0.178, 0.166, z) * smooth(0.050, 0.030, ay)
    ox, oz = ay - 0.0475, z - 0.1105
    crow = np.maximum(0, np.sin(np.arctan2(oz, ox + 0.004) * 11 + 1.5 * w(ay * 90, z * 90, 0 * z))) ** 3 * smooth(0.022, 0.006, np.hypot(ox, oz)) * smooth(-0.001, 0.004, ox)
    zz = np.clip((0.076 - z) / 0.034, 0, 1)
    smile = bump(ay, 0.0165 + 0.0145 * zz ** 0.8, 0.0024) * smooth(0.080, 0.070, z) * smooth(0.034, 0.048, z)
    under = np.maximum(0, np.sin((z - 0.10 * (ay - 0.03) ** 2 / 0.02) * 2 * math.pi / 0.0032)) ** 2 * bump(z, 0.0985, 0.005) * bump(ay, 0.031, 0.012)
    h = h - front * (old ** 1.2 + 0.04) * (0.00040 * forehead + 0.00036 * crow + 0.00014 * under + 0.00022 * smile)
    neck = np.maximum(0, np.sin((z + 0.05 * ay) * 2 * math.pi / 0.019)) ** 6 * smooth(-0.020, -0.032, z)
    h = h - (0.00015 + 0.0005 * old) * neck
    colour = colour * (1 - front * old * 0.20 * np.maximum(forehead * 0.7, crow))[:, None]

    du, dv = (np.minimum(np.linalg.norm(np.gradient(p, axis=i), axis=-1), 0.6 / size) for i in (1, 0))  # not across the edge of the layout
    normal = normal_map(h.reshape(size, size), np.maximum(du, 1e-5), np.maximum(dv, 1e-5), wrap=False)
    return srgb(colour).reshape(size, size, 3), normal


class _Key:
    """Hashable wrapper: painting is cached so that colour and relief come from one pass."""

    def __init__(self, *value):
        self.value = value
        self.id = (value[0].seed, value[0].body.h, value[0].age) + value[1:]

    def __hash__(self):
        return hash(self.id)

    def __eq__(self, other):
        return self.id == other.id


def face_images(hd, size, tone, hair="hair_dark", beard=0.0, recede=0.0, makeup=False, hairy=True):
    key = _Key(hd, size, tone, hair, float(beard), float(recede), bool(makeup), hairy)
    return {"face": lambda: _paint(key)[0], "face_normal": lambda: _paint(key)[1]}


def eye_image(kind, seed, size=256):
    y, x = (np.mgrid[0:size, 0:size] + 0.5) / size * 2 - 1
    r, a = np.hypot(x, y), np.arctan2(y, x)
    bright, deep = (np.array(c) for c in IRIS[kind])
    iris, pupil = 0.200, 0.074
    ring = np.stack((np.cos(a) * 9, np.sin(a) * 9, r * 14), -1)
    fibres = 0.5 + 0.5 * noise(np.stack((np.cos(a) * 26, np.sin(a) * 26, r * 5), -1), seed + 2)
    t = np.clip((r - pupil) / (iris - pupil), 0, 1)
    c = deep + (bright - deep) * (np.clip(0.30 + 0.9 * fibres, 0, 1.2) * (0.55 + 0.6 * np.sin(math.pi * np.clip(t * 0.9 + 0.1, 0, 1))))[..., None]
    c = c * (1 - 0.72 * smooth(0.78, 1.0, t))[..., None]
    white = np.array((0.62, 0.575, 0.53)) * (1 - 0.10 * smooth(0.35, 0.8, r))[..., None]
    veins = smooth(0.80, 0.97, 1 - np.abs(noise(np.stack((np.cos(a) * 8, np.sin(a) * 8, r * 5), -1), seed + 7) + 0.3 * noise(ring * 2, seed + 9))) * smooth(0.30, 0.55, r)
    white = white * (1 - veins[..., None] * np.array((0.10, 0.42, 0.42)))
    c = np.where((t < 1)[..., None], c, white)
    edge = smooth(iris * 0.94, iris * 1.05, r)[..., None]
    c = c * (1 - edge) + white * edge
    c = c * (1 - 0.50 * smooth(0.02, 0.26, y))[..., None]                                 # shade of the upper lid and lashes
    c = c * smooth(pupil * 0.90, pupil * 1.08, r)[..., None] + 0.002
    return srgb(c)
