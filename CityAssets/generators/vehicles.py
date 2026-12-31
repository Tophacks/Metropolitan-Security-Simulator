# SPDX-License-Identifier: Apache-2.0
"""Road vehicles. Cars and vans are lofted from side and plan profiles; heavy vehicles are assembled from chamfered volumes."""
from __future__ import annotations

import math

from ..core.mesh import Asset, Mesh, interpolate


def wheel(name, radius, width, lod, spokes=5, disc=False):
    """Wheel centred on the origin with its axle along Y. The outer face looks toward +Y. `disc` gives a flat pressed-steel truck wheel."""
    m = Mesh(name)
    seg = (28, 16, 10)[lod]
    h = width / 2
    if lod == 2:
        m.cylinder((0, -h, 0), (0, h, 0), radius, "tyre", seg)
        m.cylinder((0, h, 0), (0, h + 0.004, 0), radius * 0.62, "rim", seg)
        return m
    # Tyre and rim as one closed ring profile, revolved about Y.
    r = radius
    profile = [(r * 0.62, -h * 0.9), (r * 0.80, -h), (r * 0.95, -h * 0.92), (r, -h * 0.6), (r, h * 0.6), (r * 0.95, h * 0.92), (r * 0.80, h), (r * 0.66, h * 0.92), (r * 0.60, h * 0.45)]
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
    m.cylinder((0, -h * 0.5, 0), (0, h * 0.25, 0), r * 0.61, "metal_dark", seg)
    m.cylinder((0, h * 0.2, 0), (0, h * 0.72, 0), r * 0.15, "rim", max(8, seg // 2))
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
        m.box((x, -y_half + w * (i + 0.5), z + 0.085), (0.24, w * 0.94, 0.09), "beacon_a" if i < n / 2 else "beacon_b", 0.02 if lod == 0 else 0)


def badge(m, x, y, z, size, side):
    """Fictional agency mark: a plain eight-sided shield. Drawn as geometry so that no texture or real insignia is involved."""
    pts = [(0, 0.55), (0.42, 0.42), (0.46, 0.0), (0.30, -0.34), (0, -0.58), (-0.30, -0.34), (-0.46, 0.0), (-0.42, 0.42)]
    d = 0.006 * side
    v = [(x + a * size, y, z + b * size) for a, b in pts] + [(x + a * size, y + d, z + b * size) for a, b in pts]
    n = len(pts)
    m.add(v, [tuple(range(n))[::-1], tuple(range(n, 2 * n))] + [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)], "badge")


def car(spec, lod):
    """Lofted car, SUV or van. See Specifications/vehicles.json for the parameters."""
    g = spec["geometry"]
    L, W, H = g["length"], g["width"], g["height"]
    wb, r, clear = g["wheelbase"], g["wheel_radius"], g["clearance"]
    front, rear = wb / 2 + g.get("axle_offset", 0.05), -wb / 2 + g.get("axle_offset", 0.05)
    nose, tail = L / 2, -L / 2
    P = g["profile"]  # fractions of the length measured from the nose, heights as fractions of H
    X = lambda f: nose - f * L
    roofline = sorted((X(f), z * H) for f, z in P["top"])
    belt = sorted((X(f), z * H) for f, z in P["belt"])
    plan = sorted((X(f), y * W / 2) for f, y in P["plan"])
    cowl, header, rear_header, deck = (X(f) for f in P["glass"])  # windscreen base and top, rear window top and base
    pillars = [X(f) for f in P["pillars"]]                        # edges of side windows: from, to, from, to ...
    arch = r * 1.17

    # Stations along x, dense where shape changes.
    marks = {tail, tail + 0.03, tail + 0.10, nose, nose - 0.03, nose - 0.10, cowl, header, rear_header, deck, *pillars}
    count = (40, 16, 8)[lod]
    marks |= {tail + (nose - tail) * i / count for i in range(1, count)}
    for c in (front, rear):
        marks |= {c - arch - 0.004, c + arch + 0.004} | {c + arch * math.cos(math.pi * k / (12, 6, 2)[lod]) for k in range((12, 6, 2)[lod] + 1)}
    xs = []
    for x in sorted(marks):
        if not xs or x - xs[-1] > 0.0035:
            xs.append(x)

    stripe = g.get("stripe", (0.40, 0.55))
    rings = []
    for x in xs:
        top, zb = interpolate(roofline, x), interpolate(belt, x)
        zb = min(zb, top - 0.015)
        hw = interpolate(plan, x)
        green = max(0.0, top - zb)
        lift = 0.0
        for c in (front, rear):
            if abs(x - c) <= arch + 1e-6:
                lift = r + math.sqrt(max(0.0, arch**2 - (x - c) ** 2))
        ends = max(0.0, 1 - min(x - tail, nose - x) / 0.10)
        bottom = clear + 0.10 * ends + (0.03 if lift else 0)
        in_y = hw - g["wheel_width"] - 0.09 if lift else hw * 0.90
        side = [bottom + 0.05, bottom + 0.11, lerp(bottom, zb, stripe[0]), lerp(bottom, zb, stripe[1]), zb - 0.05]
        wide = [0.965, 0.99, 1.0, 0.995, 0.975]
        if lift:
            side = [max(z, min(lift + 0.004 * i, zb - 0.07 + 0.004 * i)) for i, z in enumerate(side)]
        tumble = g.get("tumblehome", 0.80)
        half = [(0.0, bottom), (in_y, bottom), (in_y if lift else hw * 0.93, max(bottom + 0.015, min(lift - 0.01, zb - 0.09)) if lift else bottom + 0.015)]
        half += [(hw * w, z) for w, z in zip(wide, side)]
        cabin = clamp(green / (0.25 * H))
        half += [(hw * 0.95, zb), (hw * lerp(0.80, 0.915, cabin), zb + 0.03 * green + 0.004), (hw * lerp(0.62, tumble, cabin), zb + green * lerp(0.6, 0.86, cabin)),
                 (hw * lerp(0.40, tumble - 0.10, cabin), zb + green * lerp(0.88, 0.975, cabin)), (0.0, top)]
        rings.append([(x, y, z) for y, z in half] + [(x, -y, z) for y, z in half[-2:0:-1]])

    n_half = 12
    side_windows = list(zip(pillars[::2], pillars[1::2]))

    def role(k, i):
        i = i if i < n_half else 2 * n_half - 1 - i  # face i spans ring points i and i + 1; the left half mirrors the right
        if k < 0 or k >= len(xs) - 1:
            return "trim"
        mid = (xs[k] + xs[k + 1]) / 2
        if i in (0, 1, 2):
            return "trim"
        if i == 5:
            return "stripe"
        if i == 9 and any(min(a, b) < mid < max(a, b) for a, b in side_windows):
            return "glass"
        if i in (10, 11) and header < mid < cowl - 0.02:
            return "glass"
        if i in (10, 11) and g.get("rear_window", True) and deck + 0.02 < mid < rear_header:
            return "glass"
        if i in (10, 11) and rear_header <= mid <= header:
            return "roof_paint"
        if i in (4, 6, 7) and pillars and min(pillars) - 0.05 < mid < max(pillars) + 0.05:
            return "door_paint"
        return "paint"

    body = Mesh("body")
    body.loft(rings, role)
    asset = Asset(spec["id"], lod, [body], livery=dict(spec.get("livery", {})))

    yf = interpolate(plan, nose - 0.02)
    zh = P.get("lamp", 0.46) * H
    for s in (1, -1):
        body.box((nose - 0.14, s * yf * 0.80, zh), (0.26, yf * 0.42, 0.13), "head", 0.03 if lod == 0 else 0, rot_z=-s * 0.20)
        body.box((tail + 0.07, s * interpolate(plan, tail + 0.02) * 0.84, zh + 0.10 * H), (0.13, yf * 0.34, 0.15), "tail", 0.02 if lod == 0 else 0, rot_z=s * 0.12)
    body.box((nose - 0.03, 0, zh - 0.02), (0.08, yf * 1.02, 0.11), "trim", 0.01)
    body.box((nose - 0.02, 0, clear + 0.17), (0.08, yf * 1.5, 0.13), "trim", 0.02 if lod == 0 else 0)
    body.box((tail + 0.03, 0, clear + 0.17), (0.10, yf * 1.5, 0.13), "trim", 0.02 if lod == 0 else 0)
    body.box((nose + 0.022, 0, clear + 0.19), (0.012, 0.42, 0.10), "badge")
    body.box((tail - 0.022, 0, zh - 0.02), (0.012, 0.42, 0.10), "badge")
    if lod < 2:
        hw = interpolate(plan, cowl - 0.35)
        zb = interpolate(belt, cowl - 0.35)
        for s in (1, -1):
            body.box((cowl - 0.42, s * (hw + 0.07), zb + 0.09), (0.13, 0.20, 0.13), "trim", 0.03)
    if lod == 0:
        for a in P.get("doors", []):  # shut lines and handles
            x = X(a)
            hw, zb = interpolate(plan, x), interpolate(belt, x)
            for s in (1, -1):
                body.beam((x, s * (hw * 0.990), clear + 0.16), (x, s * (hw * 0.976), zb - 0.04), 0.010, "trim")
                body.box((x + 0.12, s * hw * 0.985, zb - 0.12), (0.17, 0.03, 0.028), "metal", 0.008)
        body.box((cowl - 0.03, 0.30, interpolate(roofline, cowl) + 0.012), (0.03, 0.55, 0.012), "trim", rot_z=0.1)
        body.box((cowl - 0.03, -0.35, interpolate(roofline, cowl) + 0.012), (0.03, 0.55, 0.012), "trim", rot_z=0.1)

    kit = spec.get("equipment", [])
    roof_x = (header + rear_header) / 2 + 0.12
    roof_z = interpolate(roofline, roof_x)
    if "light_bar" in kit:
        light_bar(body, roof_x, W * 0.30, roof_z - 0.004, lod)
        asset.sockets["beacon"] = (roof_x, 0, roof_z + 0.1)
    if "amber_bar" in kit:
        body.box((roof_x, 0, roof_z + 0.05), (0.18, W * 0.42, 0.10), "amber", 0.02)
    if "badge" in kit and lod < 2:
        x = (pillars[0] + pillars[1]) / 2 if len(pillars) > 2 else roof_x
        for s in (1, -1):
            hw = interpolate(plan, x)
            badge(body, x, s * (hw + 0.002), lerp(clear, interpolate(belt, x), 0.58), 0.30, s)
    if "push_bar" in kit and lod < 2:
        for s in (1, -1):
            body.box((nose + 0.09, s * 0.30, clear + 0.32), (0.06, 0.06, 0.42), "metal_dark", 0.01)
            body.beam((nose - 0.05, s * 0.30, clear + 0.18), (nose + 0.09, s * 0.30, clear + 0.18), 0.05, "metal_dark")
        for z in (0.22, 0.48):
            body.beam((nose + 0.10, -0.45, clear + z), (nose + 0.10, 0.45, clear + z), 0.05, "metal_dark")
    if "roof_rack" in kit and lod < 2:
        for s in (1, -1):
            body.beam((rear_header, s * W * 0.33, roof_z + 0.05), (header, s * W * 0.33, roof_z + 0.03), 0.04, "metal_dark")
    if "antenna" in kit and lod == 0:
        body.cylinder((rear_header + 0.2, 0.2, roof_z - 0.02), (rear_header + 0.1, 0.2, roof_z + 0.55), 0.006, "trim", 6)
    place_wheels(asset, [front, rear], W - 0.02 - g["wheel_width"], r, g["wheel_width"], lod, spokes=g.get("spokes", 5))
    asset.sockets["driver"] = (cowl - 0.95, 0.36, clear + 0.35)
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


def cab(m, x0, x1, width, z0, height, lod, sloped=0.25):
    """Forward-control truck cab between x0 (rear) and x1 (front)."""
    b = 0.06 if lod == 0 else 0
    ln, low = x1 - x0, height * 0.52
    m.box(((x0 + x1) / 2, 0, z0 + low / 2), (ln, width, low), "paint", b)
    m.box(((x0 + x1) / 2 - 0.01, 0, z0 + low + (height - low) / 2 - 0.02), (ln - 0.02, width - 0.04, height - low), "roof_paint", b, taper=(1 - sloped * 0.5, 0.94), shift=-ln * sloped * 0.25)
    zc = z0 + low + (height - low) * 0.47
    windscreen(m, x0, x1 - 0.02, z0 + low - 0.02, z0 + height - 0.02, 1 - sloped * 0.5, -ln * sloped * 0.25, width * 0.86, 0.08, 0.84)
    for s in (1, -1):
        m.box((x0 + ln * 0.52, s * (width / 2 - 0.045), zc), (ln * 0.55, 0.05, (height - low) * 0.60), "glass", taper=(0.88, 1))
        m.box((x1 + 0.01, s * width * 0.36, z0 + low * 0.30), (0.05, width * 0.16, 0.17), "head", 0.015 if lod == 0 else 0)
        if lod < 2:
            m.beam((x1 - 0.1, s * width / 2, zc + 0.2), (x1 + 0.08, s * (width / 2 + 0.17), zc + 0.2), 0.03, "trim")
            m.box((x1 + 0.08, s * (width / 2 + 0.19), zc), (0.06, 0.18, 0.42), "trim", 0.02)
        if lod == 0:
            m.beam((x0 + ln * 0.20, s * (width / 2 + 0.002), z0 + 0.10), (x0 + ln * 0.20, s * (width / 2 + 0.002), z0 + low), 0.012, "trim")
            m.box((x0 + ln * 0.33, s * (width / 2 + 0.01), z0 + low * 0.82), (0.18, 0.03, 0.03), "metal")
    m.box((x1 + 0.015, 0, z0 + low * 0.55), (0.04, width * 0.52, low * 0.32), "trim", 0.01)
    m.box((x1 + 0.03, 0, z0 + 0.03), (0.16, width * 0.98, 0.24), "metal", 0.03 if lod == 0 else 0)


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


def heavy(spec, lod):
    """Trucks, buses and armoured vehicles, chosen by `spec['body']`."""
    g = spec["geometry"]
    L, W, H, r = g["length"], g["width"], g["height"], g["wheel_radius"]
    x0, x1 = -L / 2, L / 2
    axles = [x1 - f * L for f in g["axles"]]
    m = Mesh("body")
    a = Asset(spec["id"], lod, [m], livery=dict(spec.get("livery", {})))
    bev = (0.05, 0.0, 0.0)[lod]
    base = r * 1.05
    kind = spec["body"]
    dual = kind not in ("armoured",)

    if kind in ("ambulance", "command"):
        cx = x1 - 2.15
        chassis(m, x0 + 0.1, x1 - 0.3, base - 0.08, W)
        # Short bonnet, cab, then the patient module.
        m.box((x1 - 0.50, 0, base + 0.30), (0.90, W * 0.86, 0.62), "paint", bev, taper=(0.92, 0.94), shift=-0.03)
        m.box(((cx + x1) / 2 - 0.42, 0, base + 0.42), (1.36, W * 0.90, 0.90), "paint", bev)
        m.box((x1 - 1.52, 0, base + 1.18), (1.22, W * 0.86, 0.72), "roof_paint", bev, taper=(0.70, 0.88), shift=-0.12)
        windscreen(m, x1 - 2.13, x1 - 0.91, base + 0.82, base + 1.54, 0.70, -0.12, W * 0.76, 0.08, 0.86)
        for s in (1, -1):
            m.box((x1 - 1.55, s * (W * 0.43 - 0.035), base + 1.13), (0.86, 0.05, 0.46), "glass", taper=(0.72, 1))
            m.box((x1 - 0.06, s * W * 0.33, base + 0.32), (0.06, 0.28, 0.17), "head")
            if lod < 2:
                m.box((x1 - 1.02, s * (W * 0.45 + 0.13), base + 1.05), (0.08, 0.18, 0.30), "trim", 0.02)
        m.box((x1 - 0.04, 0, base + 0.30), (0.05, W * 0.40, 0.26), "trim")
        m.box((x1 - 0.02, 0, base - 0.06), (0.20, W * 0.92, 0.20), "metal", bev)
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
        light_bar(m, x1 - 1.62, W * 0.33, base + 1.54, lod)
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
        cab(m, x1 - cab_len, x1, W, base - 0.22, H - base - 0.12, lod, 0.10)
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
        elif lod < 2:  # ladder on the roof
            for s in (1, -1):
                m.beam((x0 + 0.1, s * 0.28, H - 0.02), (bx + 1.4, s * 0.28, H + 0.22), 0.07, "metal")
            for i in range(14 if lod == 0 else 5):
                t = (i + 0.5) / (14 if lod == 0 else 5)
                m.beam((lerp(x0 + 0.1, bx + 1.4, t), -0.28, lerp(H - 0.02, H + 0.22, t)), (lerp(x0 + 0.1, bx + 1.4, t), 0.28, lerp(H - 0.02, H + 0.22, t)), 0.035, "metal")
        else:
            m.beam((x0 + 0.1, 0, H - 0.02), (bx + 1.4, 0, H + 0.22), 0.6, "metal", 0.07)
        if lod < 2:
            m.cylinder((x0 + 0.1, 0, base + 0.75), (x0 - 0.16, 0, base + 0.75), 0.36, "metal_dark", (20, 10, 6)[lod])
        light_bar(m, x1 - 0.75, W * 0.42, H - 0.36, lod)
        rear_lamps(m, x0 - 0.01, W, base + 0.35)
        fenders(m, axles, r, W, r * 2.12)
        a.sockets["hose"] = (x0 - 0.2, 0, base + 0.75)
    elif kind == "support":  # a tall box that people can stand and work in, with a flat front and steps at the door
        z, nose = base - 0.02, 1.35
        chassis(m, x0 + 0.1, x1 - 0.3, base - 0.10, W)
        m.box((x0 + (L - nose) / 2, 0, (z + H) / 2), (L - nose, W, H - z), "paint", bev)
        m.box((x1 - nose / 2 - 0.06, 0, z + 0.52), (nose + 0.10, W * 0.94, 1.04), "paint", bev, taper=(0.94, 0.96), shift=-0.03)
        m.box((x1 - nose / 2 - 0.28, 0, z + 1.04 + (H - z - 1.22) / 2), (nose - 0.30, W * 0.92, H - z - 1.22), "roof_paint", bev, taper=(0.62, 0.94), shift=-0.20)
        windscreen(m, x1 - nose - 0.22, x1 - 0.20, z + 1.05, H - 0.24, 0.62, -0.20, W * 0.80, 0.07, 0.90)
        m.box((x0 + (L - nose) / 2, 0, z + 0.62), (L - nose + 0.012, W + 0.012, 0.16), "stripe")
        for s in (1, -1):
            m.box((x1 - 0.03, s * W * 0.34, z + 0.46), (0.06, 0.26, 0.18), "head")
            for i in range(2):
                m.box((x0 + (L - nose) * (0.34 + 0.34 * i), s * (W / 2 - 0.018), z + (H - z) * 0.66), (0.62, 0.05, 0.36), "glass")
            for i in range(3 if lod == 0 else 1):
                m.box((x0 + 0.35 + i * (L - nose - 0.7) / 2, s * W / 2, H - 0.16), (0.24, 0.05, 0.10), "beacon_a" if i % 2 else "beacon_b")
            if lod < 2:
                m.box((x1 - nose - 0.02, s * (W / 2 + 0.12), z + 1.35), (0.08, 0.20, 0.34), "trim", 0.02)
                badge(m, x0 + (L - nose) * 0.12, s * (W / 2 + 0.002), z + (H - z) * 0.60, 0.36, s)
        m.box((x0 - 0.10, 0, base - 0.22), (0.24, W * 0.70, 0.06), "metal")
        m.box((x0 + 0.002, 0, z + (H - z) * 0.44), (0.03, W * 0.42, (H - z) * 0.78), "roof_paint")
        m.box((x1 - 0.02, 0, base - 0.06), (0.18, W * 0.94, 0.20), "metal_dark", bev)
        m.box((x1 - 0.02, 0, z + 0.44), (0.05, W * 0.40, 0.30), "trim")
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
        m.box((0, 0, (z + H) / 2), (L, W, H - z), "paint", bev * 1.6)
        m.box((0, 0, z + 0.18), (L + 0.01, W + 0.012, 0.26), "stripe")
        zc, zh = z + (H - z) * 0.60, (H - z) * 0.34
        n = 7
        for s in (1, -1):
            for i in range(n):
                w = (L - 1.3) / n
                door = s < 0 and i in (3, n - 1)
                m.box((x0 + 0.45 + w * (i + 0.5), s * (W / 2 - 0.018), zc - (0.42 if door else 0)), (w * 0.93, 0.05, zh + (0.84 if door else 0)), "glass")
        m.box((x1 - 0.018, 0, z + (H - z) * 0.55), (0.05, W * 0.90, (H - z) * 0.50), "glass")
        m.box((x1 - 0.012, 0, H - 0.22), (0.05, W * 0.72, 0.24), "amber")
        m.box((x0 + 0.018, 0, zc), (0.05, W * 0.80, zh * 0.8), "glass")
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
        cab(m, x1 - cab_len, x1, W * 0.96, base - 0.18, H - base + 0.06, lod, 0.16)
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
