# SPDX-License-Identifier: Apache-2.0
"""Paints faces and eyes. Every texel is mapped back to a position on the head, so colour follows the sculpture and its individual traits."""
from __future__ import annotations

import math
from functools import lru_cache

import numpy as np

from ..core.field import bump, cast, fbm, noise, smooth
from ..core.materials import FINISHES
from ..core.mesh import interpolate
from ..core.texture import normal_map, srgb
from .head import MOUTH_Z

IRIS = {"brown": ((0.105, 0.040, 0.014), (0.030, 0.012, 0.006)), "dark": ((0.040, 0.017, 0.009), (0.012, 0.006, 0.004)), "hazel": ((0.190, 0.105, 0.030), (0.060, 0.050, 0.020)), "blue": ((0.130, 0.235, 0.360), (0.040, 0.085, 0.160)), "green": ((0.140, 0.190, 0.085), (0.045, 0.080, 0.045)), "grey": ((0.210, 0.250, 0.275), (0.070, 0.090, 0.110))}


def hairline(p, recede=0.0):
    """How far a point lies inside the hair-bearing scalp, in metres; negative on the face, ears and neck."""
    az = np.degrees(np.abs(np.arctan2(p[:, 1], p[:, 0])))
    line = [(0, 0.1745), (14, 0.1755), (28, 0.1750), (42, 0.1640), (54, 0.1480), (66, 0.1380), (74, 0.1130), (82, 0.1020), (90, 0.1240), (104, 0.1240), (114, 0.0980), (126, 0.0640), (150, 0.0480), (180, 0.0440)]
    x = np.linspace(0, 180, 181)
    z = np.interp(az, x, [interpolate(line, t) for t in x])
    z = z + recede * (0.026 * bump(az, 30, 15) + 0.010 * bump(az, 0, 16))
    return p[:, 2] - z


def positions(hd, size):
    """Local position on the head for each texel, sampled coarsely and interpolated."""
    n = 176
    c = (np.arange(n) + 0.5) / n
    s = c * 2 - 1
    az = math.pi * (hd.FRONT * s + (1 - hd.FRONT) * s ** 3)
    z = np.interp(c, (0.0, 0.14, 0.90, 1.0), (-0.10, -0.01, 0.16, 0.232))
    A, Z = np.meshgrid(az, z)
    d = np.stack((np.cos(A).ravel(), np.sin(A).ravel(), 0 * A.ravel()), 1)
    r = cast(hd.field, np.stack((0 * A.ravel(), 0 * A.ravel(), Z.ravel()), 1), d, 0.17, samples=30).reshape(n, n)
    t = np.clip(((np.arange(size) + 0.5) / size) * n - 0.5, 0, n - 1.001)
    i = t.astype(int)
    f = t - i
    along = r[:, i] * (1 - f) + r[:, i + 1] * f
    full = along[i] * (1 - f[:, None]) + along[i + 1] * f[:, None]
    q = (np.arange(size) + 0.5) / size
    s = q * 2 - 1
    az = math.pi * (hd.FRONT * s + (1 - hd.FRONT) * s ** 3)
    z = np.interp(q, (0.0, 0.14, 0.90, 1.0), (-0.10, -0.01, 0.16, 0.232))
    return np.stack((full * np.cos(az)[None], full * np.sin(az)[None], np.broadcast_to(z[:, None], full.shape)), -1)


def brow(y, z, hd):
    """Coverage of the eyebrow at (|y|, z)."""
    lift = 0.0007 * hd.g["brow"]
    line = np.interp(y, (0.008, 0.014, 0.036, 0.0500, 0.056), (0.1300, 0.1307, 0.1328 + 0.0008 * hd.g["brow_arch"], 0.1308, 0.1280)) + 0.0012 * (0.5 - hd.frame) - lift - 0.0010 * hd.frame
    thick = np.interp(y, (0.006, 0.013, 0.034, 0.053), (0.0022, 0.0042, 0.0032, 0.0006)) * (0.60 + 0.46 * hd.frame)
    return smooth(1.25, 0.55, np.abs(z - line) / np.maximum(thick, 1e-4)) * smooth(0.0065, 0.0125, y) * smooth(0.0555, 0.047, y)


@lru_cache(maxsize=4)
def _paint(key):
    hd, size, tone, hair, beard, recede, makeup, painted_eyes, hairy = key.value
    p = positions(hd, size)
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
    c = np.clip(ay / hd.half, 0, 1)
    phi = np.arccos(c)
    top, low, mid = hd.lip(phi, 1.0)[1], hd.lip(-phi, 1.0)[1], hd.lip(phi, 0.0)[1]
    inside = smooth(-0.0006, 0.0007, top - z) * smooth(-0.0009, 0.0011, z - low) * smooth(1.0, 0.93, ay / hd.half) * (x > 0.04)
    d = float(np.clip(dark, 0, 1))
    lipc = base * np.array((0.90, 0.54 + 0.22 * d, 0.54 + 0.26 * d)) * (1 - 0.10 * hd.frame) + np.array((0.012, 0.0, 0.002))
    if makeup:
        lipc = np.array((0.30, 0.045, 0.045)) * (0.5 + 0.6 * base.mean() / 0.4)
    lines = 0.5 + 0.5 * np.sin(y * 5200 + 2.5 * noise(q * 300, 5))
    lipc = lipc[None] * (0.90 + 0.12 * lines[:, None]) * (1 - 0.26 * bump(z, mid, 0.0013))[:, None]
    colour = colour + (lipc - colour) * (0.86 * inside)[:, None]

    # Contact shadows that the mesh is too coarse to hold
    ln = 0.0022 * hd.g["nose_length"]
    wd = 1 + 0.085 * hd.g["nose_width"] + 0.05 * (hd.frame - 0.5)
    nostril = np.exp(-(((ay - 0.0066 * wd) / 0.0030) ** 2 + ((z - 0.0700 + ln) / 0.0018) ** 2)) * (x > 0.08)
    colour = colour * (1 - 0.80 * nostril[:, None])
    # Lash line and the crease above the lid
    e = np.stack((ay - hd.eye[1], z - hd.eye[2]), 1)
    ph = np.arccos(np.clip(e[:, 0] / 0.0148, -1, 1))
    lid_top, lid_low = hd.lid(ph)[:, 2] - hd.eye[2], hd.lid(-ph)[:, 2] - hd.eye[2]
    near = (np.abs(e[:, 0]) < 0.0150) * (x > 0.03)
    rim = near * np.maximum(bump(e[:, 1], lid_top, 0.0009) * (0.42 + 0.40 * bool(makeup)), 0.35 * bump(e[:, 1], lid_low, 0.0008))
    crease = near * bump(e[:, 1], lid_top + 0.0036, 0.0008) * 0.30
    colour = colour * (1 - np.maximum(rim, crease))[:, None]
    if painted_eyes:
        hole = near * smooth(-0.0004, 0.0004, lid_top - e[:, 1]) * smooth(-0.0004, 0.0004, e[:, 1] - lid_low)
        r = np.hypot(e[:, 0], e[:, 1] - 0.0002)
        ball = np.where((r < 0.0058)[:, None], np.array((0.035, 0.018, 0.010)), np.array((0.50, 0.46, 0.42)))
        colour = colour + (ball - colour) * hole[:, None]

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

    du = np.linalg.norm(np.gradient(p, axis=1), axis=-1)
    dv = np.linalg.norm(np.gradient(p, axis=0), axis=-1)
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


def face_images(hd, size, tone, hair="hair_dark", beard=0.0, recede=0.0, makeup=False, painted_eyes=False, hairy=True):
    key = _Key(hd, size, tone, hair, float(beard), float(recede), bool(makeup), painted_eyes, hairy)
    return {"face": lambda: _paint(key)[0], "face_normal": lambda: _paint(key)[1]}


def eye_image(kind, seed, size=256):
    y, x = (np.mgrid[0:size, 0:size] + 0.5) / size * 2 - 1
    r, a = np.hypot(x, y), np.arctan2(y, x)
    bright, deep = (np.array(c) for c in IRIS[kind])
    iris, pupil = 0.252, 0.088
    ring = np.stack((np.cos(a) * 9, np.sin(a) * 9, r * 14), -1)
    fibres = 0.5 + 0.5 * noise(np.stack((np.cos(a) * 26, np.sin(a) * 26, r * 5), -1), seed + 2)
    t = np.clip((r - pupil) / (iris - pupil), 0, 1)
    c = deep + (bright - deep) * (np.clip(0.30 + 0.9 * fibres, 0, 1.2) * (0.55 + 0.6 * np.sin(math.pi * np.clip(t * 0.9 + 0.1, 0, 1))))[..., None]
    c = c * (1 - 0.72 * smooth(0.78, 1.0, t))[..., None]
    white = np.array((0.62, 0.575, 0.53)) * (1 - 0.10 * smooth(0.35, 0.8, r))[..., None]
    veins = smooth(0.80, 0.97, 1 - np.abs(noise(np.stack((np.cos(a) * 8, np.sin(a) * 8, r * 5), -1), seed + 7) + 0.3 * noise(ring * 2, seed + 9))) * smooth(0.36, 0.62, r)
    white = white * (1 - veins[..., None] * np.array((0.10, 0.42, 0.42)))
    c = np.where((t < 1)[..., None], c, white)
    edge = smooth(iris * 0.94, iris * 1.05, r)[..., None]
    c = c * (1 - edge) + white * edge
    c = c * (1 - 0.50 * smooth(0.02, 0.26, y))[..., None]                                 # shade of the upper lid and lashes
    c = c * smooth(pupil * 0.90, pupil * 1.08, r)[..., None] + 0.002
    return srgb(c)
