# SPDX-License-Identifier: Apache-2.0
"""Tools held in the hand. The origin is the middle of the right hand's grip, +Z runs toward the working end, +X points back along the
hand toward the wrist and -Y out of the palm. That is the frame of the `grip_r` bone, so a tool attached there needs no offset."""
from __future__ import annotations

import math

from ..core.mesh import Asset, Mesh
from ..core.skeleton import HANDLE, SECOND_GRIP


def _handle(m, low, high, lod, role="timber"):
    """An oval shaft that thickens at the lower end and toward the head."""
    n = (14, 8, 5)[lod]
    span = high - low
    rows = [(0.0, 0.92), (0.012, 1.16), (0.05, 1.14), (0.12, 1.0), (0.55, 0.97), (0.80, 1.05), (1.0, 1.12)]
    if lod == 2:
        rows = [rows[0], rows[-1]]
    m.loft([[(HANDLE * s * 1.05 * math.cos(2 * math.pi * i / n), HANDLE * s * 0.95 * math.sin(2 * math.pi * i / n), low + span * t) for i in range(n)] for t, s in rows], role)


def _along_x(m, rows, role, lod):
    """A bar along X from rows of (x, z, half height, half width), with cut corners up close."""
    c = 0.45 if lod < 2 else 0
    ring = lambda x, z, h, w: [(x, y * w, z + v * h) for y, v in ([(1, -c), (1, c), (c, 1), (-c, 1), (-1, c), (-1, -c), (-c, -1), (c, -1)] if c else [(1, -1), (1, 1), (-1, 1), (-1, -1)])]
    m.loft([ring(*r) for r in rows], role, smooth=False)


def pickaxe(spec, lod):
    g, m = spec["geometry"], Mesh("tool")
    top = g["reach"]
    _handle(m, -g["behind"], top + 0.03, lod)
    r, n = g["head"] / 2, (9, 5, 3)[lod]
    rows = []
    for i in range(n):  # the head bends down toward both ends: a point on the striking side, a flat blade on the other
        t = -1 + 2 * i / (n - 1)
        a = abs(t)
        blade = t > 0
        rows.append((r * t, top - 0.055 * a ** 2, 0.024 * (1 - a) + 0.004, 0.021 * (1 - a) + (0.030 * a if blade else 0.004)))
    _along_x(m, rows, "metal_dark", lod)
    if lod < 2:
        m.box((0, 0, top - 0.004), (0.062, 0.050, 0.066), "metal_dark", 0.008)
    return Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {})), sockets={"grip_l": (0, 0, -SECOND_GRIP), "tip": (-r, 0, top - 0.055)})


def sledgehammer(spec, lod):
    g, m = spec["geometry"], Mesh("tool")
    top, r = g["reach"], g["head"] / 2
    _handle(m, -g["behind"], top + 0.036, lod)
    w = 0.030
    rows = [(-r, w * 0.86), (-r + 0.008, w), (-r * 0.45, w), (-r * 0.35, w * 0.90), (r * 0.35, w * 0.90), (r * 0.45, w), (r - 0.008, w), (r, w * 0.86)]
    _along_x(m, [(x, top, s, s) for x, s in (rows if lod == 0 else [rows[1], rows[-2]])], "metal", lod)
    if lod < 2:  # a painted band under the head
        m.cylinder((0, 0, top - 0.16), (0, 0, top - 0.12), HANDLE * 1.10, "paint", (14, 8)[lod])
    return Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {})), sockets={"grip_l": (0, 0, -SECOND_GRIP), "tip": (-r, 0, top)})


def radio(spec, lod):
    """A hand-held radio with its front toward the speaker and its back in the palm."""
    g, m = spec["geometry"], Mesh("tool")
    x, y, z = g["width"], g["depth"], g["height"]
    mid = 0.024
    m.box((0, 0, mid), (x, y, z), "polymer", 0.007 if lod < 2 else 0)
    top = mid + z / 2
    m.cylinder((x * 0.30, 0.002, top - 0.002), (x * 0.30, 0.002, top + 0.018), 0.0075, "polymer", (12, 8, 4)[lod])
    m.cylinder((x * 0.30, 0.002, top + 0.016), (x * 0.30, 0.002, top + g["aerial"]), 0.0050, "polymer", (10, 6, 3)[lod], 0.0036)
    if lod < 2:
        m.cylinder((-x * 0.22, 0, top - 0.002), (-x * 0.22, 0, top + 0.011), 0.0085, "polymer", (14, 8)[lod])
        front = -y / 2 - 0.0008
        m.box((0, front, mid + z * 0.27), (x * 0.66, 0.003, z * 0.17), "lens", 0.001)
        for i in range(5 if lod == 0 else 2):
            m.box((0, front, mid + z * 0.10 - i * 0.0075 * (1 if lod == 0 else 3)), (x * 0.56, 0.0026, 0.0032), "metal_dark")
        m.box((-x / 2 - 0.001, 0, mid + z * 0.16), (0.004, y * 0.5, 0.034), "paint", 0.001)
    if lod == 0:
        for i in range(9):
            m.box(((i % 3 - 1) * x * 0.24, -y / 2 - 0.0008, mid - z * 0.27 - (i // 3) * 0.0095), (0.0095, 0.003, 0.0058), "trim", 0.001)
    return Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {})), sockets={"microphone": (0, -y / 2, mid)})


GENERATORS = {"pickaxe": pickaxe, "sledgehammer": sledgehammer, "handheld_radio": radio}
