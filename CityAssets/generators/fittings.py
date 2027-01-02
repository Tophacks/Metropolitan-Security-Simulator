# SPDX-License-Identifier: Apache-2.0
"""What vehicles of every kind have inside and underneath: seats, dashboards, steering wheels, door linings, brakes and axles.

One set of parts for cars, trucks, boats and helicopters, so that all of them are built to the same standard. That a vehicle is assembled from
fitted parts of a shared kit (seats with bolsters, a binnacle under a hood, hinges, steps, guards) is an idea of Frontline's vehicle
construction review (MIT, see THIRD_PARTY_NOTICES.md); the shapes and the code here are Metropolitan's own.
"""
from __future__ import annotations

import math

import numpy as np

#: half a cross-section of a cushion, from the middle to the side: across, and how thick; the raised part is the bolster
CUSHION = [(0.0, 0.78), (0.52, 0.80), (0.74, 1.12), (0.92, 1.10), (1.0, 0.55), (0.96, 0.0)]


def _pad(m, rows, role):
    """A cushion along `rows` of (middle of the underside, direction of its thickness, half width, thickness)."""
    rings = []
    for at, up, half, thick in rows:
        at, up = np.array(at, float), np.array(up, float) / np.linalg.norm(up)
        ring = [at + np.array((0, half * a, 0)) + up * thick * t for a, t in CUSHION]
        ring += [at + np.array((0, -half * a, 0)) + up * thick * t for a, t in CUSHION[:0:-1]]
        rings.append([tuple(p) for p in ring])
    m.loft(rings, role)


def seat(m, x, y, z, lod, width=0.52, head=True, role="seat", belt=True):
    """A seat whose hips rest at x; z is the floor below it."""
    h = width / 2
    if lod:
        m.box((x + 0.02, y, z + 0.20), (0.50, width, 0.20), role)
        m.box((x - 0.27, y, z + 0.58), (0.14, width * 0.94, 0.62), role, shift=-0.16)
        return
    _pad(m, [((x + 0.30, y, z + 0.17), (0.3, 0, 1), h * 0.94, 0.10), ((x + 0.24, y, z + 0.16), (0, 0, 1), h, 0.155), ((x - 0.20, y, z + 0.13), (0, 0, 1), h, 0.14)], role)
    _pad(m, [((x - 0.27, y, z + 0.20), (1, 0, 0.25), h * 0.92, 0.13), ((x - 0.37, y, z + 0.52), (1, 0, 0.25), h, 0.145), ((x - 0.46, y, z + 0.84), (1, 0, 0.25), h * 0.80, 0.09)], role)
    m.box((x - 0.02, y, z + 0.07), (0.40, width * 0.72, 0.13), "metal_dark")
    if head:
        m.box((x - 0.49, y, z + 0.94), (0.10, 0.26, 0.17), role, 0.035, shift=-0.03)
    if belt:  # the strap over the backrest
        m.beam((x - 0.33, y + h * 0.72, z + 0.86), (x - 0.13, y - h * 0.70, z + 0.34), 0.045, "trim", 0.006)


def steering_wheel(m, centre, lean, radius=0.185, sides=16, column=0.30):
    """Rim, hub with a boss and three spokes. `lean` is the direction from the driver to the dashboard."""
    c, axis = np.array(centre, float), np.array(lean, float) / np.linalg.norm(lean)
    a = np.array((0, 1.0, 0))
    b = np.cross(a, axis)
    ring = [c + radius * (math.cos(t) * a + math.sin(t) * b) for t in (2 * math.pi * i / sides for i in range(sides))]
    verts = [tuple(p + 0.014 * (math.cos(q) * (p - c) / radius + math.sin(q) * axis)) for p in ring for q in (0, 2.1, 4.2)]
    m.add(verts, [(i * 3 + j, i * 3 + (j + 1) % 3, (i + 1) % sides * 3 + (j + 1) % 3, (i + 1) % sides * 3 + j) for i in range(sides) for j in range(3)], "trim", True)
    m.cylinder(tuple(c - axis * 0.004), tuple(c + axis * 0.05), 0.055, "trim", 8)
    for t in (0.1, math.pi - 0.1, math.pi * 1.5 if b[2] > 0 else math.pi / 2):
        m.beam(tuple(c + axis * 0.02), tuple(c + axis * 0.004 + radius * (math.cos(t) * a + math.sin(t) * b)), 0.026, "trim", 0.010)
    if column:
        m.beam(tuple(c + axis * 0.04), tuple(c + axis * column), 0.05, "trim")


def dashboard(m, x, half, top, lod, driver, screen=True):
    """Board across the vehicle with its front edge at x + 0.34. `driver` is the side where the hood with the instruments sits."""
    depth, drop = 0.34, 0.27
    shape = [(0.02, -drop), (0.0, -0.10), (0.05, -0.02), (0.16, 0.0), (depth, -0.03), (depth, -drop)]
    m.loft([[(x + a, s * half, top + b) for a, b in shape] for s in (-1, 1)], "cabin", smooth=False)
    if lod:
        return
    m.loft([[(x + 0.02 + a, driver + s * 0.19, top + b * k) for a, b in ((0, -0.05), (0.0, 0.05), (0.05, 0.085), (0.17, 0.05), (0.19, -0.03))] for s, k in ((-1, 0.75), (-0.55, 1.0), (0.55, 1.0), (1, 0.75))], "cabin")
    m.box((x + 0.016, driver, top + 0.02), (0.010, 0.28, 0.06), "screen")
    if screen:
        m.box((x - 0.01, 0, top + 0.01), (0.018, 0.25, 0.145), "trim", 0.004)
        m.box((x - 0.021, 0, top + 0.01), (0.004, 0.225, 0.12), "screen")
    for y in (driver + math.copysign(0.27, driver or 1), 0.16 * -math.copysign(1, driver or 1), -driver - math.copysign(0.20, driver or 1)):
        if abs(y) < half - 0.06:
            m.box((x + 0.012, y, top - 0.075), (0.018, 0.10, 0.045), "metal_dark")


def doors_inside(m, places, lod):
    """Armrest, pull and pocket on the lining of each door: (x, half width there, height of the sill of its window, side)."""
    for x, half, top, side in places:
        m.box((x, side * (half - 0.055), top - 0.17), (0.40, 0.085, 0.045), "cabin")
        m.box((x + 0.02, side * (half - 0.030), top - 0.44), (0.46, 0.035, 0.11), "cabin")
        m.box((x + 0.20, side * (half - 0.022), top - 0.085), (0.10, 0.022, 0.026), "nickel")


def pedals(m, x, y, z):
    for dy, w in ((0.08, 0.09), (-0.05, 0.05)):
        m.box((x, y + dy, z + 0.14), (0.02, w, 0.09), "metal_dark", shift=0.03)


def terminal(m, x, z):
    """The computer of a patrol vehicle on its arm beside the driver."""
    m.beam((x + 0.10, 0, z), (x + 0.06, 0, z + 0.30), 0.03, "metal_dark")
    m.box((x + 0.02, 0.0, z + 0.31), (0.21, 0.28, 0.022), "trim")
    m.box((x + 0.12, 0.0, z + 0.42), (0.016, 0.28, 0.20), "trim", shift=0.04)
    m.box((x + 0.111, 0.0, z + 0.42), (0.004, 0.25, 0.17), "screen", shift=0.034)


def brakes(m, r, h, seg):
    """Disc and caliper that are seen between the spokes."""
    m.cylinder((0, -h * 0.06, 0), (0, h * 0.10, 0), r * 0.47, "metal", seg)
    m.box((r * 0.40, h * 0.03, 0), (r * 0.16, h * 0.42, r * 0.34), "metal_dark")


def underside(m, axles, half, r, clear, back, driven=True):
    """Axle beams with springs, a propeller shaft and the exhaust. A car on its roof, or seen from the kerb, is not hollow."""
    for i, x in enumerate(axles):
        m.beam((x, -half, r * 0.92), (x, half, r * 0.92), 0.075, "metal_dark")
        for s in (1, -1):
            m.beam((x + 0.34 * (1 if i else -1), s * half * 0.42, clear + 0.05), (x, s * half * 0.90, r * 0.84), 0.05, "metal_dark")
            m.cylinder((x, s * half * 0.84, r * 0.95), (x, s * half * 0.78, r * 1.75), 0.055, "metal_dark", 6)
    if driven and len(axles) > 1:
        m.beam((axles[0], 0, clear + 0.06), (axles[-1], 0, r * 0.9), 0.07, "metal_dark")
    m.cylinder((axles[0] - 0.5, -half * 0.35, clear + 0.02), (back + 0.35, -half * 0.55, clear + 0.06), 0.032, "metal", 6)
    m.cylinder((back + 0.55, -half * 0.55, clear + 0.07), (back + 0.02, -half * 0.55, clear + 0.07), 0.055, "metal", 8)
