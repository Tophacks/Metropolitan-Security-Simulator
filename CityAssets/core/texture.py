# SPDX-License-Identifier: Apache-2.0
"""Procedural textures in plain NumPy: seamless surface tiles, strand maps and helpers for painting."""
from __future__ import annotations

import math
from functools import lru_cache

import numpy as np

from .field import bump, fbm, noise, smooth

#: tile -> (size in metres, strength of the relief)
TILES = {"twill": (0.016, 1.0), "serge": (0.011, 0.8), "poplin": (0.010, 0.6), "denim": (0.022, 1.2), "knit": (0.024, 1.2), "ripstop": (0.030, 0.9), "webbing": (0.018, 1.3), "leather": (0.045, 0.9), "moulded": (0.020, 0.5), "skin": (0.014, 0.55), "strand_lines": (0.030, 1.0)}


def srgb(c):
    c = np.clip(np.asarray(c, float), 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - 0.055)


def normal_map(height, metres_u, metres_v, wrap=True):
    """Tangent-space normals (as colours) of a height field in metres. Rows run upward, matching texture v."""
    if wrap:
        du, dv = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / 2, (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / 2
    else:
        du, dv = np.gradient(height, axis=1), np.gradient(height, axis=0)
    n = np.stack((-du / metres_u, -dv / metres_v, np.ones_like(height)), -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return n * 0.5 + 0.5


def _cell(x, y, n, seed, wrap):
    """Distances to the nearest and second nearest scattered point, periodic."""
    gx, gy = x * n, y * n
    ix, iy = np.floor(gx), np.floor(gy)
    a = b = np.full(x.shape, 9.0)
    for oy in (-1, 0, 1):
        for ox in (-1, 0, 1):
            cx, cy = ix + ox, iy + oy
            q = np.stack((cx, cy, 0 * cx), -1)
            jx, jy = (noise(q, seed + k, n) * 0.40 + 0.5 for k in (0, 5))
            d = np.hypot(cx + jx - gx, cy + jy - gy)
            b = np.where(d < a, a, np.minimum(b, d))
            a = np.minimum(a, d)
    return a, b


@lru_cache(maxsize=None)
def tile(name, size=256):
    """Normal map of a seamless tile."""
    y, x = np.mgrid[0:size, 0:size] / size
    metres = TILES[name][0]
    tau = 2 * math.pi
    grain = fbm(np.stack((x * 32, y * 32, 0 * x), -1), 3, 2, 32)
    if name in ("twill", "serge", "denim"):
        n = {"twill": 16, "serge": 14, "denim": 16}[name]
        rib = np.abs(np.sin(tau * (x * n + y * n) / 2)) ** 0.7
        thread = np.abs(np.sin(tau * (x * n * 2 - y * n / 1) / 2)) ** 0.5
        h = rib * (0.65 + 0.35 * thread)
        depth = metres / n * 0.22
    elif name in ("poplin", "ripstop"):
        n = 20
        a, b = np.abs(np.sin(tau * x * n / 2)), np.abs(np.sin(tau * y * n / 2))
        over = (np.floor(x * n) + np.floor(y * n)) % 2
        h = np.where(over > 0, a ** 0.6 * (0.6 + 0.4 * b), b ** 0.6 * (0.6 + 0.4 * a))
        if name == "ripstop":
            line = np.maximum(bump((x * 5) % 1, 0.5, 0.07), bump((y * 5) % 1, 0.5, 0.07))
            h = h * 0.7 + line * 1.3
        depth = metres / n * 0.20
    elif name == "knit":
        n = 12
        u, v = (x * n) % 1, (y * n + 0.35 * np.abs(np.sin(tau * x * n / 2)) * 1.0) % 1
        h = np.sin(math.pi * u) ** 0.6 * (0.55 + 0.45 * np.sin(math.pi * v))
        depth = metres / n * 0.22
    elif name == "webbing":
        n = 9
        over = (np.floor(x * n) + np.floor(y * n * 2)) % 2
        h = np.where(over > 0, np.abs(np.sin(tau * x * n / 2)), 0.55 * np.abs(np.sin(tau * y * n)))
        depth = metres / n * 0.14
    elif name == "leather":
        a, b = _cell(x, y, 26, 11, 26)
        h = smooth(0.0, 0.32, b - a) + 0.25 * grain
        depth = 0.00016
    elif name == "strand_lines":
        h = noise(np.stack((x * 48, y * 3, 0 * x), -1), 5, (48, 3, 1)) + 0.6 * noise(np.stack((x * 96, y * 6, 0 * x), -1), 6, (96, 6, 1))
        depth = 0.00022
    elif name == "skin":
        a, b = _cell(x, y, 20, 23, 20)
        h = smooth(0.0, 0.35, b - a) * 0.8 + 0.3 * grain
        depth = 0.000055
    else:  # moulded plastic
        h = grain
        depth = 0.000060
    return normal_map((h + 0.10 * grain) * depth * TILES[name][1], metres / size, metres / size)


@lru_cache(maxsize=None)
def strands(size=512):
    """Four hair locks side by side: brightness and coverage of fine strands along v, darker at the root, thinning out at the tip and the sides."""
    y, x = np.mgrid[0:size, 0:size] / size
    light, cover = np.zeros((size, size)), np.zeros((size, size))
    for k in range(136):
        q = np.array([[k + 0.5, 0.5, 0.5]])
        a, b, c, d = (float(noise(q * 7.13, 40 + s)[0]) * 0.5 + 0.5 for s in range(4))
        lock, place = k % 4, (k // 4 + 0.5) / 34
        off = (place - 0.5) * 0.93 + 0.05 * (a - 0.5)
        # Strands of a lock lean together toward the tip.
        centre = (lock + 0.5 + off * (1 - 0.45 * y ** 1.6)) / 4 + 0.006 * np.sin(2.4 * y + 6 * b) * y
        length = (1.02 - 0.42 * abs(off) * 2 * d - 0.16 * c)
        wide = (0.0019 + 0.0016 * c) * (1 - 0.55 * np.clip(y / length, 0, 1) ** 3)
        on = smooth(wide * 1.35, wide * 0.65, np.abs(x - centre)) * (y < length)
        tone = 0.30 + 0.62 * b + 0.18 * (1 - np.clip(np.abs(x - centre) / wide, 0, 1))
        light = np.where(on > cover * 0.9, tone, light)
        cover = np.maximum(cover, on)
    light = np.where(cover > 0.02, light, 0.72) * (0.62 + 0.38 * smooth(0.0, 0.30, y))
    g = srgb(np.clip(light, 0, 1.0))
    return np.dstack((g, g, g, cover))
