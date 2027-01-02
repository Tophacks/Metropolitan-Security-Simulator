# SPDX-License-Identifier: Apache-2.0
"""Bodies of cars, vans and cabs: one curved skin from the sills over the shoulders to the bonnet, with a glasshouse on top.

Every place on the skin has two coordinates. `u` runs along half the outline seen from above: 0 to 1 across the front, 1 to 2 round the corner,
2 to 3 along the side, 3 to 4 round the rear corner, 4 to 5 across the rear. `v` runs from the sill (0) to the shoulder (1). Panels, lamps, grilles
and shut lines are regions and lines in these coordinates, so they follow the shape instead of being stuck onto it.
"""
from __future__ import annotations

import math

import numpy as np

from ..core.mesh import interpolate
from . import fittings


def mix(a, b, t):
    return a + (b - a) * t


def clamp(v, lo=0.0, hi=1.0):
    return max(lo, min(hi, v))


#: how wide the side is at each height, as a share of the full width: a turned-in sill, a hollow above it, a crease at the shoulder
SECTION = [(0, 0.945), (0.07, 0.975), (0.16, 0.986), (0.34, 0.984), (0.50, 0.992), (0.66, 1.0), (0.80, 0.988), (0.93, 0.962), (1, 0.935)]
#: how far front and rear lie behind the furthest point, by height
NOSE = [(0, 0.115), (0.08, 0.050), (0.20, 0.008), (0.36, 0.0), (0.50, 0.016), (0.72, 0.036), (0.90, 0.066), (1, 0.125)]
TAIL = [(0, 0.120), (0.08, 0.060), (0.22, 0.010), (0.38, 0.0), (0.50, 0.030), (0.84, 0.040), (0.95, 0.052), (1, 0.085)]


class Coach:
    def __init__(self, g, lod, x0=None, x1=None, tub=True):
        self.g, self.lod = g, lod
        L = g["length"]
        self.nose, self.tail = (L / 2, -L / 2) if x1 is None else (x1, x1 - L)
        P = g["profile"]
        X = lambda f: self.nose - f * L
        W, H = g["width"], g["height"]
        lift = g.get("base", 0.0)
        self.roofline = sorted((X(f), z * H + lift) for f, z in P["top"])
        self.beltline = sorted((X(f), z * H + lift) for f, z in P["belt"])
        self.plan = sorted((X(f), y * W / 2) for f, y in P["plan"])
        self.cowl, self.header, self.rear_header, self.deck = (X(f) for f in P["glass"])
        self.pillars = [X(f) for f in P["pillars"]]
        self.doors = [X(f) for f in P.get("doors", [])]
        self.r, self.clear = g["wheel_radius"], g["clearance"]
        self.arch = self.r * 1.13
        self.axles = g["at"] if "at" in g else [g["wheelbase"] / 2 + g.get("axle_offset", 0.05), -g["wheelbase"] / 2 + g.get("axle_offset", 0.05)]
        self.corner = g.get("corner", (0.34, 0.30))
        self.bow = g.get("bow", (0.13, 0.08))
        self.rake = g.get("rake", (1.0, 1.0))
        self.x_front, self.x_rear = self.nose - 0.125 * self.rake[0] - self.bow[0] - self.corner[0], self.tail + 0.12 * self.rake[1] + self.bow[1] + self.corner[1]
        self.tub = tub and lod < 2
        self.bed = (self.tail + 0.07, X(g["bed"])) if "bed" in g else None  # open load bed behind the cab
        self.floor = self.clear + 0.14

    belt = lambda self, x: interpolate(self.beltline, x)
    roof = lambda self, x: interpolate(self.roofline, x)
    half = lambda self, x: interpolate(self.plan, x)

    def u_of(self, x):
        return 2 + (self.x_front - x) / (self.x_front - self.x_rear)

    # --- lower body ----------------------------------------------------------------------------------------------------------------
    def outline(self, u, v):
        """Place in plan (x, y) on the left half."""
        w = interpolate(SECTION, v)
        if 2 <= u <= 3:
            x = mix(self.x_front, self.x_rear, u - 2)
            return x, self.half(x) * w
        front = u < 2
        xs, sign = (self.x_front, 1) if front else (self.x_rear, -1)
        end = self.nose - interpolate(NOSE, v) * self.rake[0] if front else self.tail + interpolate(TAIL, v) * self.rake[1]
        bow, r = self.bow[0 if front else 1], self.corner[0 if front else 1]
        h, k = self.half(xs) * w, (u if front else 5 - u)
        if k <= 1:
            return end - sign * bow * k * k, (h - r) * k
        t = (k - 1) * math.pi / 2  # an ellipse from the front to the side
        depth = sign * (end - xs) - bow
        return xs + sign * depth * (1 - (1 - math.cos(t))) , h - r + r * math.sin(t)

    def bottom(self, x):
        ends = max(0.0, 1 - min(x - self.tail, self.nose - x) / 0.55)
        z = self.clear + 0.05 * ends * ends
        for c in self.axles:
            if abs(x - c) <= self.arch + 1e-6:
                z = max(z, self.r + math.sqrt(max(0.0, self.arch ** 2 - (x - c) ** 2)))
        return z

    def arched(self, x):
        return any(abs(x - c) <= self.arch + 1e-6 for c in self.axles)

    def skin(self, u, v):
        x, y = self.outline(u, v)
        zb, zt = self.bottom(x) if 2 <= u <= 3 else self.clear + 0.05 * max(0.0, 1 - min(x - self.tail, self.nose - x) / 0.55) ** 2, self.belt(self.outline(u, 1)[0])
        z = mix(zb, zt, v)
        if 2 <= u <= 3 and self.arched(x):  # panel lines keep their height over the wheels, only what would lie in the arch moves up
            z = max(mix(self.clear, zt, v), mix(zb, zb + 0.09, min(1.0, v / 0.35))) if v < 1 else zt
            z = min(z, mix(zb, zt, max(v, 0.02)) if zt - zb < 0.12 else z)
            if v < 0.08:
                y += 0.012  # the lip of the arch
        return np.array((x, y, z))

    def top(self, u, f):
        """Bonnet and boot lid: f is 1 at the shoulder and 0 on the centre line."""
        x, y = self.outline(u, 1)
        zt = self.belt(x)
        high = max(0.0, self.roof(min(max(x, self.tail), self.nose)) - zt) if not self.deck < x < self.cowl else 0.03
        high *= clamp(min(u, 5 - u) * 1.6)
        return np.array((x, y * f, zt + high * (1 - abs(f) ** 2.4)))

    def build(self, m, role):
        """The closed skin. `role(u, v)` names the finish of a place on the side, front or rear."""
        lod = self.lod
        n = (6, 3, 2)[lod]
        us = {k / n for k in range(n)} | {1 + k / (5, 3, 1)[lod] for k in range((5, 3, 1)[lod] + 1)} | {3 + k / (5, 3, 1)[lod] for k in range((5, 3, 1)[lod] + 1)} | {4 + k / n for k in range(n + 1)}
        xs = set()
        for c in self.axles:
            if self.x_rear - 0.05 < c < self.x_front + 0.05:
                xs |= {c + s * (self.arch + 0.003) for s in (-1, 1)} | {c + self.arch * math.cos(math.pi * k / (10, 6, 4)[lod]) for k in range((10, 6, 4)[lod] + 1)}
        xs |= {self.cowl, self.cowl - 0.02, self.deck, self.deck + 0.02}
        if self.bed:
            xs |= {self.x_rear + 0.012, self.bed[1], self.bed[1] - 0.02}
        if lod < 2:
            xs |= {p for p in self.edges}
        steps = (12, 7, 4)[lod]
        spaced = [mix(self.x_front, self.x_rear, k / steps) for k in range(1, steps)]
        xs |= {x for x in spaced if all(abs(x - y) > 0.10 for y in xs)}
        us |= {self.u_of(x) for x in xs if self.x_rear + 0.01 < x < self.x_front - 0.01}
        us |= {u for u in self.lines if lod < 2}
        us = sorted(us)
        us = [u for k, u in enumerate(us) if k == 0 or u - us[k - 1] > 6e-4]
        vs = sorted(set(self.levels if lod < 2 else self.levels[::2] + [self.levels[-1]]) | {0.0, 1.0})
        fs = (0.965, 0.945, 0.62, 0.30, 0.0) if lod == 0 else (0.965, 0.945, 0.5, 0.0) if lod == 1 else (0.5, 0.0)
        rows = []
        for u in us:
            p = [self.skin(u, v) for v in vs]
            x, y = p[0][0], p[0][1]
            deep = max(0.0, min(y * 0.97, self.half(clamp(x, self.tail, self.nose)) - self.g["wheel_width"] - 0.10))
            zf = self.clear + 0.05 * max(0.0, 1 - min(x - self.tail, self.nose - x) / 0.55) ** 2
            under = [(x, 0.0, zf + 0.02), (x, deep, zf + 0.02), (x, deep, max(p[0][2], zf + 0.02))]
            inside = self.tub and self.deck < x < self.cowl and 2 <= u <= 3
            loads = self.bed and 2 <= u <= 3 and self.x_rear + 0.006 < x < self.bed[1] - 0.01
            over = [np.array((x, p[-1][1] * f, self.floor if inside else self.belt(x) - 0.52)) if (inside or loads) and f < 0.95 else self.top(u, f) for f in fs]
            rows.append([tuple(q) for q in under + p + over])
        k_side = len(rows[0])
        kinds = lambda u, k: "trim" if k < 3 else role(u, (vs[k - 3] + vs[k - 2]) / 2) if k < 3 + len(vs) - 1 else None
        verts, faces, roles = [], [], []
        for side in (1, -1):
            base = len(verts)
            verts += [(x, side * y, z) for r in rows for x, y, z in r]
            for i in range(len(us) - 1):
                u = (us[i] + us[i + 1]) / 2
                x = (rows[i][3][0] + rows[i + 1][3][0]) / 2
                for k in range(k_side - 1):
                    a, b, c, d = (base + i * k_side + k, base + (i + 1) * k_side + k, base + (i + 1) * k_side + k + 1, base + i * k_side + k + 1)
                    faces.append((a, b, c, d) if side < 0 else (d, c, b, a))
                    roles.append(kinds(u, k) or ("trim" if 2 <= u <= 3 and k >= 3 + len(vs) and (self.deck < x < self.cowl or self.bed and x < self.bed[1]) else "paint"))
        # Both halves share the centre line and the points at front and rear.
        keep, seen, where = [], {}, []
        for p in verts:
            key = tuple(round(c, 5) for c in p)
            if key not in seen:
                seen[key] = len(keep)
                keep.append(p)
            where.append(seen[key])
        clean = [(tuple(dict.fromkeys(where[i] for i in f)), r) for f, r in zip(faces, roles)]
        clean = [(f, r) for f, r in clean if len(f) > 2]
        m.add(keep, [f for f, _ in clean], [r for _, r in clean], True)
        return us, vs

    # --- glasshouse ----------------------------------------------------------------------------------------------------------------
    def shell(self, u, v):
        """Glasshouse: v from its foot (0) to the edge of the roof (1)."""
        g = self.g
        lean = lambda a, b: a + (b - a) * v
        fx, rx = lean(self.cowl + g.get("screen_bow", 0.10), self.header + 0.05), lean(self.deck - 0.04, self.rear_header - 0.03)
        r, bow = 0.13, g.get("screen_bow", 0.10)
        a0, a1 = self.cowl - 0.13, self.deck + 0.13
        slope_f, slope_r = fx - (self.cowl + bow), rx - (self.deck - 0.04)
        foot = 0.955
        side = lambda x: self.half(clamp(x, self.x_rear, self.x_front)) * (mix(foot, g.get("tumblehome", 0.80), v) + 0.022 * math.sin(math.pi * v))
        if u <= 1 or u >= 4:
            k = u if u <= 1 else 5 - u
            x = fx - bow * k * k if u <= 1 else rx + 0.05 * k * k
            return self._raised(x, (side(a0 if u <= 1 else a1) - r) * k, v, u)
        if u < 2 or u > 3:
            k = u - 1 if u < 2 else 4 - u
            t = k * math.pi / 2
            xe, xs = (fx - bow, a0 + slope_f) if u < 2 else (rx + 0.05, a1 + slope_r)
            h = side(a0 if u < 2 else a1)
            return self._raised(xs + (xe - xs) * math.cos(t), h - r + r * math.sin(t), v, u)
        t = u - 2
        x = mix(a0, a1, t) + slope_f * (1 - t) ** 3 + slope_r * t ** 3
        return self._raised(x, side(mix(a0, a1, t)), v, u)

    def _raised(self, x, y, v, u):
        foot = self.belt(clamp(self.cowl if u < 1.5 else self.deck if u > 3.5 else mix(self.cowl, self.deck, clamp(u - 2)), self.tail, self.nose))
        peak = self.roof(clamp(x, self.rear_header, self.header))
        if u < 2:  # the foot of the windscreen rises to the middle of the cowl
            foot += 0.6 * max(0.0, self.roof(self.cowl) - foot) * (1 - min(1.0, u) ** 2)
        return np.array((x, y, mix(foot - 0.012, peak - 0.055, v)))

    def u_glass(self, x):
        lo, hi = 2.0, 3.0
        for _ in range(24):
            mid = (lo + hi) / 2
            lo, hi = (mid, hi) if self.shell(mid, 0.5)[0] > x else (lo, mid)
        return (lo + hi) / 2

    def house(self, m):
        lod = self.lod
        g = self.g
        n = (5, 3, 1)[lod]
        c = (4, 2, 1)[lod]
        us = {k / n for k in range(n)} | {0.95} | {1 + k / c for k in range(c + 1)} | {3 + k / c for k in range(c + 1)} | {4 + k / n for k in range(n + 1)} | {4.05}
        windows = [(self.u_glass(max(a, b)), self.u_glass(min(a, b))) for a, b in zip(self.pillars[::2], self.pillars[1::2])]
        us |= {x for w in windows for x in w} | {2 + k / (8, 5, 2)[lod] for k in range(1, (8, 5, 2)[lod])}
        us = sorted(us)
        us = [u for k, u in enumerate(us) if k == 0 or u - us[k - 1] > 0.012 or u in (2, 3) or any(u in w for w in windows)]
        vs = (0.0, 0.07, 0.25, 0.45, 0.65, 0.83, 0.92, 1.0) if lod == 0 else (0.0, 0.07, 0.48, 0.92, 1.0) if lod == 1 else (0.0, 0.5, 1.0)
        fs = (0.93, 0.80, 0.5, 0.0) if lod == 0 else (0.88, 0.5, 0.0) if lod == 1 else (0.0,)
        rows = []
        for u in us:
            p = [self.shell(u, v) for v in vs]
            x, y, z = p[-1]
            crown = self.roof(clamp(x, self.rear_header, self.header)) - z
            rows.append([tuple(q) for q in p] + [(x, y * f, z + crown * (1 - f ** 5) * clamp(min(u, 5 - u) + 0.25)) for f in fs])

        def role(u, k):
            if k >= len(vs) - 1:
                return "roof_paint"
            v = (vs[k] + vs[k + 1]) / 2
            if v < 0.07:
                return "trim"
            if u < 0.95 or (u > 4.05 and g.get("rear_window", True)):
                return "glass" if v < 0.92 else "trim" if u < 1 else "roof_paint"
            if any(a < u < b for a, b in windows):
                return "glass" if v < 0.92 else "trim"
            if windows and any(b[0] - a[1] < 0.12 and a[1] <= u <= b[0] for a, b in zip(windows, windows[1:])):
                return "trim"
            return "roof_paint"

        verts, faces, roles, k_side = [], [], [], len(rows[0])
        for side in (1, -1):
            base = len(verts)
            verts += [(x, side * y, z) for r in rows for x, y, z in r]
            for i in range(len(us) - 1):
                for k in range(k_side - 1):
                    a, b, c, d = (base + i * k_side + k, base + (i + 1) * k_side + k, base + (i + 1) * k_side + k + 1, base + i * k_side + k + 1)
                    faces.append((a, b, c, d) if side < 0 else (d, c, b, a))
                    roles.append(role((us[i] + us[i + 1]) / 2, k))
        keep, seen, where = [], {}, []
        for p in verts:
            key = tuple(round(c, 5) for c in p)
            if key not in seen:
                seen[key] = len(keep)
                keep.append(p)
            where.append(seen[key])
        clean = [(tuple(dict.fromkeys(where[i] for i in f)), r) for f, r in zip(faces, roles)]
        m.add(keep, [f for f, _ in clean if len(f) > 2], [r for f, r in clean if len(f) > 2], True)

    # --- things that lie on the skin -------------------------------------------------------------------------------------------------
    def _normal(self, at, a, b):
        e = 0.004
        p, q = at(a + e, b) - at(a - e, b), at(a, min(1.0, b + e)) - at(a, max(-1.0, b - e))
        n, here = np.cross(p, q), at(a, b)
        inside = np.array((clamp(here[0], self.x_rear, self.x_front), 0.0, self.clear + 0.30))  # outward is away from the middle of the body
        return n * (1 if n @ (here - inside) > 0 else -1) / max(1e-9, np.linalg.norm(n))

    def patch(self, m, u0, u1, v0, v1, role, out=0.004, n=(6, 1), at=None, both=True):
        """A piece of the skin lifted off it."""
        at = at or self.skin
        for s in (1, -1) if both else (1,):
            verts, faces = [], []
            for i in range(n[0] + 1):
                for k in range(n[1] + 1):
                    a, b = mix(u0, u1, i / n[0]), mix(v0, v1, k / n[1])
                    p = at(a, b) + self._normal(at, a, b) * (out if 0 < i < n[0] or n[0] < 3 else out * 0.6)
                    verts.append((p[0], s * p[1], p[2]))
            w = n[1] + 1
            for i in range(n[0]):
                for k in range(n[1]):
                    f = (i * w + k, (i + 1) * w + k, (i + 1) * w + k + 1, i * w + k + 1)
                    faces.append(f if s < 0 else f[::-1])
            m.add(verts, faces, role, True)

    def line(self, m, path, width=0.007, role="trim", at=None, out=0.0015):
        """A shut line along a path of (a, b) places."""
        at = at or self.skin
        for s in (1, -1):
            left, right = [], []
            pts = [at(a, b) + self._normal(at, a, b) * out for a, b in path]
            for i, (a, b) in enumerate(path):
                t = pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]
                w = np.cross(self._normal(at, a, b), t)
                w *= width / 2 / max(1e-9, np.linalg.norm(w))
                left.append(pts[i] + w)
                right.append(pts[i] - w)
            verts = [(p[0], s * p[1], p[2]) for q in zip(left, right) for p in q]
            faces = [(2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2) for i in range(len(pts) - 1)]
            m.add(verts, [f if s > 0 else f[::-1] for f in faces], role, True)


def pebble(m, centre, size, role, n=(10, 6), power=0.55, lean=0.0):
    """Rounded block: mirrors, head restraints and seats."""
    sg = lambda x: math.copysign(abs(x) ** power, x)
    rings = []
    for k in range(1, n[1]):
        b = -math.pi / 2 + math.pi * k / n[1]
        rings.append([(centre[0] + size[0] / 2 * sg(math.cos(b)) * sg(math.cos(a)) - lean * sg(math.sin(b)) * size[2] / 2, centre[1] + size[1] / 2 * sg(math.cos(b)) * sg(math.sin(a)), centre[2] + size[2] / 2 * sg(math.sin(b))) for a in (2 * math.pi * i / n[0] for i in range(n[0]))])
    m.loft(rings, role)


def interior(m, c, lod, rows=2, terminal=False):
    """The cab: seats in front and a bench behind, dashboard with instruments, steering wheel, pedals, console and door linings."""
    z, w = c.floor, c.half(c.cowl - 0.6)
    front = min(c.cowl - (c.cowl - c.header) - 0.42, c.cowl - 0.95)
    for s in (1, -1):
        fittings.seat(m, front, s * w * 0.44, z, lod)
    for r in range(1, rows):
        x = front - r * 0.88
        if x < c.deck + 0.25:
            break
        fittings.seat(m, x, 0, z, lod, w * 1.50, head=False, belt=False)
        for s in (1, -1) if lod == 0 and c.roof(x - 0.55) > z + 1.10 else ():
            m.box((x - 0.49, s * w * 0.44, z + 0.94), (0.09, 0.24, 0.15), "seat", shift=-0.03)
    top = c.belt(c.cowl) - 0.02
    fittings.dashboard(m, c.cowl - 0.56, w * 0.86, top, lod, w * 0.44)
    if lod:
        return
    fittings.steering_wheel(m, (front + 0.44, w * 0.44, top - 0.03), (0.88, 0, -0.47))
    fittings.pedals(m, c.cowl - 0.34, w * 0.44, z)
    m.box((front + 0.10, 0, z + 0.13), (0.86, 0.19, 0.26), "cabin", 0.03)  # console with the selector
    m.cylinder((front + 0.24, 0, z + 0.26), (front + 0.22, 0, z + 0.36), 0.022, "trim", 6)
    m.box((c.header + 0.02, 0, c.roof(c.header) - 0.13), (0.03, 0.23, 0.065), "trim")  # mirror on the windscreen
    if len(c.doors) > 1:
        ends = sorted(c.doors)
        spots = [((a + b) / 2, c.half((a + b) / 2) * 0.97, c.belt((a + b) / 2), s) for a, b in zip(ends, ends[1:]) if b - a < 1.5 for s in (1, -1)]
        fittings.doors_inside(m, spots[-4:], lod)
    if terminal:
        fittings.terminal(m, front + 0.34, z + 0.26)
