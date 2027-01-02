# SPDX-License-Identifier: Apache-2.0
"""Road vehicles. Cars, vans and cabs stand on the curved skin of `coachwork`; heavy vehicles are assembled from chamfered volumes."""
from __future__ import annotations

import math

import numpy as np

from ..core.mesh import Asset, Mesh
from . import fittings
from .coachwork import Coach, interior, mix, pebble


def wheel(name, radius, width, lod, spokes=5, disc=False):
    """Wheel centred on the origin with its axle along Y. The outer face looks toward +Y. `disc` gives a flat pressed-steel truck wheel."""
    m = Mesh(name)
    seg = (24, 16, 10)[lod]
    if lod == 1:
        spokes = min(spokes, 5)
    h = width / 2
    if lod == 2:
        m.cylinder((0, -h, 0), (0, h, 0), radius, "tyre", seg)
        m.cylinder((0, h, 0), (0, h + 0.004, 0), radius * 0.62, "rim", seg)
        return m
    # Tyre and rim as one closed ring profile, revolved about Y.
    r = radius
    profile = [(r * 0.62, -h * 0.95), (r * 0.95, -h * 0.94), (r, -h * 0.6), (r, h * 0.6), (r * 0.95, h * 0.92), (r * 0.80, h), (r * 0.66, h * 0.92), (r * 0.60, h * 0.45)]
    verts, faces, n = [], [], len(profile)
    for k in range(seg):
        t = 2 * math.pi * k / seg
        verts += [(p * math.cos(t), y, p * math.sin(t)) for p, y in profile]
    for k in range(seg):
        q = (k + 1) % seg
        faces += [(k * n + i, k * n + (i + 1) % n, q * n + (i + 1) % n, q * n + i) for i in range(n)]
    m.add(verts, faces, "tyre", True)
    if disc:
        m.cylinder((0, -h * 0.5, 0), (0, h * 0.75, 0), r * 0.61, "rim", seg)
        m.cylinder((0, h * 0.7, 0), (0, h * 1.02, 0), r * 0.20, "metal", max(8, seg // 2))
        for k in range(8 if lod == 0 else 0):
            t = 2 * math.pi * k / 8
            m.cylinder((r * 0.43 * math.cos(t), h * 0.7, r * 0.43 * math.sin(t)), (r * 0.43 * math.cos(t), h * 0.765, r * 0.43 * math.sin(t)), r * 0.075, "metal_dark", 10)
        return m
    m.cylinder((0, -h * 0.5, 0), (0, -h * 0.1, 0), r * 0.61, "metal_dark", seg if lod else 14)
    if lod == 0:
        fittings.brakes(m, r, h, 14)
    m.cylinder((0, h * (0.1 if lod == 0 else -0.1), 0), (0, h * 0.72, 0), r * 0.15, "rim", max(8, seg // 2))
    for k in range(spokes):
        t = 2 * math.pi * k / spokes + math.pi / 2
        c, s = math.cos(t), math.sin(t)
        for side in ((-1, 1) if lod == 0 else (0,)):
            o = side * r * 0.055
            m.beam((c * r * 0.10 - s * o * 0.6, h * 0.55, s * r * 0.10 + c * o * 0.6), (c * r * 0.62 - s * o * 1.8, h * 0.62, s * r * 0.62 + c * o * 1.8), r * (0.075 if lod == 0 else 0.2), "rim", h * 0.25)
    if lod == 0:
        rim = [(r * 0.655, h * 0.62), (r * 0.655, h * 0.93), (r * 0.60, h * 0.88), (r * 0.60, h * 0.62)]
        verts = [(p * math.cos(2 * math.pi * k / seg), y, p * math.sin(2 * math.pi * k / seg)) for k in range(seg) for p, y in rim]
        m.add(verts, [(k * 4 + i, k * 4 + (i + 1) % 4, (k + 1) % seg * 4 + (i + 1) % 4, (k + 1) % seg * 4 + i) for k in range(seg) for i in range(4)], "rim", True)
    return m


def place_wheels(asset, axles, track, radius, width, lod, dual_rear=False, spokes=5, disc=False):
    for i, x in enumerate(axles):
        for side, tag in ((1, "l"), (-1, "r")):
            name = f"wheel_{'f' if i == 0 else 'r' if i == len(axles) - 1 else 'm'}{tag}"
            w = width * (1.9 if dual_rear and i else 1)
            m = wheel(name, radius, w, lod, spokes, disc)
            y = side * (track / 2 - (w - width) / 2)
            if side < 0:
                m.verts = [(-a, -b, c) for a, b, c in m.verts]
            asset.parts.append(m)
            asset.pivots[name] = (x, y, radius)
            asset.sockets[name] = (x, y, radius)


def light_bar(m, x, y_half, z, lod):
    """Roof beacon: two alternating colours over a dark base."""
    m.box((x, 0, z + 0.02), (0.30, y_half * 2, 0.04), "trim", 0.01)
    n = 6 if lod == 0 else 2
    w = 2 * y_half / n
    for i in range(n):
        m.box((x, -y_half + w * (i + 0.5), z + 0.085), (0.24, w * 0.94, 0.09), "beacon_a" if i < n / 2 else "beacon_b", taper=(0.72, 0.96))


def badge(m, x, y, z, size, side):
    """Fictional agency mark: a plain eight-sided shield. Drawn as geometry so that no texture or real insignia is involved."""
    pts = [(0, 0.55), (0.42, 0.42), (0.46, 0.0), (0.30, -0.34), (0, -0.58), (-0.30, -0.34), (-0.46, 0.0), (-0.42, 0.42)]
    d = 0.006 * side
    v = [(x + a * size, y, z + b * size) for a, b in pts] + [(x + a * size, y + d, z + b * size) for a, b in pts]
    n = len(pts)
    m.add(v, [tuple(range(n))[::-1], tuple(range(n, 2 * n))] + [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)], "badge")


def coach(g, lod, m, x1=None, stripe=None, rear=True, seats=2, terminal=False):
    """Body of a car, a van or a cab on the skin of `coachwork.Coach`: panels, lamps, grille, shut lines and what is inside."""
    c = Coach(g, lod, x1=x1)
    P = g["profile"]
    stripe = stripe or (9, 9)
    lamp = g.get("lamps", (0.60, 0.82))
    grille = g.get("grille", (0.46, 0.72, 0.62))  # from, to, and how far across the front
    c.levels = sorted({0.0, 0.07, 0.16, 0.30, grille[0], lamp[0], grille[1], lamp[1], 0.93, 1.0} | {v for v in stripe if v < 1})
    if lod == 1 and stripe[0] < 1:  # the stripe costs two rows, so two others go
        c.levels = [v for v in c.levels if v in stripe or v not in (0.16, 0.93)]
    c.levels = [v for k, v in enumerate(c.levels) if k == 0 or v - c.levels[k - 1] > 0.018 or v in stripe]
    c.edges = [min(c.pillars) - 0.05, max(c.pillars) + 0.05] if c.pillars else []
    c.lines = {grille[2], 1.66, 3.34, 4.52}
    lo, hi = (min(c.pillars) - 0.05, max(c.pillars) + 0.05) if c.pillars else (9, 9)
    tail_lamp = g.get("tail_lamps", (0.60, 0.84))

    def role(u, v):
        if v < 0.07 or (v < 0.30 and (u < grille[2] + 0.14 if v > 0.16 else u < 1.5)):
            return "trim"
        if u < 1.66 and lamp[0] < v < lamp[1] and u > grille[2]:
            return "black"
        if u < grille[2] and grille[0] < v < grille[1]:
            return "trim"
        if rear and 3.34 < u < 4.52 and tail_lamp[0] < v < tail_lamp[1]:
            return "black" if lod < 2 else "tail"
        if u > 3.4 and v < 0.16:
            return "trim"
        if stripe[0] < v < stripe[1] and 1.6 < u < 3.4:
            return "stripe"
        if 2 < u < 3 and lo < mix(c.x_front, c.x_rear, u - 2) < hi:
            return "door_paint"
        return "paint"

    c.build(m, role)
    c.house(m)
    if lod == 2:
        c.patch(m, grille[2] + 0.1, 1.5, lamp[0] + 0.03, lamp[1] - 0.03, "head", n=(2, 1))
        return c
    n = 8 if lod == 0 else 4
    # Headlamps: dark housings with a light guide along the top and two round lenses.
    mid = (lamp[0] + lamp[1]) / 2
    c.patch(m, grille[2] + 0.04, 1.60, lamp[1] - 0.050, lamp[1] - 0.016, "head", 0.004, (n, 1))
    for u in (0.86, 1.18) if lod == 0 else (1.0,):
        a = c.skin(u, mid - 0.03)
        for s in (1, -1):
            m.cylinder((a[0] - 0.03, s * a[1], a[2]), (a[0] + 0.012, s * a[1], a[2]), 0.044, "head", 12 if lod == 0 else 8)
    if rear:
        c.patch(m, 3.38, 4.46, tail_lamp[1] - 0.075, tail_lamp[1] - 0.012, "tail", 0.005, (n, 1))
        c.patch(m, 3.38, 4.10, tail_lamp[0] + 0.02, tail_lamp[0] + 0.12, "tail", 0.005, (n, 1))
        a = c.skin(4.98, 0.50)
        m.box((a[0] - 0.012, 0, a[2]), (0.012, 0.50, 0.11), "white")
    a = c.skin(0.02, 0.36)
    m.box((a[0] + 0.012, 0, a[2]), (0.012, 0.50, 0.11), "white")
    if lod == 0:
        for k in range(3):  # bars of the grille
            v = mix(grille[0], grille[1], (k + 0.75) / 3.5)
            c.patch(m, 0, grille[2] - 0.03, v, v + 0.022, "rim", 0.007, (4, 1))
        on_side = lambda x, v0, v1: [(c.u_of(x), mix(v0, v1, k / 6)) for k in range(7)]
        for x in c.doors:
            c.line(m, on_side(x, 0.08, 1.0))
        if len(c.doors) > 1:
            far = [x for x in np.linspace(max(c.doors), min(c.doors), 9)]
            c.line(m, [(c.u_of(x), 0.085) for x in far if not c.arched(x)])
        for x in c.doors[:-1] if len(c.doors) > 1 else []:
            p = c.skin(c.u_of(min(x, 9) - 0.0), 0.80)
            for s in (1, -1):
                back = [d for d in c.doors if d < x]
                hx = (max(back) if back else x) + 0.17
                q = c.skin(c.u_of(hx), 0.79)
                m.box((hx, s * (q[1] + 0.012), q[2]), (0.19, 0.026, 0.030), "door_paint", 0.008)
        if g.get("bonnet", True):
            c.line(m, [(u, 0.80) for u in np.linspace(c.u_of(c.cowl + 0.04), 1.25, 8)], at=c.top)
            c.line(m, [(u, 0.965) for u in np.linspace(0.0, 1.45, 9)], at=c.skin)
        if rear and g.get("rear_window", True) and c.deck - c.tail > 0.35:
            c.line(m, [(u, 0.84) for u in np.linspace(c.u_of(c.deck - 0.03), 3.8, 6)], at=c.top)
        elif rear:
            c.line(m, [(4.999, v) for v in np.linspace(0.18, 1, 5)])
        q = c.top(c.u_of(c.cowl + 0.03), 0.5)
        for y0, y1 in ((0.05, 0.62), (-0.60, -0.02)):  # wipers at rest
            a, b = c.shell(0.02, 0.075), c.shell(0.55, 0.075)
            m.beam((a[0] + 0.012 - 0.10 * (y0 / 0.75) ** 2, y0, a[2] + 0.012), (a[0] + 0.012 - 0.10 * (y1 / 0.75) ** 2, y1, a[2] + 0.002), 0.012, "trim")
    # Mirrors on short feet at the corner of the side window.
    at = c.shell(c.u_glass(max(c.pillars) - 0.06) if c.pillars else 2.05, 0.10)
    big = g.get("mirrors", 1.0)
    for s in (1, -1):
        y = at[1] + 0.12 * big
        pebble(m, (at[0] + 0.03, s * y, at[2] + 0.075 * big), (0.13, 0.21 * big, 0.145 * big), "paint" if big == 1 else "trim", (8, 5) if lod == 0 else (6, 4))
        m.beam((at[0] + 0.02, s * (at[1] - 0.02), at[2] + 0.01), (at[0] + 0.03, s * y, at[2] + 0.04), 0.035, "trim")
        if lod == 0:
            m.box((at[0] - 0.040, s * y, at[2] + 0.075 * big), (0.008, 0.165 * big, 0.105 * big), "nickel")
    interior(m, c, lod, seats, terminal)
    return c


def car(spec, lod):
    """Car, SUV or van. See Specifications/vehicles.json for the parameters."""
    g = spec["geometry"]
    W, r, clear = g["width"], g["wheel_radius"], g["clearance"]
    body = Mesh("body")
    livery = dict(spec.get("livery", {}))
    if lod < 2:
        livery.setdefault("glass", "car_glass")
    livery.setdefault("seat", "cloth_slate")
    asset = Asset(spec["id"], lod, [body], livery=livery)
    c = coach({**g, "length": g["length"] + 0.03}, lod, body, stripe=g.get("stripe") if "stripe" in livery else None, seats=g.get("rows", 2), terminal="light_bar" in spec.get("equipment", []))
    nose, pillars, header, rear_header = c.nose, c.pillars, c.header, c.rear_header
    kit = spec.get("equipment", [])
    roof_x = (header + rear_header) / 2 + 0.12
    roof_z = c.roof(roof_x)
    if "light_bar" in kit:
        light_bar(body, roof_x, W * 0.30, roof_z - 0.004, lod)
        asset.sockets["beacon"] = (roof_x, 0, roof_z + 0.1)
    if "amber_bar" in kit:
        body.box((roof_x, 0, roof_z + 0.05), (0.18, W * 0.42, 0.10), "amber", 0.02)
    if "badge" in kit and lod < 2:
        x = (pillars[0] + pillars[1]) / 2 if len(pillars) > 2 else roof_x
        for s in (1, -1):
            p = c.skin(c.u_of(x), 0.58)
            badge(body, x, s * (p[1] + 0.003), p[2], 0.30, s)
    if "push_bar" in kit and lod < 2:
        for s in (1, -1):
            body.box((nose + 0.09, s * 0.30, clear + 0.32), (0.06, 0.06, 0.42), "metal_dark", 0.01)
            body.beam((nose - 0.05, s * 0.30, clear + 0.18), (nose + 0.09, s * 0.30, clear + 0.18), 0.05, "metal_dark")
        for z in (0.22, 0.48):
            body.cylinder((nose + 0.10, -0.45, clear + z), (nose + 0.10, 0.45, clear + z), 0.026, "metal_dark", 8)
    if "roof_rack" in kit and lod < 2:
        for s in (1, -1):
            body.cylinder((rear_header, s * W * 0.33, roof_z + 0.062), (header - 0.15, s * W * 0.33, roof_z + 0.062), 0.016, "metal", 6)
            for x in (rear_header + 0.05, header - 0.2):
                body.box((x, s * W * 0.33, roof_z + 0.022), (0.09, 0.03, 0.075), "trim")
    if "antenna" in kit and lod == 0:
        body.cylinder((rear_header + 0.2, 0.2, roof_z - 0.02), (rear_header + 0.1, 0.2, roof_z + 0.55), 0.006, "trim", 6)
    if lod == 0 and body.triangles() < 7800:  # the fullest ones spend their share on what is seen from the pavement
        fittings.underside(body, c.axles, W / 2 - g["wheel_width"], r, clear, c.tail)
    if c.bed and lod < 2:  # rails, ribs of the floor and the tailgate of a load bed
        x0, x1, z = c.x_rear, c.bed[1], c.belt(c.x_rear)
        for s in (1, -1):
            body.box(((x0 + x1) / 2, s * (c.half(x0) * 0.93 - 0.02), z + 0.012), (x1 - x0, 0.09, 0.035), "trim")
            if lod == 0:
                for i in range(3):
                    body.box((lerp(x0, x1, (i + 0.5) / 3), s * c.half(x0) * 0.86, z - 0.09), (0.05, 0.02, 0.05), "metal")
        for i in range(6 if lod == 0 else 0):
            body.box(((x0 + x1) / 2, (i - 2.5) * 0.24, z - 0.512), (x1 - x0 - 0.06, 0.07, 0.016), "metal_dark")
        if lod == 0:
            body.box((c.tail + 0.02, 0, z - 0.16), (0.03, 0.24, 0.05), "trim")
            body.box((c.tail - 0.01, 0, clear + 0.17), (0.12, W * 0.74, 0.12), "metal", 0.02)
    place_wheels(asset, c.axles, W - 0.02 - g["wheel_width"], r, g["wheel_width"], lod, spokes=g.get("spokes", 5))
    asset.sockets["driver"] = (c.cowl - 0.95, 0.36, clear + 0.35)
    return asset


def lerp(a, b, t):
    return a + (b - a) * t


def clamp(v):
    return max(0.0, min(1.0, v))


def windscreen(m, x_rear, x_front, z0, z1, taper, shift, width, low, high):
    """Glass laid on the sloping front of a tapered box; `low` and `high` are fractions of the box height."""
    c, h = (x_rear + x_front) / 2, (x_front - x_rear) / 2
    at = lambda t: (c + h * (1 + (taper - 1) * t) + shift * t, z0 + (z1 - z0) * t)
    rings = []
    for t, w in ((low, width), (high, width * 0.94)):
        x, z = at(t)
        rings.append([(x + 0.012, w / 2, z), (x - 0.05, w / 2, z), (x - 0.05, -w / 2, z), (x + 0.012, -w / 2, z)])
    m.loft(rings, "glass", smooth=False)


def cab(m, x0, x1, width, z0, height, lod, sloped=0.25, axle=None, crew=False, radius=0.5):
    """Forward-control truck cab between x0 (rear) and x1 (front): an upright front, a deep windscreen and doors behind the arch."""
    ln, top = x1 - x0, z0 + height
    s = 0.10 + 0.25 * sloped
    g = {"length": ln, "width": width, "height": top, "clearance": z0, "wheel_radius": radius, "wheel_width": 0.32, "at": [axle] if axle is not None else [], "corner": (0.24, 0.06), "bow": (0.10, 0.01), "rake": (0.45, 0.10),
         "tumblehome": 0.90, "rear_window": False, "bonnet": False, "mirrors": 1.5, "lamps": (0.36, 0.56), "grille": (0.40, 0.80, 0.56), "screen_bow": 0.08,
         "profile": {"top": [[0, 0.56], [0.02, 0.575], [0.03, 0.58], [s, 0.965], [s + 0.12, 1.0], [0.96, 0.995], [1, 0.98]], "belt": [[0, 0.55], [0.1, 0.565], [1, 0.565]], "plan": [[0, 0.93], [0.06, 0.97], [0.25, 1.0], [1, 1.0]],
                     "glass": [0.03 if ln > 2 else 0.05, s, 0.965, 0.995], "pillars": [0.20, 0.50, 0.56, 0.90] if crew else [0.24, 0.82], "doors": [0.13, 0.53, 0.94] if crew else [0.13, 0.90]}}
    c = coach(g, lod, m, x1=x1, rear=False, seats=2 if crew else 1)
    m.box((x1 + 0.03, 0, z0 + 0.05), (0.16, width * 0.98, 0.24), "metal", 0.03 if lod == 0 else 0)
    if lod == 0:
        for side in (1, -1):  # steps under the doors and long handles beside them
            m.box((x0 + ln * 0.62, side * (width / 2 - 0.10), z0 - 0.06), (ln * 0.24, 0.20, 0.03), "metal")
            m.cylinder((x0 + ln * 0.48, side * (width / 2 + 0.03), z0 + height * 0.18), (x0 + ln * 0.48, side * (width / 2 + 0.03), z0 + height * 0.46), 0.014, "metal", 6)
    return c


#: front of a van on which a separate body is built; lengths are fractions of 2.65 m
CUTAWAY = {"length": 2.65, "clearance": 0.30, "wheel_width": 0.26, "tumblehome": 0.88, "rear_window": False, "corner": (0.32, 0.05), "bow": (0.12, 0.01), "rake": (1.0, 0.1), "mirrors": 1.35, "grille": (0.44, 0.76, 0.60), "lamps": (0.56, 0.80),
           "profile": {"top": [[0, 0.42], [0.05, 0.50], [0.15, 0.545], [0.32, 0.585], [0.35, 0.605], [0.62, 0.965], [0.76, 1.0], [1, 1.0]], "belt": [[0, 0.41], [0.05, 0.49], [0.15, 0.53], [0.35, 0.575], [1, 0.59]],
                       "plan": [[0, 0.80], [0.06, 0.92], [0.16, 0.98], [0.3, 1.0], [1, 1.0]], "glass": [0.325, 0.62, 0.97, 0.995], "pillars": [0.50, 0.90], "doors": [0.43, 0.955]}}


def cab_livery(spec, lod):
    livery = dict(spec.get("livery", {}))
    if lod < 2:
        livery.setdefault("glass", "car_glass")
    livery.setdefault("seat", "cloth_slate")
    return livery


def locker(m, x, y, z, w, h, side, lod, role="metal"):
    """Door of a compartment with a frame, a shut line and a recessed handle."""
    m.box((x, side * (y + 0.004), z), (w, 0.014, h), role, 0.0)
    if lod == 0:
        for dx in (-1, 1):
            m.box((x + dx * w / 2, side * (y + 0.010), z), (0.022, 0.014, h + 0.022), "metal")
        for dz in (-1, 1):
            m.box((x, side * (y + 0.010), z + dz * h / 2), (w, 0.014, 0.022), "metal")
        m.box((x - w * 0.36, side * (y + 0.014), z), (0.07, 0.014, 0.12), "trim")


def chassis(m, x0, x1, z, width):
    for s in (1, -1):
        m.box(((x0 + x1) / 2, s * width * 0.2, z), (x1 - x0, 0.12, 0.2), "metal_dark")
    m.box(((x0 + x1) / 2, 0, z + 0.02), ((x1 - x0) * 0.9, width * 0.62, 0.10), "metal_dark")


def fenders(m, axles, radius, width, z_top):
    for x in axles:
        for s in (1, -1):
            m.box((x, s * (width / 2 - 0.17), z_top), (radius * 2.3, 0.34, 0.05), "trim")


def rear_lamps(m, x, width, z):
    for s in (1, -1):
        m.box((x, s * width * 0.43, z), (0.05, 0.14, 0.26), "tail")


def armour(m, x0, x1, W, H, base, mid, lo):
    """Doors on strong hinges, framed windows, bolted plates, lamp guards, grille, winch, steps and mirrors of an armoured vehicle."""
    L, zt = x1 - x0, H - 0.30
    side = lambda z: W / 2 * (0.97 if z > mid + 0.3 else 1.0) * (1 - 0.215 * clamp((z - mid - 0.35) / (H - mid - 0.35)))  # the walls lean in above the waist
    for s in (1, -1):
        y = lambda z, out=0.012, s=s: s * (side(z) + out)
        for xa, xb in ((x1 - 2.52, x1 - 1.66), (x0 + L * 0.20, x0 + L * 0.20 + 0.82)):  # doors: edge, hinges, handle, step
            for x in (xa, xb):
                m.beam((x, y(lo + 0.30), lo + 0.30), (x, y(mid + 0.35), mid + 0.35), 0.022, "trim")
                m.beam((x, y(mid + 0.35), mid + 0.35), (x, y(zt), zt), 0.022, "trim")
            m.beam((xa, y(zt), zt), (xb, y(zt), zt), 0.022, "trim")
            m.beam((xa, y(lo + 0.30), lo + 0.30), (xb, y(lo + 0.30), lo + 0.30), 0.022, "trim")
            for z in (mid + 0.06, mid + 0.52, zt - 0.14):
                m.cylinder((xb + 0.02, y(z, 0.03), z - 0.07), (xb + 0.02, y(z, 0.03), z + 0.07), 0.028, "metal_dark", 8)
                m.box((xb - 0.06, y(z, 0.018), z), (0.15, 0.03, 0.06), "metal_dark")
            m.beam((xa + 0.10, y(mid + 0.20, 0.045), mid + 0.20), (xa + 0.30, y(mid + 0.20, 0.045), mid + 0.20), 0.028, "metal")
            m.box(((xa + xb) / 2, s * (W / 2 + 0.06), base - 0.16), (0.62, 0.20, 0.035), "metal_dark")
            for dx in (-0.26, 0.26):
                m.beam(((xa + xb) / 2 + dx, s * (W / 2 - 0.06), base + 0.02), ((xa + xb) / 2 + dx, s * (W / 2 + 0.06), base - 0.15), 0.03, "metal_dark")
        zw = mid + 0.35 + (H - mid - 0.35) * 0.55
        for i in range(3):  # frames and bolts round the small windows
            x = x1 - 2.75 - i * 0.85
            for dx in (-0.26, 0.26):
                m.box((x + dx, y(zw, 0.012), zw), (0.05, 0.035, 0.36), "metal_dark")
            for dz in (-0.16, 0.16):
                m.box((x, y(zw + dz, 0.012), zw + dz), (0.56, 0.035, 0.05), "metal_dark")
        for i in range(9):  # bolts along the waist
            x = lerp(x0 + 0.3, x1 - 0.5, i / 8)
            m.cylinder((x, s * W * 0.494, mid + 0.30), (x, s * (W * 0.494 + 0.012), mid + 0.30), 0.016, "metal", 6)
        for k in (-1, 0, 1):  # guards before the lamps
            m.cylinder((x1 + 0.05, s * W * 0.27 + k * 0.09, mid - 0.10), (x1 + 0.05, s * W * 0.27 + k * 0.09, mid + 0.14), 0.010, "metal_dark", 6)
        m.beam((x1 - 1.50, s * W * 0.44, H * 0.74), (x1 - 1.38, s * (W / 2 + 0.14), H * 0.80), 0.03, "metal_dark")
        m.box((x1 - 1.38, s * (W / 2 + 0.17), H * 0.82), (0.07, 0.22, 0.34), "trim", 0.02)
        m.cylinder((x1 + 0.10, s * W * 0.36, base - 0.02), (x1 + 0.20, s * W * 0.36, base - 0.02), 0.05, "metal", 8)  # towing eyes
        m.beam((x0 - 0.02, s * 0.52, mid + 0.1), (x0 - 0.02, s * 0.52, H - 0.35), 0.022, "trim")  # the two doors at the back
        for z in (mid + 0.25, H - 0.55):
            m.box((x0 - 0.03, s * 0.55, z), (0.05, 0.16, 0.07), "metal_dark")
        m.beam((x0 - 0.06, s * 0.10, mid + 0.35), (x0 - 0.06, s * 0.10, mid + 0.75), 0.026, "metal")
    m.beam((x0 - 0.012, 0, mid + 0.1), (x0 - 0.012, 0, H - 0.35), 0.022, "trim")
    m.box((x0 - 0.14, 0, base - 0.14), (0.26, W * 0.62, 0.045), "metal_dark")
    for k in range(6):  # grille over the radiator
        m.box((x1 - 0.005 - 0.006 * k, 0, mid - 0.02 + k * 0.055), (0.05, W * 0.30, 0.022), "trim")
    m.cylinder((x1 + 0.16, -0.22, base + 0.03), (x1 + 0.16, 0.22, base + 0.03), 0.065, "metal", 12)  # winch
    m.cylinder((x0 + L * 0.36, 0, H + 0.07), (x0 + L * 0.36, 0, H + 0.11), 0.30, "metal_dark", 18)  # hatch
    m.cylinder((x0 + 0.35, W * 0.26, H), (x0 + 0.28, W * 0.26, H + 0.72), 0.010, "trim", 5)


def saloon(m, x0, x1, W, z, sill, head, H, pillars, lod, paint="paint", roof="roof_paint"):
    """A long body with real windows: closed below the sill, panes between posts, a rounded roof. Returns half its inner width."""
    h, r = W / 2, 0.16
    def ring(zz, tuck=0.0, end=0.0):
        side = [x0 + 0.02] + [p for p in pillars] + [x1 - r - 0.10]
        half = [(x, -h + tuck, zz) for x in side] + [(x1 - 0.02 - end, -h * 0.72, zz), (x1 - end, 0, zz), (x1 - 0.02 - end, h * 0.72, zz)]
        return half + [(x, h - tuck, zz) for x in side[::-1]]
    low, mid, top = ring(z), ring(sill, 0.0), ring(head, 0.045, 0.16)
    n = len(low)
    m.loft([ring(z, 0.05), ring(z + 0.10), mid], paint, smooth=False, caps=(True, lod == 2))
    upper = [top, [(x, y * 0.985, head + (H - head) * 0.55) for x, y, _ in top], [(x0 + 0.02 + (x - x0) * 0.985, y * 0.90, H) for x, y, _ in top]]
    m.loft(upper, roof, smooth=False)
    for i in range(n):
        j = (i + 1) % n
        back = i == n - 1
        m.add([mid[i], mid[j], top[j], top[i]], [(0, 1, 2, 3)], "glass" if not back else paint)
        if lod < 2 or back:
            m.beam(mid[i], top[i], 0.07 if back or lod < 2 else 0.10, "trim" if not back else paint, 0.05)
    if lod < 2:  # linings below the windows and under the roof, and the floor
        m.add([(x * 0.998, y * 0.975, zz) for q in (low, mid) for x, y, zz in q], [(i, n + i, n + (i + 1) % n, (i + 1) % n) for i in range(n)], "cabin")
        m.add([mid[-1], mid[0], top[0], top[-1]], [(3, 2, 1, 0)], "cabin")
        m.box(((x0 + x1) / 2, 0, z + 0.14), (x1 - x0 - 0.2, W * 0.95, 0.04), "deck")
        m.box(((x0 + x1) / 2 - 0.1, 0, head + 0.01), (x1 - x0 - 0.6, W * 0.90, 0.03), "white")
    return h


def heavy(spec, lod):
    """Trucks, buses and armoured vehicles, chosen by `spec['body']`."""
    g = spec["geometry"]
    L, W, H, r = g["length"], g["width"], g["height"], g["wheel_radius"]
    x0, x1 = -L / 2, L / 2
    axles = [x1 - f * L for f in g["axles"]]
    m = Mesh("body")
    a = Asset(spec["id"], lod, [m], livery=cab_livery(spec, lod))
    bev = (0.05, 0.0, 0.0)[lod]
    base = r * 1.05
    kind = spec["body"]
    dual = kind not in ("armoured",)

    if kind == "cargo":  # a box body on a van's front: corner posts, ribs, a roller door, a tail lift and guards along the sides
        cx = x1 - 2.15
        chassis(m, x0 + 0.1, x1 - 0.3, base - 0.06, W)
        c = coach({**CUTAWAY, "width": W * 0.93, "height": 2.42, "wheel_radius": r, "at": [axles[0]]}, lod, m, x1=x1, rear=False, seats=1)
        z, mod = base + 0.14, cx - 0.06 - x0
        top, mid = H - z, x0 + (cx - 0.06 - x0) / 2
        m.box((mid, 0, z + top / 2), (mod, W, top), "paint", bev)
        m.box((mid, 0, z + top * 0.20), (mod + 0.012, W + 0.012, 0.20), "stripe")
        m.box((cx - 0.02, 0, H - 0.22), (0.34, W * 0.90, 0.40), "paint", bev, taper=(0.5, 0.96), shift=-0.08)  # wind deflector over the cab
        m.box((x0 - 0.004, 0, z + top * 0.47), (0.03, W * 0.84, top * 0.84), "metal")
        for s in (1, -1):
            if lod < 2:
                for x in (x0 + 0.03, x0 + mod - 0.03):
                    m.box((x, s * (W / 2 - 0.02), z + top / 2), (0.09, 0.07, top - 0.04), "metal", 0.02 if lod == 0 else 0)
                for dz in (0.03, top - 0.03):
                    m.box((mid, s * (W / 2 - 0.02), z + dz), (mod, 0.07, 0.07), "metal")
                for dz in (0.10, 0.32):  # guards between the axles
                    m.box(((axles[0] + axles[-1]) / 2 - 0.1, s * (W / 2 - 0.05), base - 0.34 + dz), (axles[0] - axles[-1] - 2.6 * r, 0.03, 0.09), "metal_dark")
            if lod == 0:
                for i in range(7):
                    m.box((x0 + mod * (i + 1) / 8, s * (W / 2 + 0.006), z + top * 0.62), (0.035, 0.016, top * 0.62), "paint")
                for i in range(3):
                    m.box((lerp(x0 + 0.4, cx - 0.5, i / 2), s * (W / 2 + 0.004), z + 0.04), (0.10, 0.02, 0.045), "amber")
                m.cylinder((x0 - 0.05, s * W * 0.45, z + 0.3), (x0 - 0.05, s * W * 0.45, z + 1.3), 0.016, "metal", 6)
        if lod == 0:
            for i in range(9):  # slats of the door, its bar and its hinges
                m.box((x0 - 0.022, 0, z + top * (0.10 + 0.085 * i)), (0.012, W * 0.82, 0.014), "metal_dark")
            m.box((x0 - 0.03, 0, z + top * 0.14), (0.03, 0.34, 0.05), "trim")
            for s in (1, -1):
                m.beam((x0 + 0.15, s * W * 0.34, base - 0.16), (x0 - 0.10, s * W * 0.34, base - 0.28), 0.06, "metal_dark")
        m.box((x0 - 0.12, 0, base - 0.24), (0.10, W * 0.86, 0.16), "metal_dark")
        for s in (1, -1):
            m.box((x0 - 0.13, s * W * 0.37, base - 0.22), (0.10, 0.20, 0.13), "tail")
        fenders(m, axles[1:], r, W - 0.10, r * 2.06)
        a.sockets["load"] = (x0 + mod / 2, 0, z)
    elif kind in ("ambulance", "command"):
        cx = x1 - 2.15
        chassis(m, x0 + 0.1, x1 - 0.3, base - 0.08, W)
        # Front of a van, then the patient module.
        c = coach({**CUTAWAY, "width": W * 0.93, "height": H * 0.84, "wheel_radius": r, "at": [axles[0]]}, lod, m, x1=x1, rear=False, seats=1)
        mod = cx - x0
        z = base + 0.12
        top = H - z
        m.box((x0 + mod / 2, 0, z + top / 2), (mod, W, top), "paint", bev)
        m.box((x0 + mod / 2, 0, z + top * 0.36), (mod + 0.012, W + 0.012, 0.30), "stripe")
        for s in (1, -1):
            m.box((x0 + mod * 0.62, s * (W / 2 - 0.018), z + top * 0.72), (0.70, 0.05, 0.40), "glass")
            for i in range(3 if lod == 0 else 1):
                m.box((x0 + 0.3 + i * (mod - 0.6) / 2, s * (W / 2), H - 0.18), (0.24, 0.05, 0.12), "beacon_a" if i % 2 else "beacon_b")
            m.box((x0 + 0.002, s * W * 0.22, z + top * 0.70), (0.03, W * 0.26, 0.42), "glass")
        if lod == 0:
            m.beam((x0 - 0.004, 0, z + 0.05), (x0 - 0.004, 0, H - 0.25), 0.014, "trim")
            for s in (1, -1):  # corner posts, lockers, side door, rear steps and rails
                for x in (x0 + 0.02, x0 + mod - 0.02):
                    m.box((x, s * (W / 2 - 0.02), z + top / 2), (0.07, 0.07, top - 0.06), "metal", 0.02)
                m.box((x0 + mod / 2, s * (W / 2 - 0.02), z + 0.03), (mod, 0.07, 0.09), "metal", 0.02)
                m.box((x0 + mod / 2, s * (W / 2 - 0.03), H - 0.03), (mod, 0.08, 0.06), "metal", 0.02)
                locker(m, x0 + 0.42, W / 2, z + top * 0.17, 0.56, 0.42, s, lod, "paint")
                locker(m, x0 + mod - 0.40, W / 2, z + top * 0.48, 0.50, top * 0.80, s, lod, "paint")
                m.cylinder((x0 - 0.03, s * 0.12, z + 0.45), (x0 - 0.03, s * 0.12, z + 1.0), 0.012, "metal", 6)
                m.box((x0 + 0.002, s * W * 0.235, z + top * 0.44), (0.012, W * 0.44, 0.30), "stripe")
                m.box((x0 - 0.01, s * W * 0.36, H - 0.18), (0.05, 0.24, 0.12), "beacon_a" if s > 0 else "beacon_b")
            m.box((x0 - 0.02, 0, base - 0.12), (0.14, W * 0.86, 0.04), "metal")
        light_bar(m, x1 - 1.95, W * 0.33, c.roof(x1 - 1.95) - 0.004, lod)
        if kind == "command":  # a mast, a dish and a rolled awning over the side where people meet
            m.box((x0 + mod * 0.5, -W / 2 - 0.07, H - 0.36), (mod * 0.8, 0.14, 0.14), "stripe", bev)
            m.cylinder((x0 + 0.3, 0.7, H + 0.08), (x0 + mod - 0.3, 0.7, H + 0.08), 0.06, "metal", (12, 8, 5)[lod])
            m.cylinder((x0 + 1.35, -0.2, H + 0.12), (x0 + 1.4, -0.2, H + 0.2), 0.42, "white", (24, 12, 8)[lod])
            m.box((x0 + 1.35, -0.2, H + 0.05), (0.4, 0.4, 0.12), "metal_dark")
        elif lod < 2:  # star of eight bars: an original emblem, not a protected medical sign
            for s in (1, -1):
                for k in range(4):
                    t = math.pi * k / 4
                    cxx, zz = x0 + mod * 0.24, z + top * 0.70
                    m.beam((cxx - 0.24 * math.cos(t), s * (W / 2 + 0.008 + 0.001 * k), zz - 0.24 * math.sin(t)), (cxx + 0.24 * math.cos(t), s * (W / 2 + 0.008 + 0.001 * k), zz + 0.24 * math.sin(t)), 0.012, "stripe", 0.08)
        rear_lamps(m, x0 - 0.01, W, z + 0.30)
    elif kind in ("fire_engine", "rescue"):
        cab_len = 2.75
        chassis(m, x0 + 0.1, x1 - 0.4, base - 0.1, W)
        c = cab(m, x1 - cab_len, x1, W, base - 0.12, H - base - 0.22, lod, 0.10, axle=axles[0], crew=True, radius=r)
        bx = x1 - cab_len - 0.12
        ln = bx - x0
        m.box((x0 + ln / 2, 0, base + 0.02 + (H - base) * 0.40), (ln, W, (H - base) * 0.80), "paint", bev)
        m.box((x0 + ln / 2, 0, base + 0.28), (ln + 0.01, W + 0.012, 0.22), "stripe")
        shutters = 3
        for s in (1, -1):
            for i in range(shutters):
                w = ln / shutters
                px = x0 + w * (i + 0.5)
                m.box((px, s * (W / 2 - 0.01), base + (H - base) * 0.50), (w * 0.86, 0.05, (H - base) * 0.44), "metal")
                if lod == 0:
                    for k in range(7):
                        zz = base + (H - base) * (0.30 + 0.06 * k)
                        m.box((px, s * (W / 2 + 0.018), zz), (w * 0.86, 0.012, 0.012), "metal_dark")
        if kind == "rescue":  # a folded loading crane behind the cab, a lighting mast and crates on the roof
            m.cylinder((bx - 0.35, 0, H - 0.5), (bx - 0.35, 0, H + 0.25), 0.2, "works_yellow", (16, 10, 6)[lod])
            m.beam((bx - 0.35, 0, H + 0.2), (x0 + 1.0, 0.25, H + 0.12), 0.22, "works_yellow")
            m.beam((x0 + 1.0, 0.25, H + 0.12), (bx - 0.9, -0.15, H + 0.34), 0.15, "works_yellow")
            m.box((x0 + 0.55, 0, H - 0.1), (0.7, W * 0.7, 0.4), "metal", bev)
            for s in (1, -1):
                m.box((x0 + 0.2, s * 0.8, H + 0.2), (0.12, 0.3, 0.2), "head")
        else:  # a ladder on its rack
            top = base + 0.02 + (H - base) * 0.80
            za, zb = top + 0.30, max(top + 0.36, c.roof(x1 - cab_len + 0.3) + 0.16)
            xa, xb = x0 + 0.1, bx + 1.2
            if lod < 2:
                for s in (1, -1):
                    m.beam((xa, s * 0.28, za), (xb, s * 0.28, zb), 0.045, "metal", 0.09)
                    for t in (0.12, 0.62):
                        m.box((lerp(xa, xb, t), s * 0.28, (top + lerp(za, zb, t)) / 2), (0.06, 0.05, lerp(za, zb, t) - top), "metal_dark")
                n = 14 if lod == 0 else 5
                for t in ((i + 0.5) / n for i in range(n)):
                    m.beam((lerp(xa, xb, t), -0.28, lerp(za, zb, t)), (lerp(xa, xb, t), 0.28, lerp(za, zb, t)), 0.035, "metal")
            else:
                m.beam((xa, 0, za), (xb, 0, zb), 0.6, "metal", 0.07)
        if lod < 2:
            m.cylinder((x0 + 0.1, 0, base + 0.75), (x0 - 0.16, 0, base + 0.75), 0.36, "metal_dark", (20, 10, 6)[lod])
        light_bar(m, x1 - 0.95, W * 0.42, c.roof(x1 - 0.95) - 0.004, lod)
        rear_lamps(m, x0 - 0.01, W, base + 0.35)
        fenders(m, axles[1:], r, W, r * 2.12)
        if lod == 0:
            zs, hs = base + (H - base) * 0.50, (H - base) * 0.44
            for s in (1, -1):
                for i in range(shutters):  # frames and lift bars of the shutters
                    w, px = ln / shutters, x0 + ln / shutters * (i + 0.5)
                    for dx in (-1, 1):
                        m.box((px + dx * w * 0.445, s * (W / 2 + 0.012), zs), (0.03, 0.03, hs + 0.05), "rim")
                    m.box((px, s * (W / 2 + 0.024), zs - hs * 0.44), (w * 0.60, 0.03, 0.045), "rim")
                m.cylinder((x0 + 0.05, s * (W / 2 + 0.02), base + (H - base) * 0.79), (bx - 0.05, s * (W / 2 + 0.02), base + (H - base) * 0.79), 0.016, "rim", 6)
                m.cylinder((x0 - 0.04, s * W * 0.44, base + 0.5), (x0 - 0.04, s * W * 0.44, base + 1.5), 0.016, "rim", 6)
                m.box((x1 - cab_len * 0.5, s * (W / 2 + 0.004), base + 0.34), (cab_len * 0.55, 0.010, 0.16), "stripe")
                for i in range(2):
                    m.box((x0 + 0.5 + i * (ln - 1.0), s * (W / 2 + 0.01), base + (H - base) * 0.86 - 0.14), (0.24, 0.04, 0.10), "beacon_a" if s > 0 else "beacon_b")
            if kind == "fire_engine":  # pump panel between cab and body: gauges, outlets and valves
                for s in (1, -1):
                    m.box((bx + 0.05, s * (W / 2 - 0.06), base + 0.62), (0.22, 0.10, 1.10), "metal")
                    for k in range(3):
                        m.cylinder((bx + 0.05, s * (W / 2 - 0.02), base + 0.95 - 0.26 * k), (bx + 0.05, s * (W / 2 + 0.04), base + 0.95 - 0.26 * k), (0.07, 0.07, 0.055)[k], ("white", "white", "metal_dark")[k], 10)
        a.sockets["hose"] = (x0 - 0.2, 0, base + 0.75)
    elif kind == "support":  # a tall box that people can stand and work in, with a flat front and steps at the door
        z, nose = base - 0.02, 1.85
        chassis(m, x0 + 0.1, x1 - 0.3, base - 0.10, W)
        m.box((x0 + (L - nose) / 2, 0, (z + H) / 2), (L - nose, W, H - z), "paint", bev)
        c = cab(m, x1 - nose + 0.06, x1, W * 0.97, z - 0.08, H - z - 0.24, lod, 0.16, axle=axles[0], crew=False, radius=r)
        m.box((x0 + (L - nose) / 2, 0, z + 0.62), (L - nose + 0.012, W + 0.012, 0.16), "stripe")
        for s in (1, -1):
            for i in range(2):
                m.box((x0 + (L - nose) * (0.34 + 0.34 * i), s * (W / 2 - 0.018), z + (H - z) * 0.66), (0.62, 0.05, 0.36), "glass")
            for i in range(3 if lod == 0 else 1):
                m.box((x0 + 0.35 + i * (L - nose - 0.7) / 2, s * W / 2, H - 0.16), (0.24, 0.05, 0.10), "beacon_a" if i % 2 else "beacon_b")
            if lod < 2:
                badge(m, x0 + (L - nose) * 0.12, s * (W / 2 + 0.002), z + (H - z) * 0.60, 0.36, s)
        if lod == 0:  # window frames, corner posts, lockers, the crew's door with its step and rail, hinges of the doors at the back
            ln = L - nose
            for s in (1, -1):
                for x in (x0 + 0.02, x0 + ln - 0.02):
                    m.box((x, s * (W / 2 - 0.02), (z + H) / 2), (0.07, 0.07, H - z - 0.08), "metal_dark", 0.02)
                for i in range(2):
                    x, zz = x0 + ln * (0.34 + 0.34 * i), z + (H - z) * 0.66
                    for dx in (-0.33, 0.33):
                        m.box((x + dx, s * (W / 2 + 0.008), zz), (0.04, 0.03, 0.44), "trim")
                    for dz in (-0.20, 0.20):
                        m.box((x, s * (W / 2 + 0.008), zz + dz), (0.70, 0.03, 0.04), "trim")
                for x in (x0 + ln * 0.12, x0 + ln * 0.60):
                    locker(m, x, W / 2, z + 0.30, 0.70, 0.40, s, lod, "paint")
                m.cylinder((x0 + 0.25, s * (W / 2 - 0.10), H + 0.07), (x0 + ln - 0.2, s * (W / 2 - 0.10), H + 0.07), 0.018, "metal", 6)
                m.cylinder((x0 - 0.03, s * 0.10, z + 0.55), (x0 - 0.03, s * 0.10, z + 1.15), 0.013, "metal", 6)
                for zz in (z + 0.35, z + 1.0, H - 0.45):
                    m.box((x0 - 0.006, s * W * 0.215, zz), (0.03, 0.10, 0.05), "metal")
            door = x0 + ln - 0.55
            locker(m, door, W / 2, z + (H - z) * 0.46, 0.74, (H - z) * 0.80, -1, lod, "paint")
            m.box((door, -W / 2 - 0.10, base - 0.24), (0.66, 0.24, 0.035), "metal")
            m.cylinder((door - 0.46, -W / 2 - 0.05, z + 0.5), (door - 0.46, -W / 2 - 0.05, z + 1.3), 0.014, "metal", 6)
            m.beam((x0 - 0.02, 0, z + 0.12), (x0 - 0.02, 0, z + (H - z) * 0.82), 0.014, "trim")
        m.box((x0 - 0.10, 0, base - 0.22), (0.24, W * 0.70, 0.06), "metal")
        m.box((x0 + 0.002, 0, z + (H - z) * 0.44), (0.03, W * 0.42, (H - z) * 0.78), "roof_paint")
        m.box((x1 - 0.02, 0, base - 0.06), (0.18, W * 0.94, 0.20), "metal_dark", bev)
        m.box((x0 + 1.6, 0.35, H + 0.06), (0.9, 0.7, 0.12), "metal")
        m.cylinder((x0 + 0.5, -0.6, H), (x0 + 0.5, -0.6, H + 0.55), 0.03, "metal_dark", (10, 7, 5)[lod])
        m.cylinder((x0 + 0.5, -0.6, H + 0.55), (x0 + 0.5, -0.6, H + 0.68), 0.09, "white", (14, 9, 6)[lod])
        light_bar(m, x1 - nose - 0.35, W * 0.33, H, lod)
        rear_lamps(m, x0 - 0.01, W, z + 0.36)
    elif kind == "armoured":
        def ring(x, hw, zlo, zmid, zhi, top):
            pts = [(hw * 0.62, zlo), (hw, zmid), (hw * 0.97, zmid + 0.35), (hw * top, zhi)]
            return [(x, y, z) for y, z in pts] + [(x, -y, z) for y, z in pts[::-1]]
        lo, mid = base - 0.12, base + 0.30
        rings = [ring(x0, W * 0.47, lo + 0.2, mid, H - 0.12, 0.74), ring(x0 + 0.12, W / 2, lo, mid, H, 0.76), ring(x1 - 2.35, W / 2, lo, mid, H, 0.76), ring(x1 - 1.55, W / 2, lo, mid, H * 0.72, 0.80), ring(x1 - 0.25, W * 0.46, lo, mid, H * 0.63, 0.80), ring(x1, W * 0.40, lo + 0.18, mid - 0.03, H * 0.52, 0.86)]
        m.loft(rings, "paint", smooth=False)
        slope = (H - H * 0.72) / 0.80
        for s in (1, -1):
            c = (x1 - 1.93, s * W * 0.19, H - slope * 0.42 + 0.02)
            m.beam((c[0] - 0.27, c[1], c[2] + 0.27 * slope), (c[0] + 0.27, c[1], c[2] - 0.27 * slope), W * 0.30, "glass", 0.05)
            for i in range(3):
                m.box((x1 - 2.75 - i * 0.85, s * W * 0.434, mid + 0.35 + (H - mid - 0.35) * 0.55), (0.46, 0.05, 0.26), "glass")
            m.box((x1 - 0.03, s * W * 0.27, mid + 0.02), (0.08, 0.24, 0.16), "head")
            m.box((x0 + L * 0.42, s * (W / 2 - 0.02), base + 0.02), (L * 0.30, 0.14, 0.08), "metal_dark")
        if lod == 0:
            armour(m, x0, x1, W, H, base, mid, lo)
        m.box((x1 + 0.05, 0, base + 0.02), (0.16, W * 0.84, 0.26), "metal_dark", bev)
        m.box((x0 + L * 0.36, 0, H + 0.03), (0.90, 0.80, 0.08), "metal_dark", bev)
        light_bar(m, x1 - 2.62, W * 0.28, H, lod)
        if lod < 2:
            for s in (1, -1):
                badge(m, x0 + L * 0.28, s * (W / 2 - 0.005), base + 0.45, 0.34, s)
        if g.get("ladder"):  # a raised ladder over the roof and running boards along both sides
            for y in (0.34, -0.34):
                m.beam((x0 + 0.5, y, H + 0.14), (x1 - 1.9, y, H + 0.34), 0.06, "metal")
            for i in range((9, 5, 3)[lod]):
                f = (i + 0.5) / (9, 5, 3)[lod]
                m.beam((x0 + 0.5 + f * (L - 2.4), -0.34, H + 0.14 + 0.20 * f), (x0 + 0.5 + f * (L - 2.4), 0.34, H + 0.14 + 0.20 * f), 0.035, "metal")
            for s in (1, -1):
                m.box((x0 + L * 0.50, s * (W / 2 + 0.10), base - 0.10), (L * 0.36, 0.22, 0.05), "metal_dark")
                m.box((x0 + L * 0.44, s * (W / 2 + 0.004), mid + 0.18), (L * 0.52, 0.012, 0.09), "stripe")
                if lod < 2:
                    m.beam((x0 + 0.5, s * W * 0.40, H - 0.10), (x1 - 2.6, s * W * 0.40, H - 0.10), 0.035, "metal_dark")
        rear_lamps(m, x0 - 0.01, W * 0.86, mid + 0.25)
        fenders(m, axles, r, W + 0.06, r * 2.10)
    elif kind == "bus":
        z = r * 0.62
        sill, head = z + (H - z) * 0.40, z + (H - z) * 0.80
        posts = [lerp(x0 + 0.10, x1 - 0.55, k / 8) for k in range(1, 8)]
        saloon(m, x0, x1, W, z, sill, head, H, posts, lod)
        for s in (1, -1):
            m.box((-0.1, s * W / 2, sill - 0.14), (L - 0.35, 0.012, 0.16), "stripe")
        for x in (posts[6] + 0.52, posts[3] + 0.55):  # folding doors on the side of the pavement
            m.box((x, -W / 2 - 0.004, z + 0.92), (1.02, 0.03, 1.72), "trim")
            for dx in (-0.25, 0.25):
                m.box((x + dx, -W / 2 - 0.016, z + 0.98), (0.42, 0.02, 1.44), "glass")
                if lod == 0:
                    m.cylinder((x + dx * 0.3, -W / 2 - 0.045, z + 0.6), (x + dx * 0.3, -W / 2 - 0.045, z + 1.3), 0.014, "works_yellow", 6)
        if lod < 2:
            for k in range(9 if lod == 0 else 5):  # rows of seats, poles, the driver's place
                x = lerp(x0 + 0.75, x1 - 2.6, k / (8 if lod == 0 else 4))
                for s in (1, -1):
                    if s < 0 and any(abs(x - d - 0.1) < 0.95 for d in (posts[3] + 0.55,)):
                        continue
                    fittings.seat(m, x, s * W * 0.30, z + 0.16, 1, W * 0.34, role="seat")
                    if lod == 0:
                        m.cylinder((x - 0.34, s * W * 0.13, z + 0.9), (x - 0.34, s * W * 0.13, head), 0.016, "works_yellow", 5)
            fittings.seat(m, x1 - 1.45, W * 0.24, z + 0.30, lod)
            fittings.dashboard(m, x1 - 0.72, W * 0.42, sill + 0.02, lod, W * 0.24)
            if lod == 0:
                fittings.steering_wheel(m, (x1 - 0.90, W * 0.24, sill + 0.02), (0.55, 0, -0.84), 0.23)
                for s in (1, -1):
                    m.cylinder((x0 + 0.5, s * W * 0.13, head - 0.10), (x1 - 2.2, s * W * 0.13, head - 0.10), 0.014, "works_yellow", 5)
                for k in range(5):
                    m.box((x0 - 0.008, 0, z + 0.35 + 0.07 * k), (0.02, W * 0.56, 0.026), "trim")
                for i, x in enumerate(posts):
                    m.beam((x - 0.35, W / 2 + 0.004, z + 0.36), (x - 0.35, W / 2 + 0.004, sill - 0.08), 0.010, "trim")
        m.box((x1 - 0.012, 0, H - 0.22), (0.05, W * 0.72, 0.24), "amber")
        m.box((-L * 0.18, 0, H + 0.10), (2.6, W * 0.66, 0.24), "roof_paint", bev)
        for s in (1, -1):
            m.box((x1 + 0.006, s * W * 0.38, z + 0.30), (0.05, 0.26, 0.18), "head")
            if lod < 2:
                m.beam((x1 - 0.05, s * W * 0.48, H - 0.35), (x1 + 0.28, s * W * 0.52, H - 0.45), 0.04, "trim")
                m.box((x1 + 0.30, s * W * 0.52, H - 0.72), (0.08, 0.20, 0.42), "trim", 0.02)
        rear_lamps(m, x0 - 0.01, W, z + 0.45)
        a.sockets["door_front"] = (x1 - 0.9, -W / 2, z)
    elif kind in ("dump_truck", "tow_truck", "repair_van"):
        cab_len = 1.95
        chassis(m, x0 + 0.05, x1 - 0.4, base, W)
        cab(m, x1 - cab_len, x1, W * 0.96, base - 0.14, H - base + 0.02, lod, 0.16, axle=axles[0], radius=r)
        bx = x1 - cab_len - 0.15
        ln = bx - x0
        if kind == "dump_truck":
            z = base + 0.24
            t = 0.08
            hh = H - z - 0.25
            m.box((x0 + ln / 2, 0, z), (ln, W * 0.96, t), "stripe")
            for s in (1, -1):
                m.box((x0 + ln / 2, s * W * 0.465, z + hh / 2), (ln, t, hh), "stripe")
                for i in range(6 if lod < 2 else 0):
                    m.box((x0 + ln * (i + 0.5) / 6, s * (W * 0.465 + 0.06), z + hh / 2), (0.09, 0.07, hh), "stripe")
            m.box((x0 + 0.04, 0, z + hh / 2), (t, W * 0.9, hh), "stripe")
            m.box((bx - 0.04, 0, z + hh / 2 + 0.12), (t, W * 0.9, hh + 0.25), "stripe")
            m.box((bx + 0.35, 0, z + hh + 0.22), (0.80, W * 0.9, 0.06), "stripe")
            if lod < 2:
                m.box((x0 + ln * 0.5, 0, z + hh * 0.42), (ln * 0.93, W * 0.84, hh * 0.72), "ground", 0.25, taper=(0.75, 0.55))
        elif kind == "tow_truck":
            z = base + 0.20
            m.box((x0 + ln / 2, 0, z), (ln, W * 0.96, 0.16), "metal", bev)
            m.box((bx - 0.45, 0, z + 0.45), (0.80, W * 0.90, 0.80), "stripe", bev)
            top = (x0 + 0.35, 0, z + 1.75)
            for s in (1, -1):
                m.beam((bx - 0.9, s * 0.40, z + 0.1), (top[0], s * 0.10, top[2]), 0.16, "stripe")
                m.beam((x0 + 0.9, s * 0.40, z + 0.1), (x0 + 0.95, s * 0.16, z + 1.35), 0.10, "metal_dark")
            m.cylinder((top[0], -0.22, top[2]), (top[0], 0.22, top[2]), 0.13, "metal_dark", 12)
            m.cylinder(top, (top[0] - 0.12, 0, z + 0.55), 0.016, "metal_dark", 6)
            m.box((top[0] - 0.12, 0, z + 0.50), (0.10, 0.08, 0.16), "metal")
            m.beam((x0 + 0.1, 0, z - 0.15), (x0 - 0.75, 0, z - 0.35), 0.14, "metal_dark")
            m.beam((x0 - 0.75, -0.85, z - 0.35), (x0 - 0.75, 0.85, z - 0.35), 0.12, "metal_dark")
        else:
            z = base + 0.12
            hh = H - z + 0.08
            m.box((x0 + ln / 2, 0, z + hh / 2), (ln, W * 0.98, hh), "paint", bev)
            m.box((x0 + ln / 2, 0, z + hh * 0.42), (ln + 0.01, W * 0.98 + 0.012, 0.24), "stripe")
            for s in (1, -1):
                m.beam((x0 + 0.2, s * 0.34, z + hh + 0.08), (bx, s * 0.34, z + hh + 0.08), 0.06, "metal")
        m.box((x1 - 1.05, 0, H - 0.08), (0.18, W * 0.5, 0.12), "amber", 0.02)
        rear_lamps(m, x0 - 0.01, W * 0.95, base + 0.05)
        fenders(m, axles[1:], r, W, r * 2.12)
        a.sockets["load"] = (x0 + ln / 2, 0, base + 0.4)
    else:
        raise ValueError(f"unknown body '{kind}'")
    for x in axles:  # dark wheel wells behind wheels that stand a little proud of the body
        for s in (1, -1):
            m.cylinder((x, s * (W / 2 - 0.36), r * 1.14), (x, s * (W / 2 + 0.004), r * 1.14), r * 1.12, "trim", (24, 14, 8)[lod])
    if lod == 0 and m.triangles() < 7300:
        fittings.underside(m, axles, W / 2 - g["wheel_width"] * 1.5, r, base - 0.34, x0)
    place_wheels(a, axles, W + 0.11 - g["wheel_width"], r, g["wheel_width"], lod, dual_rear=dual, disc=True)
    return a


def excavator(spec, lod):
    g = spec["geometry"]
    m = Mesh("body")
    turret = Mesh("turret")
    W = g["width"]
    seg = (12, 6, 3)[lod]
    for s in (1, -1):
        # Track: a rounded slab, i.e. two half circles joined.
        y, hl, rr, w = s * (W / 2 - 0.25), 1.35, 0.42, 0.50
        outline = [(hl + rr * math.cos(t), rr + rr * math.sin(t)) for t in [math.pi * (k / seg - 0.5) for k in range(seg + 1)]]
        outline += [(-hl - rr * math.cos(t), rr - rr * math.sin(t)) for t in [math.pi * (k / seg - 0.5) for k in range(seg + 1)]]
        m.loft([[(x, y - w / 2, z) for x, z in outline], [(x, y + w / 2, z) for x, z in outline]], "tyre", smooth=False)
        if lod < 2:
            for i in range(5):
                m.cylinder((-1.2 + 0.6 * i, y + s * 0.24, 0.40), (-1.2 + 0.6 * i, y + s * 0.28, 0.40), 0.24, "metal_dark", 12)
    m.box((0, 0, 0.62), (1.6, W - 0.8, 0.45), "metal_dark")
    turret.cylinder((0, 0, 0.0), (0, 0, 0.16), 0.75, "metal_dark", (24, 12, 8)[lod])
    b = 0.08 if lod == 0 else 0
    turret.box((-0.55, 0, 0.70), (2.6, 2.4, 1.05), "paint", b)
    turret.box((-1.75, 0, 0.72), (0.5, 2.4, 1.0), "stripe", b)
    turret.box((0.55, 0.72, 1.25), (1.35, 0.95, 1.65), "glass", b)
    turret.box((0.55, 0.72, 2.11), (1.42, 1.02, 0.09), "paint", b * 0.4)
    for dx in (-0.66, 0.66):
        for dy in (0.27, 1.17):
            turret.box((0.55 + dx, dy, 1.25), (0.07, 0.07, 1.68), "trim")
    turret.beam((0.6, -0.25, 0.8), (2.5, -0.25, 3.0), 0.34, "paint", 0.46)
    turret.beam((2.35, -0.25, 3.05), (4.3, -0.25, 2.55), 0.32, "paint", 0.42)
    turret.beam((4.15, -0.25, 2.75), (4.75, -0.25, 0.75), 0.26, "paint", 0.34)
    turret.beam((1.2, -0.25, 0.7), (2.2, -0.25, 2.2), 0.12, "metal")
    turret.beam((2.7, -0.25, 3.35), (4.2, -0.25, 2.95), 0.11, "metal")
    turret.box((4.62, -0.25, 0.45), (0.75, 0.95, 0.70), "metal_dark", 0.05, taper=(0.65, 1.0), shift=0.12)
    for i in range(4 if lod == 0 else 0):
        turret.box((4.22, -0.62 + i * 0.245, 0.10), (0.24, 0.09, 0.07), "metal")
    a = Asset(spec["id"], lod, [m, turret], livery=dict(spec.get("livery", {})))
    a.pivots["turret"] = (0, 0, 0.84)
    a.sockets["bucket"] = (4.6, -0.25, 0.9)
    return a


GENERATORS = {"car": car, "heavy": heavy, "excavator": excavator}
