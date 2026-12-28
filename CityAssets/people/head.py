# SPDX-License-Identifier: Apache-2.0
"""Head and neck: a sculpted field, a face-aware quad grid with loops around eyes and mouth, eyeballs, ears, teeth and blend shapes.

Local axes match the body (X forward, Y left, Z up) with the origin at chin height below the middle of the skull. Sizes are metres for a head
227 mm tall and are scaled at the end.
"""
from __future__ import annotations

import hashlib
import math

import numpy as np

from ..core.field import bump, cast, cone, ellipsoid, fbm, settle, smax, smin, smooth
from ..core.mesh import Mesh

EYE = np.array((0.0705, 0.0318, 0.1115))
EYE_R = 0.0120
MOUTH_Z = 0.0460
GENES = ("face_width", "jaw", "chin", "nose_length", "nose_width", "nose_bridge", "nose_tip", "lips", "mouth_width", "eye_size", "eye_tilt", "cheekbone", "brow", "forehead", "ears", "asymmetry", "cheek_fill",
         "jaw_width", "eye_depth", "eye_spacing", "nose_hump", "nostrils", "lower_lip", "brow_arch", "midface")


def genes(seed, over=None):
    """Facial traits as standard deviations from the mean, drawn from the seed. They are independent of skin tone on purpose."""
    raw = hashlib.sha256(f"face:{seed}".encode()).digest()
    raw += hashlib.sha256(raw).digest()
    out = {}
    for i, name in enumerate(GENES):
        a, b = raw[2 * i] / 255, raw[2 * i + 1] / 255
        out[name] = round((a + b - 1) * 2.0, 3)  # triangular, within two deviations
    out.update(over or {})
    return out


class Head:
    def __init__(self, bd, seed, over=None):
        self.body, self.g = bd, genes(seed, over)
        self.seed = int.from_bytes(hashlib.sha256(str(seed).encode()).digest()[:4], "little") % 100000
        self.scale = bd.k ** 0.55 * (0.965 + 0.045 * bd.p["frame"])
        self.base = np.array((0.006 * bd.k, 0.0, bd.h - 0.2275 * self.scale))
        self.age = bd.p["age"]
        self.old = float(smooth(30, 78, self.age))
        self.frame = bd.p["frame"]
        self.plump = float(np.clip((bd.fat - (0.265 - 0.085 * self.frame)) / 0.14, -0.8, 1.6))
        g = self.g
        self.half = 0.0250 * (1 + 0.045 * g["mouth_width"])
        self.full = (1 + 0.16 * g["lips"]) * (1.10 - 0.16 * self.frame) * (1 - 0.30 * self.old)
        self.eye = EYE + np.array((-0.0010 * g["eye_depth"], 0.0006 * g["face_width"] + 0.0008 * g["eye_spacing"], 0.0))
        self.open = (1 + 0.07 * g["eye_size"]) * (1.07 - 0.10 * self.frame) * (1 - 0.18 * self.old)

    def world(self, p):
        return np.asarray(p) * self.scale + self.base

    def local(self, p):
        return (np.asarray(p) - self.base) / self.scale

    # --- sculpture --------------------------------------------------------------------------------------------------------------------
    def field(self, p):
        g, fr, old = self.g, self.frame, self.old
        x, y, z = p[:, 0], np.abs(p[:, 1]), p[:, 2]
        low = smooth(0.075, 0.015, z)
        y = y / (1 + 0.022 * g["face_width"] + low * (0.030 * g["jaw"] + 0.035 * g["jaw_width"] + 0.050 * (fr - 0.62)))
        q = np.stack((x, y, z), 1)
        E = lambda c, r, t=0.0: ellipsoid(q, c, r, t)
        d = E((-0.010, 0, 0.1495), (0.0975, 0.0745, 0.0785))
        d = smin(d, E((0.026, 0, 0.1480 + 0.001 * g["forehead"]), (0.0660, 0.0610, 0.0600)), 0.030)
        d = smin(d, E((0.022, 0, 0.082), (0.0650, 0.0535, 0.0740)), 0.024)                                    # middle face
        jaw = 0.0128 + 0.0022 * (fr - 0.5)
        jy = 0.0365 + 0.0075 * fr
        d = smin(d, cone(q, (0.004, jy, 0.0490), (0.0680, 0.0130 + 0.004 * fr, 0.0130), jaw, 0.0125), 0.022)
        d = smin(d, cone(q, (-0.004, 0.0545, 0.0880), (0.004, jy, 0.0490), 0.0100, jaw), 0.022)            # ramus
        d = smin(d, E((0.0795 + 0.0016 * g["chin"], 0.0040, 0.0125), (0.0150, 0.0115 + 0.0045 * fr, 0.0135 + 0.001 * g["chin"])), 0.016)
        d = smin(d, E((0.0530, 0.0448, 0.0890 + 0.0014 * g["midface"]), (0.0250 + 0.0012 * g["cheekbone"], 0.0200 + 0.0010 * g["cheekbone"], 0.0130)), 0.030)
        fill = 0.0010 * g["cheek_fill"] + 0.0040 * self.plump - 0.0040 * old
        d = smin(d, E((0.0505, 0.0360, 0.0600), (0.0310 + fill, 0.0215 + fill, 0.0290 + fill)), 0.022)
        if self.plump > 0.3:
            d = smin(d, E((0.036, 0.010, -0.002), (0.034, 0.030, 0.008 + 0.009 * self.plump)), 0.020)          # below the chin
        d = smin(d, E((0.0790, 0.0230, 0.1310), (0.0125 + 0.0022 * (fr - 0.4) + 0.0008 * g["brow"], 0.0270, 0.0085)), 0.014)
        # Eye sockets, then lids stretched over the eyeball.
        d = smax(d, -E((0.0960, 0.0315, 0.1130), (0.0170, 0.0195, 0.0120)), 0.014)
        d = smax(d, -E((0.0900, 0.0150, 0.1130), (0.0080, 0.0050, 0.0120)), 0.008)
        ball = np.sqrt(((q - self.eye) ** 2 * np.array((1, 0.80, 1))).sum(1)) - (EYE_R + 0.0014)
        d = smin(d, ball, 0.0055)
        d = smin(d, E((0.0770, 0.0340, 0.1235 - 0.0015 * old), (0.0085, 0.0190, 0.0045 + 0.0008 * old)), 0.007)  # fold above the lid
        d = smin(d, E((0.0745, 0.0320, 0.0965), (0.0075, 0.0160, 0.0050)), 0.012)                               # below the eye
        # Nose
        ln, wd, br, tip = 0.0022 * g["nose_length"], 1 + 0.085 * g["nose_width"] + 0.05 * (fr - 0.5), 0.0014 * g["nose_bridge"], g["nose_tip"]
        d = smin(d, cone(q, (0.0835 + br, 0, 0.1210), (0.0905 + br, 0, 0.1040), 0.0052, 0.0062), 0.014)
        d = smin(d, cone(q, (0.0905 + br, 0, 0.1040), (0.1035, 0, 0.0835 - ln), 0.0062, 0.0078), 0.011)
        d = smin(d, E((0.0945 + br + 0.0011 * g["nose_hump"], 0, 0.1010), (0.0060, 0.0055, 0.0110)), 0.006)
        d = smin(d, E((0.1070, 0.0018, 0.0808 - ln + 0.0009 * tip), (0.0092, 0.0078 * wd, 0.0074)), 0.006)
        d = smin(d, E((0.0955, 0.0120 * wd, 0.0764 - ln), (0.0104, 0.0054 + 0.0005 * g["nostrils"], 0.0064 + 0.0005 * g["nostrils"])), 0.0050)
        d = smax(d, -E((0.0925, 0.0195 * wd, 0.0770 - ln), (0.0060, 0.0030, 0.0070)), 0.004)                    # groove behind the wing
        d = smax(d, -E((0.1010, 0.0066 * wd, 0.0684 - ln), (0.0066, 0.0034, 0.0052)), 0.0022)                    # nostril
        # Mouth
        d = smin(d, E((0.0780, 0, 0.0480), (0.0190, 0.0300, 0.0190)), 0.014)
        f = self.full
        d = smax(d, -E((0.1055, 0.0, 0.0620), (0.0060, 0.0024, 0.0080)), 0.004)                                 # philtrum
        d = smin(d, E((0.0925, 0.0062, MOUTH_Z + 0.0044 * f), (0.0074, 0.0150, 0.0042 * f)), 0.0050)
        d = smin(d, E((0.0905, 0.0040, MOUTH_Z - 0.0048 * f), (0.0084 + 0.0004 * g["lower_lip"], 0.0145, (0.0052 + 0.0004 * g["lower_lip"]) * f)), 0.0050)
        d = smax(d, -E((0.1050, 0, 0.0290), (0.0110, 0.0170, 0.0050)), 0.012)                                   # above the chin
        d = smax(d, -E((0.0900, self.half + 0.0045, MOUTH_Z - 0.001), (0.0055, 0.0060, 0.0080)), 0.012)                             # corners
        d = smax(d, -E((-0.002, 0.0860, 0.1300), (0.0260, 0.0120, 0.0260)), 0.026)                              # temple
        # Neck
        bd = self.body
        s, thick = self.scale, bd.lean ** 0.5 * bd.k / self.scale * (0.83 + 0.17 * fr) + 0.05 * self.plump
        a, b = self.local((-0.028 * bd.k, 0, 0.826 * bd.h)), np.array((-0.018, 0, 0.060))
        neck = cone(q * np.array((1, 1.0, 1)), a, b, 0.0600 * thick, 0.0545 * thick)
        neck = smin(neck, cone(q, (0.004, 0.046, 0.055), self.local((0.030 * bd.k, 0.012 * bd.k, 0.826 * bd.h)), 0.010, 0.010 * thick), 0.014)
        if fr > 0.55:
            neck = smin(neck, E((0.036, 0, -0.030), (0.0085, 0.0070, 0.0110)), 0.010)
        return smin(d, neck, 0.016)

    def relief(self, p):
        """Fine forms added along the normal after projection, in metres: folds and lines that deepen with age."""
        x, y, z = p[:, 0], np.abs(p[:, 1]), p[:, 2]
        old = self.old
        front = smooth(0.02, 0.05, x)
        out = np.zeros(len(p))
        # Nose to mouth fold: a curved groove with a soft pad outside it.
        zz = np.clip((0.076 - z) / 0.034, 0, 1)
        line = 0.0165 + 0.0145 * zz ** 0.8
        within = smooth(0.079, 0.072, z) * smooth(0.036, 0.046, z)
        out -= front * within * (0.0003 + 0.0016 * old) * bump(y, line, 0.0045)
        out += front * within * (0.0002 + 0.0012 * old) * bump(y, line + 0.0080, 0.0060)
        if old > 0.05:
            wave = np.sin((z + 0.0025 * np.cos(y * 60)) * 2 * math.pi / 0.0085)
            out -= old * 0.0005 * front * smooth(0.045, 0.030, y) * smooth(0.142, 0.150, z) * smooth(0.180, 0.168, z) * np.maximum(0, wave) ** 2
            r = np.hypot(y - 0.0318, z - 0.1115)
            out -= old * 0.0009 * bump(r, 0.0205, 0.0040) * (z < 0.108) * front                          # below the eye
            out -= old * 0.0016 * front * bump(y, 0.030 - 0.10 * (z - 0.030), 0.0045) * smooth(0.040, 0.034, z) * smooth(0.010, 0.020, z)
            out -= old * 0.0032 * bump(y, 0.054, 0.016) * bump(z, 0.066, 0.022) * smooth(0.0, 0.03, x)    # hollow cheek
        return out

    # --- topology ---------------------------------------------------------------------------------------------------------------------
    #: v, origin x, origin z, elevation at the front and at the back in degrees
    ROWS = np.array([(0, -0.008, 0.118, 90, 90), (0.06, -0.008, 0.118, 72, 72), (0.24, -0.006, 0.118, 22, 24), (0.32, 0.0, 0.118, 4, 4), (0.62, 0.0, 0.046, -2, 0), (0.71, 0.0, 0.026, -12, -8), (0.78, 0.0, 0.022, -38, -14), (0.84, -0.004, 0.010, -46, -14), (0.89, -0.012, -0.018, -20, -10), (1.0, -0.022, -0.072, -8, -4)])
    FRONT = 0.40

    def rays(self, s, v):
        """Origin and direction for grid parameters: `s` runs from -1 to 1 around the head with 0 at the front, `v` from crown to neck."""
        az = math.pi * (self.FRONT * s + (1 - self.FRONT) * s ** 3)
        r = self.ROWS
        ox, oz, ef, eb = (np.interp(v, r[:, 0], r[:, i]) for i in (1, 2, 3, 4))
        t = (1 + np.cos(az)) / 2
        t = t * t * (3 - 2 * t)
        el = np.radians(eb + (ef - eb) * t)
        d = np.stack((np.cos(az) * np.cos(el), np.sin(az) * np.cos(el), np.sin(el)), -1)
        return np.stack((ox, 0 * ox, oz), -1), d

    def uv(self, p):
        """Texture coordinates from position: around the head with extra room for the face, and by height."""
        az = np.arctan2(p[:, 1], p[:, 0])
        s = np.linspace(-1, 1, 801)
        u = np.interp(az, math.pi * (self.FRONT * s + (1 - self.FRONT) * s ** 3), s)
        v = np.interp(p[:, 2], (-0.10, -0.01, 0.16, 0.232), (0.0, 0.14, 0.90, 1.0))
        return np.stack(((u + 1) / 2, v), 1)

    def lid(self, phi):
        """Edge of the eyelids on the left eye. phi = 0 at the outer corner, pi at the inner."""
        c, s = np.cos(phi), np.sin(phi)
        w = 0.0148 * (0.94 + 0.06 * self.open)
        up, low = 0.0047 * self.open, 0.0047 * self.open
        rise = np.where(s > 0, up * np.abs(s) ** 0.85 * (1 - 0.14 * c), -low * np.abs(s) ** 0.95 * (1 + 0.16 * c))
        y = w * c
        z = rise + (0.0011 + 0.0009 * self.g["eye_tilt"]) * c - 0.0012 * smooth(0.75, 1, -c) - 0.0006 * self.old * (c > 0) * c
        r = EYE_R + 0.0009
        x = np.sqrt(np.maximum(r * r - (0.74 * y) ** 2 - z * z, 1e-9))
        return self.eye + np.stack((x, y, z), -1)

    def mouth_line(self, c):
        """Height where the lips meet; c runs from 0 in the middle to 1 at the corners."""
        return MOUTH_Z + 0.0006 * np.cos(c * math.pi) - 0.0003 - 0.0010 * self.old * c * c

    def lip(self, phi, edge):
        """edge 1 is the border of the lips, 0 the line where they meet. phi = 0 at the left corner."""
        c, s = np.cos(phi), np.sin(phi)
        y = self.half * (1 - 0.02 * (1 - edge)) * c
        f = self.full
        up = 0.0088 * f * np.abs(s) ** 1.15 * (1 - 0.20 * bump(y, 0, 0.0030) + 0.08 * bump(np.abs(y), 0.0062, 0.004))
        low = -0.0098 * f * np.abs(s) ** 1.0
        z = self.mouth_line(c) + np.where(s >= 0, up * edge + 0.00012 * np.abs(s), low * edge - 0.00012 * np.abs(s))
        return y, z

    def build(self, lod):
        """Head skin as a Mesh in local units, plus tags used for blend shapes."""
        cols, rows = ((96, 88), (52, 42), (30, 30))[lod]
        s = -1 + 2 * np.arange(cols) / cols
        v = np.interp(np.linspace(0, 1, rows + 1), (0, 0.18, 0.80, 0.90, 1), (0, 0.24, 0.72, 0.84, 1))[1:]
        S, V = np.meshgrid(s, v)
        o, d = self.rays(S.ravel(), V.ravel())
        r = cast(self.field, o, d, 0.17, samples=26)
        p = o + d * r[:, None]
        p = p.reshape(rows, cols, 3)
        # Even out the grid along the surface, mostly where rays strike at a shallow angle, then return to the surface.
        for _ in range((5, 3, 1)[lod]):
            q = p.copy()
            q[1:-1] = (np.roll(p, 1, 1)[1:-1] + np.roll(p, -1, 1)[1:-1] + p[:-2] + p[2:]) / 4
            strength = 0.5 * (smooth(0.10, 0.60, V))[..., None]
            moved = settle(self.field, (p + (q - p) * strength).reshape(-1, 3), 2).reshape(rows, cols, 3)
            p = moved
        p[:, 0, 1] = 0
        p[:, cols // 2, 1] = 0

        verts = [tuple(x) for x in p.reshape(-1, 3)]
        faces, roles = [], []
        crown = len(verts)
        verts.append(tuple(self.world_top()))
        at = lambda i, j: i * cols + j % cols
        cut = np.zeros((rows - 1, cols), bool)
        patches = []
        if lod < 2:
            mid = cols // 2
            boxes = [("eye", 0.0090, 0.0535, 0.0975, 0.1275), ("mouth", -0.0340, 0.0340, 0.0290, 0.0605)]
            for kind, y0, y1, z0, z1 in boxes:
                centre = self.eye if kind == "eye" else np.array((0.09, 0, MOUTH_Z))
                j = mid + int(np.argmin(np.abs(p[rows // 2, mid:mid + cols // 4, 1] - centre[1])))
                column = p[:, j, 2]
                front = np.arange(rows)[(column < 0.16) & (column > 0.0)]
                i0, i1 = (front[np.argmin(np.abs(column[front] - q))] for q in (z1, z0))
                line = p[(i0 + i1) // 2, mid - cols // 4:mid + cols // 4, 1]
                j0, j1 = (mid - cols // 4 + int(np.argmin(np.abs(line - q))) for q in (y0, y1))
                patches.append((kind, 1, i0, i1, j0, j1))
                cut[i0:i1, j0:j1] = True
                if kind == "eye":
                    patches.append((kind, -1, i0, i1, 2 * mid - j1, 2 * mid - j0))
                    cut[i0:i1, 2 * mid - j1:2 * mid - j0] = True
        for i in range(rows - 1):
            for j in range(cols):
                if not cut[i, j]:
                    faces.append((at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)))
        faces += [(crown, at(0, j), at(0, j + 1)) for j in range(cols)]
        roles = ["face"] * len(faces)
        for kind, side, i0, i1, j0, j1 in patches:
            loop = [at(i0, j) for j in range(j0, j1)] + [at(i, j1) for i in range(i0, i1)] + [at(i1, j) for j in range(j1, j0, -1)] + [at(i, j0) for i in range(i1, i0, -1)]
            rings, ring_roles = self._loops(kind, side, np.array([verts[i] for i in loop]), lod)
            previous = loop
            for ring, role in zip(rings, ring_roles):
                base = len(verts)
                verts += [tuple(x) for x in ring]
                now = list(range(base, base + len(ring)))
                n = len(now)
                faces += [(previous[(k + 1) % n], previous[k], now[k], now[(k + 1) % n]) for k in range(n)]
                roles += [role] * n
                previous = now
            if kind == "mouth":
                faces.append(tuple(previous[::-1]))
                roles.append("mouth_dark")
        p = np.array(verts)
        # Skin faces wind counter-clockwise from outside; confirm with the crown fan rather than by hand.
        n = np.cross(p[at(0, 0)] - p[crown], p[at(0, 1)] - p[crown])
        if n[2] < 0:
            faces = [f[::-1] for f in faces]
        if lod < 2:
            move = self.relief(p)
            g = np.stack([self.field(p + e) - self.field(p - e) for e in np.eye(3) * 4e-4], 1)
            p = p + g / np.maximum(np.linalg.norm(g, axis=1, keepdims=True), 1e-9) * move[:, None]
        uv = self.uv(p)
        corners = []
        for f in faces:
            c = [tuple(uv[i]) for i in f]
            us = [q[0] for q in c]
            if max(us) - min(us) > 0.5:  # the seam at the back of the head
                c = [(a + 1 if a < 0.5 else a, b) for a, b in c]
            corners.append(tuple(c))
        return p, faces, roles, corners

    def world_top(self):
        o, d = self.rays(np.array([0.0]), np.array([0.0]))
        return (o + d * cast(self.field, o, d, 0.17)[:, None])[0]

    def _loops(self, kind, side, rim, lod):
        """Edge loops from the hole in the grid inward to the lid margin or the mouth."""
        q = rim * np.array((1, side, 1))
        if kind == "eye":
            rel = (q - self.eye) / np.array((1, 0.0200, 0.0135))
            phi = np.arctan2(rel[:, 2], rel[:, 1])
            goal = self.lid(phi)
            steps = (0.30, 0.55, 0.75, 0.90) if lod == 0 else (0.42, 0.80)
            rings = [settle(self.field, q + (goal - q) * t, 4) for t in steps]
            rings.append(goal)
            c = self.eye
            inner = goal - c
            r = np.linalg.norm(inner, axis=1, keepdims=True)
            rings.append(c + inner / r * np.minimum(r, EYE_R + 0.0001) - np.array((0.0004, 0, 0)))
            rings.append(c + (goal - c) * np.array((0.55, 1.05, 1.15)))
            roles = ["face"] * (len(steps) + 1) + ["face_wet", "face_wet"]
        else:
            rel = (q - np.array((0, 0, MOUTH_Z))) / np.array((1, self.half * 1.35, 0.0155))
            phi = np.arctan2(rel[:, 2], rel[:, 1])

            def on(edge, sink=0.0):
                y, z = self.lip(phi, edge)
                x = cast(self.field, np.stack((0 * y, y, z), 1), np.broadcast_to((1.0, 0, 0), (len(y), 3)), 0.14, samples=30)
                return np.stack((x - sink, y, z), 1)

            border, line = on(1.0), on(0.0)
            outer = (0.35, 0.65, 0.87) if lod == 0 else (0.55,)
            rings = [settle(self.field, q + (border - q) * t, 4) for t in outer] + [border]
            roles = ["face"] * len(rings)
            for t in ((0.30, 0.60, 0.85) if lod == 0 else (0.86,)):
                rings.append(on(1 - t, 0.0003 * t))
                roles.append("face_lips")
            away = np.sign(np.sin(phi))
            wide = lambda f, dx, dz: line * np.array((1, f, 1)) - np.array((dx, 0, 0)) + np.stack((0 * phi, 0 * phi, away * dz), 1)
            shallow = wide

            def wide(f, dx, dz):
                """Keep the lining behind the skin, which is hollow under the lower lip."""
                q = shallow(f, dx, dz)
                x = cast(self.field, q * np.array((0, 1, 1)), np.broadcast_to((1.0, 0, 0), q.shape), 0.14, samples=30)
                return np.stack((np.minimum(q[:, 0], x - 0.0050), q[:, 1], q[:, 2]), 1)
            rings += [line - np.array((0.0026, 0, 0)), wide(1.00, 0.0050, 0.0100), wide(1.02, 0.0110, 0.0150), wide(0.95, 0.0500, 0.0130)]
            roles += ["mouth_dark"]
            roles += ["face_lips", "mouth_dark", "mouth_dark"]
        return [r * np.array((1, side, 1)) for r in rings], roles

    # --- expression -------------------------------------------------------------------------------------------------------------------
    def shapes(self, lod):
        """Blend shapes as name -> function from local positions to offsets. Names follow the common 52-shape facial capture set."""
        c, half = self.eye, self.half
        z_line = lambda y: self.mouth_line(np.minimum(np.abs(y) / (half * 0.98), 1))
        lower = lambda p: smooth(0.00006, -0.00006, p[:, 2] - z_line(p[:, 1])) * (np.abs(p[:, 1]) < half) + (np.abs(p[:, 1]) >= half) * smooth(0.010, -0.012, p[:, 2] - z_line(p[:, 1]))
        front = lambda p: smooth(0.0, 0.045, p[:, 0])

        def g(p, at, r, side=1):
            q = (p * np.array((1, side, 1)) - np.asarray(at)) / np.asarray(r)
            return np.exp(-(q ** 2).sum(1))

        def move(w, v):
            return w[:, None] * np.asarray(v, float)

        def lids(p, side, up, down):
            """Turn the lids about the eyeball: `up` and `down` are how far each margin closes, 1 being shut."""
            q = p * np.array((1, side, 1)) - c
            across = smooth(0.0210, 0.0135, np.abs(q[:, 1])) * (q[:, 0] > -0.004) * smooth(0.024, 0.018, np.hypot(q[:, 0], q[:, 2]))
            cosine = np.clip(q[:, 1] / 0.0148, -0.98, 0.98)
            phi = np.arccos(cosine)
            top, bottom = self.lid(phi)[:, [0, 2]] - c[[0, 2]], self.lid(-phi)[:, [0, 2]] - c[[0, 2]]
            et, eb = np.arctan2(top[:, 1], top[:, 0]), np.arctan2(bottom[:, 1], bottom[:, 0])
            e = np.arctan2(q[:, 2], q[:, 0])
            meet = eb + (et - eb) * 0.12
            is_up = e > (et + eb) / 2
            wu = np.where(is_up, smooth(1.05, 0.0, np.maximum(0, e - et)), 0)
            wd = np.where(~is_up, smooth(0.80, 0.0, np.maximum(0, eb - e)), 0)
            turn = across * (wu * up * (meet - et) + wd * down * (meet - eb))
            cs, sn = np.cos(turn), np.sin(turn)
            out = np.stack((q[:, 0] * cs - q[:, 2] * sn - q[:, 0], 0 * turn, q[:, 0] * sn + q[:, 2] * cs - q[:, 2]), 1)
            grow = np.where(is_up & (q[:, 0] > 0), across * wu * max(up, 0), 0) * 0.0006
            return out + grow[:, None] * np.array((1, 0, 0))

        def jaw(p, angle=0.30, slide=0.0):
            hinge = np.array((-0.004, 0, 0.088))
            w = lower(p) * smooth(0.100, 0.030, p[:, 2]) * smooth(-0.050, 0.010, p[:, 0]) * smooth(-0.034, -0.004, p[:, 2])
            q = p - hinge
            t = angle * w
            return np.stack((q[:, 0] * np.cos(t) + q[:, 2] * np.sin(t) - q[:, 0], slide * w, -q[:, 0] * np.sin(t) + q[:, 2] * np.cos(t) - q[:, 2]), 1)

        corner = (0.082, half, MOUTH_Z)
        out = {"jawOpen": lambda p: jaw(p), "browInnerUp": lambda p: move(g(p, (0.088, 0, 0.134), (0.04, 0.020, 0.014)), (0.0005, 0, 0.0065)),
               "mouthPucker": lambda p: np.stack((0.0075 * g(p, (0.095, 0, MOUTH_Z), (0.04, 0.020, 0.014)), -0.42 * p[:, 1] * g(p, (0.09, 0, MOUTH_Z), (0.04, 0.030, 0.014)), 0 * p[:, 0]), 1),
               "mouthFunnel": lambda p: np.stack((0.006 * g(p, (0.095, 0, MOUTH_Z), (0.04, 0.020, 0.014)), -0.26 * p[:, 1] * g(p, (0.09, 0, MOUTH_Z), (0.04, 0.030, 0.014)), g(p, (0.095, 0, MOUTH_Z), (0.04, 0.018, 0.012)) * (0.0035 - 0.0085 * lower(p))), 1)}
        for tag, s in (("Left", 1), ("Right", -1)):
            flip = np.array((1, s, 1))
            out[f"eyeBlink{tag}"] = lambda p, s=s, flip=flip: lids(p, s, 1.0, 0.35 / 0.35) * flip
            out[f"mouthSmile{tag}"] = lambda p, s=s, flip=flip: (move(g(p, corner, (0.035, 0.0150, 0.0130), s), (-0.0035, 0.0062, 0.0072)) + move(g(p, (0.068, 0.040, 0.075), (0.03, 0.016, 0.015), s), (0.0030, 0.0012, 0.0035))) * flip
            if lod == 0:
                out[f"eyeWide{tag}"] = lambda p, s=s, flip=flip: lids(p, s, -0.38, -0.12) * flip
                out[f"eyeSquint{tag}"] = lambda p, s=s, flip=flip: (lids(p, s, 0.22, 0.60) + move(g(p, (0.070, 0.036, 0.092), (0.03, 0.018, 0.011), s), (0.0010, 0, 0.0028))) * flip
                out[f"browDown{tag}"] = lambda p, s=s, flip=flip: move(g(p, (0.088, 0.018, 0.132), (0.04, 0.017, 0.012), s), (0.0012, -0.0022, -0.0050)) * flip
                out[f"browOuterUp{tag}"] = lambda p, s=s, flip=flip: move(g(p, (0.075, 0.042, 0.134), (0.04, 0.016, 0.014), s), (0, 0, 0.0065)) * flip
                out[f"mouthFrown{tag}"] = lambda p, s=s, flip=flip: move(g(p, corner, (0.035, 0.0130, 0.0130), s), (-0.0010, 0.0012, -0.0068)) * flip
                out[f"mouthStretch{tag}"] = lambda p, s=s, flip=flip: move(g(p, corner, (0.035, 0.0150, 0.0150), s), (-0.0030, 0.0085, -0.0015)) * flip
                out[f"mouthUpperUp{tag}"] = lambda p, s=s, flip=flip: move(g(p, (0.095, 0.011, 0.052), (0.04, 0.011, 0.011), s) * (1 - lower(p)), (0.0010, 0, 0.0058)) * flip
                out[f"mouthLowerDown{tag}"] = lambda p, s=s, flip=flip: move(g(p, (0.093, 0.011, 0.040), (0.04, 0.011, 0.011), s) * lower(p), (0.0006, 0, -0.0060)) * flip
                out[f"noseSneer{tag}"] = lambda p, s=s, flip=flip: move(g(p, (0.095, 0.014, 0.080), (0.03, 0.010, 0.014), s), (0.0008, 0.0008, 0.0038)) * flip
        if lod == 0:
            out["cheekPuff"] = lambda p: np.sign(p[:, 1:2]) * 0 + sum(move(g(p, (0.060, 0.044, 0.055), (0.030, 0.018, 0.020), s), (0.0040, 0.0085 * s, 0)) for s in (1, -1))
            out["jawLeft"], out["jawRight"] = (lambda p: jaw(p, 0.0, 0.0075)), (lambda p: jaw(p, 0.0, -0.0075))
        return out

    def gaze(self):
        """Offsets for the eyeballs: turn both or one about their centres."""
        def turn(p, side, yaw, pitch):
            c = self.eye * np.array((1, side, 1))
            on = (p[:, 1] * side > 0)[:, None]
            q = p - c
            a, b = math.radians(yaw), math.radians(pitch)
            r = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]]) @ np.array([[math.cos(b), 0, -math.sin(b)], [0, 1, 0], [math.sin(b), 0, math.cos(b)]])
            return (q @ r.T - q) * on
        out = {}
        for tag, s in (("Left", 1), ("Right", -1)):
            out[f"eyeLookUp{tag}"], out[f"eyeLookDown{tag}"] = (lambda p, s=s: turn(p, s, 0, 24)), (lambda p, s=s: turn(p, s, 0, -26))
            out[f"eyeLookIn{tag}"], out[f"eyeLookOut{tag}"] = (lambda p, s=s: turn(p, s, -28 * s, 0)), (lambda p, s=s: turn(p, s, 30 * s, 0))
        return out

    def skew(self, p):
        """Slight asymmetry: nobody's halves match."""
        a = 0.0006 * self.g["asymmetry"] + 0.0004
        q = p.copy()
        n = fbm(np.stack((p[:, 0] * 14 + 3, p[:, 1] * 14, p[:, 2] * 14), 1), self.seed, 2)
        q[:, 1] += a * 1.6 * bump(p[:, 2], 0.065, 0.035) * smooth(0.03, 0.09, p[:, 0])
        q[:, 2] += a * 2.0 * n * smooth(0.02, 0.06, np.abs(p[:, 1])) * smooth(0.02, 0.05, p[:, 0]) * smooth(0.16, 0.14, p[:, 2])
        return q

    # --- parts ------------------------------------------------------------------------------------------------------------------------
    def eyeballs(self, m, lod, tags):
        n, rings = ((24, 11), (14, 6), (8, 3))[lod]
        for side in (1, -1):
            c = self.eye * np.array((1, side, 1))
            verts, uv = [], []
            for i in range(rings + 1):
                a = math.radians(118) * (i / rings) ** 1.15
                for k in range(n):
                    t = 2 * math.pi * k / n
                    r = EYE_R + 0.00055 * float(smooth(0.52, 0.10, a))  # cornea
                    verts.append((c[0] + r * math.cos(a), c[1] + r * math.sin(a) * math.cos(t), c[2] + r * math.sin(a) * math.sin(t)))
                    w = min(1.0, a / math.radians(118))
                    uv.append((0.5 + 0.5 * w * math.cos(t), 0.5 + 0.5 * w * math.sin(t)))
            faces = [(i * n + k, (i + 1) * n + k, (i + 1) * n + (k + 1) % n, i * n + (k + 1) % n) for i in range(1, rings) for k in range(n)]
            faces += [(0 * n, n + k, n + (k + 1) % n) for k in range(n)] + [tuple(range(rings * n, rings * n + n))[::-1]]
            tags.append(("eyes", len(m.verts), len(verts)))
            m.add(verts, faces, "eye", True, "head", uv)

    def ears(self, lod):
        """Relief on an ear-shaped outline: rolled rim, inner ridge, bowl, flap and lobe."""
        out = []
        n, rings = ((36, 11), (18, 5), (8, 2))[lod]
        size = 0.93 + 0.05 * self.g["ears"] + 0.10 * self.old
        for side in (1, -1):
            verts, faces = [], []
            t = 2 * np.pi * np.arange(n) / n
            # Outline in the plane of the ear: a toward the front, b up.
            ow = 0.0172 + 0.0030 * np.sin(t) - 0.0010 * np.cos(t) + 0.0012 * bump(t, 2.3, 0.6)
            oh = 0.0315
            out_a, out_b = ow * np.cos(t) - 0.0030 * np.sin(t), oh * np.sin(t)
            for face in (1, 0):
                for i in range(rings + 1):
                    r = 1 - i / rings
                    a, b = out_a * r * size, out_b * r * size
                    ang = np.where(b >= 0, 1.0, 0.0)
                    back = smooth(0.35, -0.55, np.cos(t))                  # strongest along the outer edge
                    lobe = smooth(-0.55, -0.80, np.sin(t) * 1.0)
                    if face:
                        rim = 0.0040 * bump(r, 0.90, 0.10) * (0.35 + 0.65 * np.maximum(back, smooth(0.4, 0.9, np.sin(t)))) * (1 - lobe)
                        groove = -0.0022 * bump(r, 0.70, 0.10) * np.maximum(back, 0.2) * (1 - lobe)
                        ridge = 0.0032 * bump(r, 0.48, 0.12) * back * (1 - lobe)
                        bowl = -0.0085 * smooth(0.42, 0.10, np.hypot((a - 0.0025) / 0.019, (b + 0.0035) / 0.024))
                        flap = 0.0030 * np.exp(-(((a - 0.0125) / 0.0035) ** 2 + ((b + 0.004) / 0.0065) ** 2))
                        w = 0.0050 + rim + groove + ridge + bowl + flap + 0.0020 * lobe * r
                        w = np.where(r > 0.985, 0.0036, w)
                    else:
                        w = np.full(n, 0.0010 - 0.0075 * (1 - r) ** 0.8)
                    flare = 0.35 + 0.03 * self.g["ears"]                      # the outer edge stands away from the skull
                    off = -(a - 0.012) * math.sin(flare)
                    fore = a * math.cos(flare)
                    tilt = 0.17
                    fx, fz = fore * math.cos(tilt) + b * -math.sin(tilt), b * math.cos(tilt) + fore * math.sin(tilt)
                    x0, z0 = -0.0060, 0.0985
                    y0 = 0.0685 * (1 + 0.022 * self.g["face_width"])
                    verts += list(zip(x0 + fx - 0.35 * w * math.sin(flare), side * (y0 + off + w), z0 + fz))
            grid = lambda f, i, k: f * (rings + 1) * n + i * n + k % n
            for f in (0, 1):
                for i in range(rings - 1):
                    for k in range(n):
                        faces.append((grid(f, i, k), grid(f, i, k + 1), grid(f, i + 1, k + 1), grid(f, i + 1, k))[::1 if f == 0 else -1])
                faces.append(tuple(grid(f, rings - 1, k) for k in range(n))[::1 if f == 0 else -1])
            faces += [(grid(0, 0, k), grid(1, 0, k), grid(1, 0, k + 1), grid(0, 0, k + 1)) for k in range(n)]
            out.append((verts, faces))
        return out

    def teeth(self, m, lod, tags):
        """Two arches of simple teeth, gums and a tongue, seen only when the mouth opens."""
        if lod > 0:
            return
        for upper in (True, False):
            pts, nn = [], 40
            for k in range(nn + 1):
                t = -1 + 2 * k / nn
                a = t * 1.25
                pts.append(((0.0565 if upper else 0.0525) + 0.0275 * math.cos(a), 0.0225 * math.sin(a), abs(math.sin(t * 7 * math.pi / 1.0 + (0 if upper else 0.5)))))
            z0 = MOUTH_Z + 0.0085 if upper else MOUTH_Z - 0.0090
            z1 = MOUTH_Z - 0.0032 if upper else MOUTH_Z - 0.0014  # the upper arch overlaps the lower one
            rings = []
            for x, y, notch in pts:
                e = z1 + (0.0007 if upper else -0.0007) * (1 - min(1, notch * 3))
                inn = 0.0045 * (1 if x > 0.06 else 0.8)
                rings.append([(x, y, z0), (x + 0.0006, y, (z0 + e) / 2), (x - 0.0002, y, e), (x - inn * 0.6, y * 0.94, e), (x - inn, y * 0.86, z0)])
            tags.append(("upper_teeth" if upper else "lower_teeth", len(m.verts), len(rings) * 5))
            m.loft(rings, "teeth", bone="head")
        rows = []
        for t in np.linspace(0, 1, 7):
            w = 0.0165 * math.sqrt(max(0.05, 1 - t ** 3))
            rows.append([(0.040 + 0.038 * t, w * math.cos(a), MOUTH_Z - 0.0085 + 0.0045 * math.sin(a) * (1 - 0.4 * t)) for a in np.linspace(0, 2 * math.pi, 10, endpoint=False)])
        tags.append(("lower_teeth", len(m.verts), 70))
        m.loft(rows, "mouth_dark" if lod else "tongue", bone="head")

    def lashes(self, lod):
        """Curved strips along both lid margins: (points, faces), open surfaces."""
        verts, faces = [], []
        n = (18, 9)[lod]
        for side in (1, -1):
            for up in (True, False):
                base = len(verts)
                ph = np.linspace(0.12, math.pi - 0.42, n + 1) * (1 if up else -1)
                edge = self.lid(ph)
                reach = (0.0062 if up else 0.0015) * (1.12 - 0.30 * self.frame) * (0.55 + 0.45 * np.sin(np.abs(ph)))
                for k in range(n + 1):
                    away = np.array((0.80, 0.42 * math.cos(ph[k]), (0.42 if up else -0.45)))
                    curl = np.array((0.25, 0, 0.75 if up else -0.3))
                    for t in (0, 0.55, 1):
                        x = edge[k] + away * reach[k] * t + curl * reach[k] * t * t * 0.5 - np.array((0.0004, 0, 0)) * (t == 0)
                        verts.append((x[0], x[1] * side, x[2]))
                for k in range(n):
                    for t in range(2):
                        a = base + k * 3 + t
                        faces.append((a, a + 3, a + 4, a + 1))
        uv = [((i // 3) * 6 / n, (i % 3) / 2.0) for i in range(len(verts))]
        return verts, faces, uv


def head_parts(bd, seed, lod, over=None):
    """Returns (Head, [Mesh]) in character space."""
    hd = Head(bd, seed, over)
    p, faces, roles, uv = hd.build(lod)
    m = Mesh("head")
    m.add(p, faces, roles, True, None, uv, uv_per_vertex=False)
    tags = [("skin", 0, len(p))]
    m.bones = bd.weights(hd.world(p))
    for verts, fs in hd.ears(lod):
        tags.append(("skin", len(m.verts), len(verts)))
        # Ears borrow plain skin from the temple of the painted face, so that both always match.
        q = np.array(verts)
        side = 1 if q[0, 1] > 0 else -1
        spot = np.stack((0.018 + 0.10 * (q[:, 0] - q[:, 0].mean()), np.full(len(q), side * 0.066), 0.0930 + 0.10 * (q[:, 2] - q[:, 2].mean())), 1)
        m.add(verts, fs, "face", True, "head", [tuple(c) for c in hd.uv(spot)])
    if lod < 2:
        hd.teeth(m, lod, tags)
    if lod < 2:
        hd.eyeballs(m, lod, tags)
    local = np.array(m.verts)
    extra = []
    if lod < 2:
        lv, lf, luv = hd.lashes(lod)
        lash = Mesh("lashes", sheet=True)
        lash.add(lv, lf, "lash", True, "head", luv)
        extra.append((lash, np.array(lv), [("skin", 0, len(lv))]))
    shapes, gaze = hd.shapes(lod) if lod < 2 else {}, hd.gaze() if lod == 0 else {}
    for part, pts, parts in [(m, local, tags)] + extra:
        for name, f in {**shapes, **gaze}.items():
            delta = np.zeros((len(pts), 3))
            for kind, start, count in parts:
                q = pts[start:start + count]
                if part.name == "lashes" and name in shapes:
                    # A lash turns with the lid at its root, or it would lift off when the eye shuts.
                    base = np.repeat(q[::3], 3, axis=0)
                    shift = f(base)
                    c = hd.eye * np.stack((np.ones(count), np.sign(base[:, 1]), np.ones(count)), 1)
                    a, b = base - c, base + shift - c
                    turn = np.arctan2(b[:, 2], b[:, 0]) - np.arctan2(a[:, 2], a[:, 0])
                    r = q - base
                    cs, sn = np.cos(turn), np.sin(turn)
                    delta[start:start + count] = shift + np.stack((r[:, 0] * cs - r[:, 2] * sn, r[:, 1], r[:, 0] * sn + r[:, 2] * cs), 1) - r
                elif kind == "skin" and name in shapes:
                    delta[start:start + count] = f(q)
                elif kind == "eyes" and name in gaze:
                    delta[start:start + count] = f(q)
                elif kind == "lower_teeth" and name.startswith("jaw"):
                    delta[start:start + count] = f(np.broadcast_to((0.07, 0.0, 0.020), q.shape) * 1.0) if name != "jawOpen" else rigid_jaw(q)
            if np.abs(delta).max() > 1e-5:
                part.morphs[name] = delta * hd.scale
        part.verts = [tuple(x) for x in hd.world(hd.skew(pts)).tolist()]
    return hd, [m] + [x[0] for x in extra]


def rigid_jaw(p, angle=0.30 * 0.93):
    q = p - np.array((-0.004, 0, 0.088))
    c, s = math.cos(angle), math.sin(angle)
    return np.stack((q[:, 0] * c + q[:, 2] * s, q[:, 1], -q[:, 0] * s + q[:, 2] * c), 1) - q
