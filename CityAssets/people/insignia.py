# SPDX-License-Identifier: Apache-2.0
"""Original, fictional agency marks painted into one small atlas per uniform: a sleeve patch, large lettering and a name tape.

Atlas layout (u right, v up): patch in (0, 0.5)-(0.5, 1); emblem alone in (0.5, 0.5)-(1, 1); lettering in (0, 0.25)-(1, 0.5); name tape in (0, 0.125)-(1, 0.25);
ribbons in (0, 0)-(1, 0.125).
"""
from __future__ import annotations

import math

import numpy as np

from ..core.field import smooth
from ..core.texture import srgb

PATCH, EMBLEM, LETTERS, TAPE, RIBBONS = (0, .5, .5, 1), (.5, .5, 1, 1), (0, .25, 1, .5), (0, .125, 1, .25), (0, 0, 1, .125)

#: key -> short lettering, patch outline, emblem, field colour, border colour
MARKS = {
    "metropolitan_police": ("POLICE", "hexagon", "skyline", (0.012, 0.045, 0.200), (0.62, 0.62, 0.64)),
    "provincial_police": ("PROVINCIAL", "shield", "pine", (0.035, 0.065, 0.028), (0.60, 0.33, 0.05)),
    "federal_guard": ("GUARD", "square", "gate", (0.120, 0.012, 0.026), (0.62, 0.62, 0.64)),
    "investigative_bureau": ("BUREAU", "circle", "compass", (0.010, 0.014, 0.050), (0.58, 0.44, 0.16)),
    "marine_police": ("MARINE", "shield", "wave", (0.004, 0.070, 0.090), (0.62, 0.62, 0.60)),
    "coast_guard": ("COAST GUARD", "circle", "lighthouse", (0.420, 0.045, 0.010), (0.66, 0.66, 0.64)),
    "transit_police": ("TRANSIT", "hexagon", "rails", (0.050, 0.010, 0.120), (0.60, 0.46, 0.04)),
    "protective_services": ("PROTECTIVE", "square", "column", (0.014, 0.016, 0.020), (0.56, 0.40, 0.12)),
    "fire_ems": ("FIRE EMS", "shield", "flame", (0.250, 0.014, 0.010), (0.62, 0.46, 0.06)),
    "public_works": ("WORKS", "circle", "gear", (0.420, 0.130, 0.006), (0.03, 0.03, 0.03)),
}

_FONT = {  # seven rows of five bits, top first
    "A": (14, 17, 17, 31, 17, 17, 17), "B": (30, 17, 17, 30, 17, 17, 30), "C": (14, 17, 16, 16, 16, 17, 14), "D": (30, 17, 17, 17, 17, 17, 30), "E": (31, 16, 16, 30, 16, 16, 31), "F": (31, 16, 16, 30, 16, 16, 16), "G": (14, 17, 16, 23, 17, 17, 14),
    "I": (14, 4, 4, 4, 4, 4, 14), "K": (17, 18, 20, 24, 20, 18, 17), "L": (16, 16, 16, 16, 16, 16, 31), "M": (17, 27, 21, 21, 17, 17, 17), "N": (17, 25, 21, 19, 17, 17, 17), "O": (14, 17, 17, 17, 17, 17, 14), "P": (30, 17, 17, 30, 16, 16, 16), "R": (30, 17, 17, 30, 20, 18, 17),
    "S": (15, 16, 16, 14, 1, 1, 30), "T": (31, 4, 4, 4, 4, 4, 4), "U": (17, 17, 17, 17, 17, 17, 14), "V": (17, 17, 17, 17, 17, 10, 4), "W": (17, 17, 17, 21, 21, 27, 17), "H": (17, 17, 17, 31, 17, 17, 17), "Y": (17, 17, 10, 4, 4, 4, 4), " ": (0,) * 7,
}


def text(word, width, height):
    """Coverage of a word drawn with stroked letters, filling a width x height area with margins."""
    y, x = (np.mgrid[0:height, 0:width] + 0.5)
    pad = 0.10
    cell = min(width * (1 - 2 * pad) / (len(word) * 6 - 1), height * (1 - 2 * pad) / 7)
    x0, y0 = (width - cell * (len(word) * 6 - 1)) / 2, (height + cell * 7) / 2
    best = np.full((height, width), 9.0)
    for n, ch in enumerate(word):
        rows = _FONT[ch]
        on = [(c, r) for r in range(7) for c in range(5) if rows[r] >> (4 - c) & 1]
        for c, r in on:
            cx, cy = x0 + (n * 6 + c + 0.5) * cell, y0 - (r + 0.5) * cell
            for dc, dr in ((1, 0), (0, 1), (1, 1), (-1, 1)):
                if (c + dc, r + dr) in on and (dc == 0 or dr == 0 or ((c + dc, r) not in on and (c, r + dr) not in on)):
                    ex, ey = cx + dc * cell, cy - dr * cell
                    t = np.clip(((x - cx) * (ex - cx) + (y - cy) * (ey - cy)) / ((ex - cx) ** 2 + (ey - cy) ** 2), 0, 1)
                    best = np.minimum(best, np.hypot(x - cx - t * (ex - cx), y - cy - t * (ey - cy)) / cell)
    return smooth(0.62, 0.62 - min(0.5, 1.4 / cell), best)


def outline(shape, x, y):
    """Signed distance style value, negative inside, for coordinates in -1..1."""
    if shape == "circle":
        return np.hypot(x, y) - 0.92
    if shape == "hexagon":
        return np.maximum(np.abs(x) * 0.866 + np.abs(y) * 0.5, np.abs(y)) - 0.86
    if shape == "square":
        q = np.maximum(np.abs(x) - 0.62, np.abs(y) - 0.70)
        return np.hypot(np.maximum(np.abs(x) - 0.62, 0), np.maximum(np.abs(y) - 0.70, 0)) + np.minimum(q, 0) - 0.18
    # shield: flat top, sides curving to a point
    w = 0.80 * np.where(y > 0, 1.0, np.sqrt(np.clip(1 - (np.minimum(y, 0) / -0.95) ** 2, 0, 1)) ** 1.15)
    return np.maximum(np.abs(x) - w, y - 0.88 + 0.10 * np.abs(np.sin(2.2 * x)))


def emblem(kind, x, y):
    """Coverage of the symbol for coordinates in -1..1."""
    e = 0.02
    fill = lambda d: smooth(e, -e, d)
    box = lambda cx, cy, w, h: np.maximum(np.abs(x - cx) - w, np.abs(y - cy) - h)
    if kind == "skyline":
        d = np.minimum.reduce([box(-0.40, -0.12, 0.10, 0.28), box(-0.14, 0.05, 0.11, 0.45), box(0.13, -0.05, 0.10, 0.35), box(0.38, 0.12, 0.10, 0.52), box(0, -0.52, 0.58, 0.05)])
        star = np.hypot(x + 0.14, y - 0.66) - 0.07
        return fill(np.minimum(d, star))
    if kind == "pine":
        tree = np.minimum.reduce([np.maximum(np.abs(x) * 1.0 + (y - t) * 0.62, b - y) for t, b in ((0.70, 0.18), (0.40, -0.12), (0.10, -0.42))])
        river = np.maximum(np.abs(y + 0.66 - 0.07 * np.sin(x * 9)) - 0.045, np.abs(x) - 0.52)
        return fill(np.minimum.reduce([tree, box(0, -0.48, 0.05, 0.09), river]))
    if kind == "gate":
        wall = np.minimum.reduce([box(0, -0.10, 0.62, 0.42)] + [box(c, 0.42, 0.10, 0.11) for c in (-0.52, -0.17, 0.17, 0.52)])
        door = np.minimum(box(0, -0.30, 0.24, 0.24), np.hypot(x, y + 0.06) - 0.24)
        bars = np.minimum.reduce([box(c, -0.2, 0.022, 0.34) for c in (-0.13, 0, 0.13)] + [box(0, -0.22, 0.24, 0.02)])
        return fill(np.minimum(np.maximum(wall, -door), np.maximum(bars, door)))
    if kind == "compass":
        r, a = np.hypot(x, y), np.arctan2(y, x)
        ring = np.abs(r - 0.66) - 0.045
        point = lambda n, long, wide: np.minimum.reduce([np.abs(-x * math.sin(q) + y * math.cos(q)) / wide + np.abs(x * math.cos(q) + y * math.sin(q)) / long - 1 for q in (n, n + math.pi / 2)]) * 0.1
        return np.maximum(fill(ring), np.maximum(smooth(0.01, -0.01, point(0, 0.60, 0.12)), smooth(0.01, -0.01, point(math.pi / 4, 0.36, 0.09))))
    if kind == "wave":
        waves = np.minimum.reduce([np.maximum(np.abs(y - c - 0.10 * np.abs(np.sin(x * 5.2 + s))) - 0.050, np.abs(x) - w) for c, s, w in ((-0.02, 0, 0.62), (-0.28, 0.8, 0.52), (-0.54, 0, 0.34))])
        a = np.arctan2(x, y - 0.48)
        star = np.hypot(x, y - 0.48) * (1 + 0.55 * np.abs(((a / (2 * math.pi / 5)) % 1) * 2 - 1)) - 0.30
        star = np.hypot(x, y - 0.48) - 0.26 * (1 - 0.50 * np.abs((((a / (2 * math.pi / 5)) + 0.0) % 1) * -2 + 1) ** 0.8 * 0 - 0.52 * (1 - np.abs((((a / (2 * math.pi / 5))) % 1) * 2 - 1)))
        return fill(np.minimum(waves, star))
    if kind == "lighthouse":
        tower = np.maximum(np.abs(x) - (0.13 - 0.10 * (y + 0.1)), np.abs(y + 0.12) - 0.42)
        lamp, roof = box(0, 0.40, 0.09, 0.07), np.maximum(np.abs(x) + (y - 0.62) * 1.0, 0.49 - y)
        beams = np.maximum(np.maximum(np.abs(y - 0.40) - 0.30 * (np.abs(x) - 0.05), 0.20 - np.abs(x)), np.abs(x) - 0.66)
        sea = np.maximum(np.abs(y + 0.62 - 0.04 * np.sin(x * 14)) - 0.04, np.abs(x) - 0.50)
        band = np.abs(y + 0.05) - 0.05
        return fill(np.minimum.reduce([np.maximum(tower, -band), lamp, roof, np.maximum(beams, np.abs(y - 0.40) - 0.13), sea]))
    if kind == "rails":
        t = (y + 0.72) / 1.36
        rail = np.minimum.reduce([np.abs(np.abs(x) - (0.50 - 0.38 * t)) - (0.060 - 0.035 * t), 9 + 0 * x])
        ties = np.minimum.reduce([np.maximum(np.abs(y - c) - 0.045 * s, np.abs(x) - 0.68 * s) for c, s in ((-0.56, 1.0), (-0.28, 0.82), (-0.05, 0.66), (0.14, 0.53), (0.30, 0.43))])
        d = np.maximum(np.minimum(rail, ties), np.abs(y + 0.02) - 0.62)
        return fill(np.minimum(d, np.maximum(np.hypot(x, y - 0.66) - 0.13, -9)))
    if kind == "column":
        d = np.minimum.reduce([box(c, -0.02, 0.055, 0.40) for c in (-0.18, 0, 0.18)] + [box(0, 0.46, 0.32, 0.055), box(0, -0.50, 0.36, 0.055)])
        r, a = np.hypot(x, y), np.arctan2(y, np.abs(x))
        leaf = np.maximum(np.abs(r - 0.64) - 0.075 * np.abs(np.sin(a * 6.5)), a - 1.0)
        return fill(np.minimum(d, np.maximum(leaf, -1.5 - a)))
    if kind == "flame":
        body = np.hypot(x * (1.25 + 0.9 * np.maximum(0, y + 0.1)) - 0.12 * np.sin(y * 5), (y + 0.10) * 0.80) - 0.48
        core = np.hypot(x * (1.6 + 1.6 * np.maximum(0, y + 0.3)), (y + 0.30) * 1.0) - 0.22
        return fill(np.maximum(body, -core))
    r, a = np.hypot(x, y), np.arctan2(y, x)
    return fill(np.maximum(r - (0.56 + 0.11 * np.clip(np.sin(a * 8) * 3, -1, 1)), 0.24 - r))


def atlas(agency, name="", size=512, background=None):
    word, shape, kind, field, border = MARKS[agency]
    field, border = np.array(field), np.array(border)
    out = np.empty((size, size, 3))
    out[:] = field if background is None else background
    h = size // 2
    y, x = (np.mgrid[0:h, 0:h] + 0.5) / h * 2 - 1
    d = outline(shape, x, y)
    stitch = 0.90 + 0.10 * np.sin((x + y) * 160)
    img = np.broadcast_to(field, (h, h, 3)) * stitch[..., None]
    edge = smooth(-0.115, -0.095, d)[..., None]
    img = img * (1 - edge) + border * stitch[..., None] * edge
    mark = emblem(kind, x / 0.80, (y - 0.02) / 0.80) * smooth(-0.15, -0.19, d)
    img = img * (1 - mark[..., None]) + border * 1.15 * stitch[..., None] * mark[..., None]
    out[h:, :h] = img
    solo = emblem(kind, x, y)[..., None]
    out[h:, h:] = field * (1 - solo) + border * 1.15 * solo
    q = size // 4
    t = text(word, size, q)[..., None]
    dark = field * 0.5 if background is None else np.asarray(background)
    out[q:h] = dark * (1 - t) + np.array((0.70, 0.70, 0.68)) * t
    e = size // 8
    t = text(name or word, size, e)[..., None]
    out[e:q] = dark * (1 - t) + np.array((0.55, 0.55, 0.52)) * t
    # Service ribbons: striped colours derived from the agency's own.
    u = (np.arange(size) + 0.5) / size * 6
    cell, w = np.floor(u).astype(int), np.abs((u % 1) - 0.5) * 2
    hues = np.array([field * 2.2 + 0.02, border, (0.30, 0.02, 0.03), (0.02, 0.09, 0.05), (0.45, 0.30, 0.04), (0.03, 0.06, 0.22)])
    stripe = np.where((w < 0.22)[:, None], hues[(cell + 1) % 6], np.where((w < 0.55)[:, None], hues[cell % 6], np.where((w < 0.72)[:, None], hues[(cell + 3) % 6], hues[cell % 6] * 0.6)))
    out[:e] = stripe[None]
    return srgb(np.clip(out, 0, 1))


def clip(shape):
    """Warp a square grid to the outline of a patch."""
    def f(s, t):
        r = np.maximum(np.abs(s), np.abs(t)) * 2
        a = np.arctan2(t, s)
        q = np.linspace(0, 1.3, 200)
        lim = np.array([q[outline(shape, q * math.cos(x), q * math.sin(x)) < 0].max() for x in a.ravel()]).reshape(a.shape)
        return 0.5 * r * lim * np.cos(a), 0.5 * r * lim * np.sin(a)
    return f
