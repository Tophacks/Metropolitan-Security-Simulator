# SPDX-License-Identifier: Apache-2.0
"""Blender-free mesh builder.

Geometry is plain vertices and faces, each face tagged with a material *role* such as ``paint`` or ``glass``. Keeping this layer free of
Blender makes generators fast to test and lets a digest identify an asset's exact geometry.
"""
from __future__ import annotations

import hashlib
import math
from collections import defaultdict
from dataclasses import dataclass, field

import numpy as np


@dataclass
class Mesh:
    name: str
    verts: list = field(default_factory=list)
    faces: list = field(default_factory=list)
    roles: list = field(default_factory=list)
    smooth: list = field(default_factory=list)
    bones: list = field(default_factory=list)  # per vertex: tuple of (bone, weight); empty for rigid meshes
    uvs: list = field(default_factory=list)     # per face: tuple of (u, v) per corner, or None for box projection; empty if unused
    morphs: dict = field(default_factory=dict)  # blend shape name -> (vertex count, 3) array of offsets
    shading: list = field(default_factory=list) # per vertex, optional: overrides shading, so that hair cards light like the mass they belong to
    sheet: bool = False                         # open surfaces such as hair cards: winding and volume are not judged

    # --- building -----------------------------------------------------------------------------------------------------------------
    def add(self, verts, faces, role, smooth=False, bone=None, uv=None, uv_per_vertex=True):
        """Append a part. `role` is one name or one per face; `bone` is None, a bone name or a weight list per vertex.
        `uv` is one (u, v) per vertex, or with uv_per_vertex=False one tuple of corners per face."""
        base = len(self.verts)
        self.verts.extend((float(x), float(y), float(z)) for x, y, z in verts)
        self.faces.extend(tuple(base + i for i in f) for f in faces)
        self.roles.extend([role] * len(faces) if isinstance(role, str) else role)
        self.smooth.extend([smooth] * len(faces))
        if self.uvs or uv is not None:
            self.uvs.extend([None] * (len(self.faces) - len(faces) - len(self.uvs)))
            self.uvs.extend([None] * len(faces) if uv is None else [tuple(uv[i] for i in f) for f in faces] if uv_per_vertex else uv)
        if bone is not None:
            self.bones.extend([((bone, 1.0),)] * len(verts) if isinstance(bone, str) else [tuple(b) for b in bone])
        return self

    def box(self, centre, size, role, bevel=0.0, rot_z=0.0, taper=(1.0, 1.0), shift=0.0, bone=None):
        """Box with optional chamfered vertical and top edges. `taper` scales the top in x and y, `shift` moves the top in x."""
        cx, cy, cz = centre
        hx, hy, hz = (s / 2 for s in size)
        b = min(bevel, hx * 0.9, hy * 0.9, hz * 0.9)

        def ring(x, y, z, cut):
            if cut <= 0:
                return [(x, y, z), (-x, y, z), (-x, -y, z), (x, -y, z)]
            return [(x, y - cut, z), (x - cut, y, z), (cut - x, y, z), (-x, y - cut, z), (-x, cut - y, z), (cut - x, -y, z), (x - cut, -y, z), (x, cut - y, z)]

        tx, ty = taper
        rings = [ring(hx, hy, -hz, b)]
        if b > 0:
            rings.append(ring(hx * tx, hy * ty, hz - b, b))
            rings.append(ring(hx * tx - b, hy * ty - b, hz, b * 0.4))
        else:
            rings.append(ring(hx * tx, hy * ty, hz, 0))
        c, s = math.cos(rot_z), math.sin(rot_z)
        out = []
        for r in rings:
            for x, y, z in r:
                x += shift * (z + hz) / (2 * hz)
                out.append((cx + x * c - y * s, cy + x * s + y * c, cz + z))
        return self._stack(out, len(rings[0]), len(rings), role, False, bone)

    def _stack(self, verts, n, count, role, smooth, bone=None):
        faces = [tuple(range(n))[::-1], tuple(range((count - 1) * n, count * n))]
        for k in range(count - 1):
            for i in range(n):
                j = (i + 1) % n
                faces.append((k * n + i, k * n + j, (k + 1) * n + j, (k + 1) * n + i))
        return self.add(verts, faces, role, smooth, bone)

    def cylinder(self, a, b, radius, role, segments=16, radius_b=None, smooth=True, bone=None):
        """Capped cylinder or cone frustum from point `a` to point `b`."""
        a, b = np.array(a, float), np.array(b, float)
        axis = (b - a) / np.linalg.norm(b - a)
        u = np.cross(axis, (0, 0, 1) if abs(axis[2]) < 0.9 else (1, 0, 0))
        u /= np.linalg.norm(u)
        v = np.cross(axis, u)
        verts = []
        for p, r in ((a, radius), (b, radius if radius_b is None else radius_b)):
            for i in range(segments):
                t = 2 * math.pi * i / segments
                verts.append(p + r * (math.cos(t) * u + math.sin(t) * v))
        faces = [tuple(range(segments))[::-1], tuple(range(segments, 2 * segments))]
        start = len(self.smooth)
        faces += [(i, (i + 1) % segments, segments + (i + 1) % segments, segments + i) for i in range(segments)]
        self.add(verts, faces, role, smooth, bone)
        self.smooth[start:start + 2] = [False, False]
        return self

    def loft(self, rings, role, smooth=True, bone=None, caps=(True, True)):
        """Skin a list of closed rings with the same number of points and cap the ends that are wanted. `role` may be a function (ring, point)."""
        n = len(rings[0])
        verts = [p for r in rings for p in r]
        faces, roles = [], []
        pick = role if callable(role) else (lambda k, i: role)
        for k in range(len(rings) - 1):
            for i in range(n):
                j = (i + 1) % n
                faces.append((k * n + i, k * n + j, (k + 1) * n + j, (k + 1) * n + i))
                roles.append(pick(k, i))
        ends = [(tuple(range(n))[::-1], -1), (tuple(range((len(rings) - 1) * n, len(rings) * n)), len(rings) - 1)]
        faces += [f for (f, _), wanted in zip(ends, caps) if wanted]
        roles += [pick(k, 0) for (_, k), wanted in zip(ends, caps) if wanted]
        start = len(self.smooth)
        self.add(verts, faces, roles, smooth, bone)
        self.smooth[start + len(faces) - sum(caps):] = [False] * sum(caps)
        return self

    def prism(self, outline, z0, z1, role):
        """Vertical extrusion of a counter-clockwise convex outline of (x, y) points."""
        n = len(outline)
        return self._stack([(x, y, z0) for x, y in outline] + [(x, y, z1) for x, y in outline], n, 2, role, False)

    def beam(self, a, b, width, role, height=None):
        """Square bar between two points."""
        a, b = np.array(a, float), np.array(b, float)
        axis = (b - a) / np.linalg.norm(b - a)
        side = np.cross(axis, (0, 0, 1) if abs(axis[2]) < 0.99 else (0, 1, 0))
        side /= np.linalg.norm(side)
        up = np.cross(side, axis)
        s, h = side * width / 2, up * (height or width) / 2
        return self._stack([p + d for p in (a, b) for d in (s + h, -s + h, -s - h, s - h)], 4, 2, role, False)

    # --- measuring ----------------------------------------------------------------------------------------------------------------
    def cleaned(self, tolerance=1e-5):
        """Merge coincident points inside each face, drop faces that collapse, then drop unused vertices. Winding is made outward."""
        v = np.array(self.verts)
        faces, roles, smooth, uvs = [], [], [], []
        for f, r, s, uv in zip(self.faces, self.roles, self.smooth, self.uvs or [None] * len(self.faces)):
            corners = [k for k, i in enumerate(f) if any(abs(a - b) > tolerance for a, b in zip(self.verts[i], self.verts[f[k - 1]]))]
            kept = [f[k] for k in corners]
            if len(kept) < 3:
                continue
            if len(kept) != len(f) or len(f) > 4 or not s:
                p = v[kept]
                e = p - p[0]
                area = np.array([(e[1:-1, a] * e[2:, b] - e[1:-1, b] * e[2:, a]).sum() for a, b in ((1, 2), (2, 0), (0, 1))])
                if np.abs(area).max() < 1e-9:
                    continue
            faces.append(tuple(kept)), roles.append(r), smooth.append(s), uvs.append(uv and tuple(uv[k] for k in corners))
        used = sorted({i for f in faces for i in f})
        remap = {old: new for new, old in enumerate(used)}
        out = Mesh(self.name, [self.verts[i] for i in used], [tuple(remap[i] for i in f) for f in faces], roles, smooth,
                   [self.bones[i] for i in used] if self.bones else [],
                   uvs if self.uvs else [], {n: d[used] for n, d in self.morphs.items()}, [self.shading[i] for i in used] if self.shading else [], self.sheet)
        if not self.sheet:
            out._orient()
        return out

    def islands(self):
        """Connected components as lists of face indices."""
        parent = list(range(len(self.verts)))

        def find(i):
            while parent[i] != i:
                parent[i] = parent[parent[i]]
                i = parent[i]
            return i

        for f in self.faces:
            for i in f[1:]:
                parent[find(i)] = find(f[0])
        groups = defaultdict(list)
        for k, f in enumerate(self.faces):
            groups[find(f[0])].append(k)
        return list(groups.values())

    def _face_volumes(self):
        """Signed volume of the cone from the origin to each face. Summing over a closed surface gives the enclosed volume."""
        v = np.array(self.verts)
        owner = [k for k, f in enumerate(self.faces) for _ in range(len(f) - 2)]
        tri = np.array([(f[0], f[i], f[i + 1]) for f in self.faces for i in range(1, len(f) - 1)])
        cone = np.einsum("ij,ij->i", v[tri[:, 0]], np.cross(v[tri[:, 1]], v[tri[:, 2]])) / 6
        return np.bincount(owner, cone, len(self.faces))

    def signed_volume(self):
        return float(self._face_volumes().sum())

    def _orient(self):
        volumes = self._face_volumes()
        for group in self.islands():
            if volumes[group].sum() < 0:
                for k in group:
                    self.faces[k] = self.faces[k][::-1]
                    if self.uvs and self.uvs[k]:
                        self.uvs[k] = self.uvs[k][::-1]

    def triangles(self):
        return sum(len(f) - 2 for f in self.faces)

    def bounds(self):
        v = np.array(self.verts)
        return v.min(axis=0), v.max(axis=0)

    def digest(self):
        """Identifies geometry, roles and weights. Coordinates are rounded to 0.01 mm to absorb floating-point noise."""
        h = hashlib.sha256()
        h.update(np.round(np.array(self.verts) * 1e5).astype("<i8").tobytes())
        for f, r in zip(self.faces, self.roles):
            h.update(repr((f, r)).encode())
        for b in self.bones:
            h.update(repr([(n, round(w, 4)) for n, w in b]).encode())
        if self.uvs:
            h.update(np.round(np.array([c for uv in self.uvs if uv for c in uv]) * 1e5).astype("<i8").tobytes())
        if self.shading:
            h.update(np.round(np.array(self.shading) * 1e3).astype("<i8").tobytes())
        for name in sorted(self.morphs):
            h.update(name.encode() + np.round(self.morphs[name] * 1e5).astype("<i8").tobytes())
        return h.hexdigest()[:16]


@dataclass
class Asset:
    """One generated asset at one level of detail."""
    id: str
    lod: int
    parts: list                                    # Mesh objects; wheels, rotors and doors are separate parts so that they can move
    pivots: dict = field(default_factory=dict)     # part name -> origin
    sockets: dict = field(default_factory=dict)    # attachment points for the engine
    mounts: dict = field(default_factory=dict)     # attachment points that follow a bone: name -> (bone, position, 3x3 axes, scale)
    livery: dict = field(default_factory=dict)     # role -> finish name
    skeleton: object = None
    images: dict = field(default_factory=dict)     # image name -> function returning an (h, w, 3 or 4) array of 0..1 sRGB values; painted on demand
    facts: dict = field(default_factory=dict)      # measurements worth reporting

    def triangles(self):
        return sum(p.triangles() for p in self.parts)

    def bounds(self):
        """Extent of the assembled asset, with moving parts at their pivots."""
        b = [(p.bounds(), np.array(self.pivots.get(p.name, (0, 0, 0)))) for p in self.parts]
        return np.min([x[0] + o for x, o in b], axis=0), np.max([x[1] + o for x, o in b], axis=0)

    def digest(self):
        return hashlib.sha256("".join(p.digest() for p in self.parts).encode()).hexdigest()[:16]


def interpolate(points, x):
    """Monotone cubic interpolation (Fritsch-Carlson) through sorted (x, y) points; flat outside the range."""
    if x <= points[0][0]:
        return points[0][1]
    if x >= points[-1][0]:
        return points[-1][1]
    xs, ys = zip(*points)
    n = len(xs)
    d = [(ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]) for i in range(n - 1)]
    m = [d[0]] + [0.0 if d[i - 1] * d[i] <= 0 else 2 * d[i - 1] * d[i] / (d[i - 1] + d[i]) for i in range(1, n - 1)] + [d[-1]]
    i = max(k for k in range(n - 1) if xs[k] <= x)
    h = xs[i + 1] - xs[i]
    t = (x - xs[i]) / h
    return ((2 * t**3 - 3 * t**2 + 1) * ys[i] + (t**3 - 2 * t**2 + t) * h * m[i] + (3 * t**2 - 2 * t**3) * ys[i + 1] + (t**3 - t**2) * h * m[i + 1])
