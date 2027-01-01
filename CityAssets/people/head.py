# SPDX-License-Identifier: Apache-2.0
"""Head and neck: the public-domain base (see base.py) shaped by a seeded set of facial traits, with eyeballs, teeth, lashes and blend shapes.

Local axes match the body (X forward, Y left, Z up) with the origin at chin height below the middle of the skull. Sizes are metres for a head
227 mm tall and are scaled at the end. `canon` is where a point lies on the average face: paint and hair refer to it, so they follow every individual face.
"""
from __future__ import annotations

import hashlib
import math
from functools import lru_cache

import numpy as np

from ..core.field import fbm, smooth
from ..core.mesh import Mesh
from . import base

EYE_R = 0.0150
MOUTH_Z = 0.0460
#: heights on the average head of the base, and those that the painted features are described at
HEIGHTS = np.array([(-0.10, -0.10), (0.006, 0.0), (0.0372, 0.0362), (0.0497, MOUTH_Z), (0.0600, 0.0548), (0.0727, 0.0690), (0.1172, 0.1115), (0.1390, 0.1325), (0.1780, 0.1745), (0.2278, 0.2275), (0.30, 0.30)])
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


#: trait -> (target, how much one standard deviation moves it)
TRAITS = {
    "face_width": (("head-scale-horiz", 0.22),), "jaw": (("chin-bones", 0.35),), "chin": (("chin-prominent", 0.30), ("chin-height", 0.18)), "nose_length": (("nose-scale-vert", 0.28),), "nose_width": (("nose-scale-horiz", 0.22), ("nose-width3", 0.25)),
    "nose_bridge": (("nose-width1", 0.35),), "nose_tip": (("nose-point-width", 0.35),), "lips": (("mouth-lowerlip-volume", 0.30), ("mouth-upperlip-volume", 0.30)), "mouth_width": (("mouth-scale-horiz", 0.25),),
    "eye_size": (("eye-scale", 0.22),), "cheekbone": (("cheek-bones", 0.40),), "brow": (("forehead-nubian", -0.25),), "forehead": (("forehead-scale-vert", 0.28), ("forehead-temple", 0.2)), "ears": (("ear-scale", 0.25), ("ear-wing", 0.30)),
    "cheek_fill": (("cheek-volume", 0.40),), "jaw_width": (("chin-width", 0.35),), "nose_hump": (("nose-hump", 0.30),), "nostrils": (("nose-flaring", 0.30),), "lower_lip": (("mouth-lowerlip-height", 0.30),),
    "midface": (("cheek-inner", 0.35),), "asymmetry": (),
}
SIDED = {  # trait -> (target when positive, target when negative, amount)
    "eye_tilt": (("eye-corner2-up", "eye-corner2-down", 0.30),), "eye_spacing": (("eye-trans-out", "eye-trans-in", 0.22),), "eye_depth": (("eye-push1-in", "eye-push1-out", 0.25),), "brow_arch": (("eye-eyefold-up", "eye-eyefold-down", 0.30),),
}
SHAPES = ("oval", "round", "square", "rectangular", "triangular", "invertedtriangular", "diamond")


def canonical(p):
    q = np.array(p, float)
    q[:, 2] = np.interp(q[:, 2], HEIGHTS[:, 0], HEIGHTS[:, 1])
    return q


@lru_cache(maxsize=1)
def average():
    """The average face in the axes its paint is described in."""
    return canonical(base.head_space(base.data().average))


class Head:
    def __init__(self, bd, seed, over=None):
        self.body, self.g = bd, genes(seed, over)
        raw = hashlib.sha256(str(seed).encode()).digest()
        self.seed = int.from_bytes(raw[:4], "little") % 100000
        self.scale = bd.k ** 0.55 * (0.965 + 0.045 * bd.p["frame"])
        self.base = np.array((0.006 * bd.k, 0.0, bd.h - 0.2275 * self.scale))
        self.age = bd.p["age"]
        self.old = float(smooth(30, 78, self.age))
        self.frame = bd.p["frame"]
        d, g = base.data(), self.g
        # The share of each regional average comes from the seed, like every other trait, and never a single one alone.
        share = np.array([0.12 + raw[8 + i] / 255 for i in range(3)]) ** 1.6
        mix = base.build(self.frame, self.old, bd.muscle, float(np.clip(bd.heavy, 0, 1.15)), share / share.sum())
        for name, parts in TRAITS.items():
            for target, amount in parts:
                mix[target] = mix.get(target, 0) + float(np.clip(amount * g[name], -0.8, 0.8))
        for name, parts in SIDED.items():
            for up, down, amount in parts:
                mix[up if g[name] > 0 else down] = min(0.8, amount * abs(g[name]))
        mix["head-" + SHAPES[raw[12] % len(SHAPES)]] = 0.15 + 0.35 * raw[13] / 255
        mix["eye-bag"] = 0.35 * self.old + 0.15 * (raw[14] / 127.5 - 1)
        if self.old > 0.2:
            mix["mouth-laugh-lines-out"] = 0.4 * self.old
        body = d.mix(mix)
        world, _ = base.fit(body, bd.skeleton, bd.h, bd.k, bd.girth, self.world)
        q = self.skew(self.local(world))
        # Whatever the shape of the skull, the crown stays at the person's height.
        brow = HEIGHTS[6, 0]
        q[:, 2] = np.where(q[:, 2] > brow, brow + (q[:, 2] - brow) * (0.2275 - brow) / (q[:, 2].max() - brow), q[:, 2])
        self.all = self.lined(q)
        eye = [self.all[np.unique(d.z[f"eye_{s}"].astype(int))].mean(0) for s in "lr"]
        self.eye = (eye[0] + eye[1] * np.array((1, -1, 1))) / 2
        self.lids = {s: self.all[d.z[f"lid_{s}"].astype(int)] for s in "lr"}
        # The eyeball looks straight ahead through the middle of the opening, and touches the lids from behind.
        mid = self.lid(np.array([np.pi / 2, -np.pi / 2]))[:, 2].mean()
        self.eye[2] = mid - 0.0002
        ring = self.lids["l"] - self.eye
        self.eye[0] += float(np.min(ring[:, 0] - np.sqrt(np.maximum((EYE_R + 0.0002) ** 2 - ring[:, 1] ** 2 - ring[:, 2] ** 2, 0)))) * 0.7
        lips = np.nonzero(d.z["mask_lips"] > 127)[0]
        self.half = float(np.abs(self.all[lips, 1]).max())
        self._field = None

    def world(self, p):
        return np.asarray(p) * self.scale + self.base

    def local(self, p):
        return (np.asarray(p) - self.base) / self.scale

    @property
    def field(self):
        """Signed distance to the head with its ears laid flat, in local units."""
        if self._field is None:
            self._field = base.Lattice(base.without_ears(self.all), base.triangles(base.data().faces), (-0.150, -0.105, -0.125), (0.135, 0.105, 0.240), 0.0045, 0.045)
        return self._field

    # --- surface ----------------------------------------------------------------------------------------------------------------------
    def lid(self, phi):
        """Edge of the eyelids on the left eye. phi = 0 at the outer corner, pi at the inner, positive above."""
        q = self.lids["l"]
        c = (q[np.argmax(q[:, 1])] + q[np.argmin(q[:, 1])]) / 2
        half = np.ptp(q[:, 1]) / 2
        out = []
        for upper in (True, False):
            line = c[2] + (q[:, 1] - c[1]) * (q[np.argmax(q[:, 1]), 2] - q[np.argmin(q[:, 1]), 2]) / (2 * half)
            part = q[(q[:, 2] >= line - 1e-9) if upper else (q[:, 2] <= line + 1e-9)]
            out.append(part[np.argsort(part[:, 1])])
        y = c[1] + half * np.cos(phi)
        pick = lambda part: np.stack((np.interp(y, part[:, 1], part[:, 0]), y, np.interp(y, part[:, 1], part[:, 2])), -1)
        return np.where((np.sin(phi) >= 0)[..., None], pick(out[0]), pick(out[1]))

    def build(self, lod):
        """Head skin in local units: points, faces, roles, texture corners, and which points of the base they are."""
        d = base.data()
        faces, corner = d.z[f"head_faces_{lod}"].astype(int), d.z[f"head_uv_{lod}"].astype(int)
        dark = d.z["head_mouth"].astype(bool) if lod == 0 else np.zeros(len(faces), bool)
        used = np.unique(faces)
        at = np.zeros(len(self.all), int)
        at[used] = np.arange(len(used))
        lips, uv = d.z["mask_lips"] / 255.0, layout(d.texture)
        roles = np.where(dark, "mouth_dark", np.where(lips[faces].mean(1) > 0.55, "face_lips", "face"))
        rim = np.zeros(len(self.all), bool)
        for s in "lr":  # the lining between the edge of the lids and the eyeball
            ring = d.z[f"lid_{s}"].astype(int)
            c = average()[ring].mean(0)
            q = average()[used]
            near = used[(np.abs(q - c) < (0.02, 0.016, 0.010)).all(1)]
            r = average()[ring] - c
            angle = np.arctan2(r[:, 2], r[:, 1])
            order = np.argsort(angle)
            e = average()[near] - c
            edge = np.interp(np.arctan2(e[:, 2], e[:, 1]), angle[order], np.hypot(r[:, 1], r[:, 2])[order], period=2 * math.pi)
            rim[near[(np.hypot(e[:, 1], e[:, 2]) < edge + 2e-4) & (e[:, 0] < r[:, 0].max() + 2e-4)]] = True
        roles[rim[faces].all(1)] = "face_wet"
        return self.all[used], at[faces], roles.tolist(), uv[corner], used

    # --- expression -------------------------------------------------------------------------------------------------------------------
    def moves(self, lod):
        """Blend shapes as name -> movement of every point of the base, in local units. Names follow the common 52-shape facial capture set."""
        d, y = base.data(), average()[:, 1]
        zero = np.zeros_like(d.points)
        t = lambda *names: d.mix({n: 1.0 for n in names}, zero) * base.HEAD_SIZE
        left = smooth(-0.010, 0.010, y)[:, None]
        out = {"jawOpen": t("jawOpen"), "browInnerUp": t("browInnerLeft", "browInnerRight"), "mouthPucker": t("mouthPucker"), "mouthFunnel": t("mouthFunnel"), "eyeBlinkLeft": t("eyeBlinkLeft"), "eyeBlinkRight": t("eyeBlinkRight")}
        split = lambda name, how=1.0: {name + "Left": t(name) * left * how, name + "Right": t(name) * (1 - left) * how}
        out.update(split("mouthSmile"))
        if lod == 0:
            for n in ("eyeWide", "eyeSquint", "browDown", "browOuterUp", "noseSneer"):
                out.update({n + s: t(n + s) for s in ("Left", "Right")})
            for n in ("mouthFrown", "mouthStretch", "mouthUpperUp", "mouthLowerDown"):
                out.update(split(n))
            c = average()
            jaw = out["jawOpen"]
            share = np.clip(np.linalg.norm(jaw, axis=1) / np.linalg.norm(jaw, axis=1).max(), 0, 1)[:, None]
            out["jawLeft"], out["jawRight"] = share * (0, 0.0075, 0), share * (0, -0.0075, 0)
            puff = np.exp(-(((c * (1, 0, 1) + np.abs(c) * (0, 1, 0) - (0.060, 0.044, 0.055)) / (0.030, 0.018, 0.020)) ** 2).sum(1))[:, None]
            out["cheekPuff"] = puff * np.stack((0 * y + 0.0040, 0.0085 * np.sign(y), 0 * y), 1)
        return out

    def shapes(self, lod):
        """Blend shapes as functions of a local position on the skin, for beards and lashes."""
        used = np.unique(base.data().z["head_faces_1"].astype(int))

        def carried(m):
            def f(p):
                p = np.asarray(p)
                out = np.empty_like(p)
                for i in range(0, len(p), 512):
                    r = ((p[i:i + 512, None] - self.all[used][None]) ** 2).sum(-1)
                    k = np.argsort(r, axis=1, kind="stable")[:, :3]
                    w = 1 / (np.take_along_axis(r, k, 1) + 1e-8)
                    out[i:i + 512] = (m[used][k] * (w / w.sum(1, keepdims=True))[..., None]).sum(1)
                return out
            return f
        return {n: carried(m) for n, m in self.moves(lod).items()}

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
        q[:, 1] += a * 1.6 * np.exp(-(((p[:, 2] - 0.065) / 0.035) ** 2)) * smooth(0.03, 0.09, p[:, 0])
        q[:, 2] += a * 2.0 * n * smooth(0.02, 0.06, np.abs(p[:, 1])) * smooth(0.02, 0.05, p[:, 0]) * smooth(0.16, 0.14, p[:, 2])
        return q

    def relief(self, p):
        """Fine forms of age at points of the average face, in metres along x: lines of the forehead, below the eyes and beside the mouth."""
        x, y, z = p[:, 0], np.abs(p[:, 1]), p[:, 2]
        old, front = self.old, smooth(0.02, 0.05, p[:, 0])
        line = 0.0165 + 0.0145 * np.clip((0.076 - z) / 0.034, 0, 1) ** 0.8
        out = -front * smooth(0.079, 0.072, z) * smooth(0.036, 0.046, z) * (0.0002 + 0.0011 * old) * np.exp(-(((y - line) / 0.0045) ** 2))
        wave = np.sin((z + 0.0025 * np.cos(y * 60)) * 2 * math.pi / 0.0105)
        out -= old * 0.0006 * front * smooth(0.045, 0.030, y) * smooth(0.142, 0.150, z) * smooth(0.180, 0.168, z) * np.maximum(0, wave) ** 2
        out -= old * 0.0008 * np.exp(-(((np.hypot(y - 0.0318, z - 0.1115) - 0.0205) / 0.0040) ** 2)) * (z < 0.108) * front
        return out - old * 0.0026 * np.exp(-(((y - 0.054) / 0.016) ** 2) - ((z - 0.066) / 0.022) ** 2) * smooth(0.0, 0.03, x)  # hollow cheek

    def lined(self, p):
        q = p.copy()
        q[:, 0] += self.relief(average()) * (base.data().z["mask_face"] > 127 if "mask_face" in base.data().z else 1.0)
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
                    r = EYE_R + 0.00050 * float(smooth(0.42, 0.10, a))  # cornea
                    verts.append((c[0] + r * math.cos(a), c[1] + r * math.sin(a) * math.cos(t), c[2] + r * math.sin(a) * math.sin(t)))
                    w = min(1.0, a / math.radians(118))
                    uv.append((0.5 + 0.5 * w * math.cos(t), 0.5 + 0.5 * w * math.sin(t)))
            faces = [(i * n + k, (i + 1) * n + k, (i + 1) * n + (k + 1) % n, i * n + (k + 1) % n) for i in range(1, rings) for k in range(n)]
            faces += [(0 * n, n + k, n + (k + 1) % n) for k in range(n)] + [tuple(range(rings * n, rings * n + n))[::-1]]
            tags.append(("eyes", len(m.verts), len(verts)))
            m.add(verts, faces, "eye", True, "head", uv)

    def lashes(self, lod):
        """Curved strips along both lid margins: (points, faces), open surfaces."""
        verts, faces = [], []
        n = (18, 9)[lod]
        for side in (1, -1):
            for up in (True, False):
                start = len(verts)
                ph = np.linspace(0.10, math.pi - 0.42, n + 1) * (1 if up else -1)
                edge = self.lid(ph)
                reach = (0.0074 if up else 0.0024) * (1.12 - 0.30 * self.frame) * (0.55 + 0.45 * np.sin(np.abs(ph)))
                for k in range(n + 1):
                    away = np.array((0.80, 0.42 * math.cos(ph[k]), (0.42 if up else -0.45)))
                    curl = np.array((0.25, 0, 0.75 if up else -0.3))
                    for t in (0, 0.55, 1):
                        x = edge[k] + away * reach[k] * t + curl * reach[k] * t * t * 0.5 - np.array((0.0004, 0, 0)) * (t == 0)
                        verts.append((x[0], x[1] * side, x[2]))
                for k in range(n):
                    for t in range(2):
                        a = start + k * 3 + t
                        faces.append((a, a + 3, a + 4, a + 1))
        uv = [((i // 3) * 6 / n, (i % 3) / 2.0) for i in range(len(verts))]
        return verts, faces, uv


def layout(texture):
    """Texture coordinates of the head: the published layout turned upright, with extra room for the face."""
    x, y = np.clip((texture[:, 1] - 0.147) / 0.673, 0, 1), np.clip((texture[:, 0] - 0.638) / 0.358, 0, 1)
    t = 2 * x - 1
    return np.stack((0.5 + 0.5 * (1.55 * t - 0.55 * t * np.abs(t)), 1 - y ** 1.45), 1)


def head_parts(bd, seed, lod, over=None):
    """Returns (Head, [Mesh]) in character space."""
    hd, d = Head(bd, seed, over), base.data()
    p, faces, roles, uv, used = hd.build(lod)
    m = Mesh("head")
    m.add(p, faces.tolist(), roles, True, None, [tuple(map(tuple, c)) for c in uv.tolist()], uv_per_vertex=False)
    m.bones = bd.weights(hd.world(p))
    carried = [np.asarray(used)]
    if lod == 0:
        for name, role in (("upper_teeth", "teeth"), ("lower_teeth", "teeth"), ("tongue", "tongue")):
            f = d.z[name].astype(int)
            ids = np.unique(f)
            at = np.zeros(len(hd.all), int)
            at[ids] = np.arange(len(ids))
            m.add(hd.all[ids], at[f].tolist(), role, True, "head")
            carried.append(ids)
    moves = hd.moves(lod) if lod < 2 else {}
    skin = np.concatenate(carried)
    delta = {n: [x[skin]] for n, x in moves.items()}
    tags = []
    hd.eyeballs(m, lod, tags)
    balls = np.array(m.verts)[len(skin):]
    gaze = hd.gaze() if lod == 0 else {}
    if lod < 2:
        for n in moves:
            m.morphs[n] = np.concatenate((delta[n][0], np.zeros_like(balls))) * hd.scale
        for n, f in gaze.items():
            m.morphs[n] = np.concatenate((np.zeros((len(skin), 3)), f(balls))) * hd.scale
    m.verts = [tuple(x) for x in hd.world(np.array(m.verts)).tolist()]
    out = [m]
    if lod < 2:
        lv, lf, luv = hd.lashes(lod)
        lash = Mesh("lashes", sheet=True)
        lash.add(lv, lf, "lash", True, "head", luv)
        q = np.array(lv)
        root = np.repeat(q[::3], 3, axis=0)
        c = hd.eye * np.stack((np.ones(len(q)), np.sign(root[:, 1]), np.ones(len(q))), 1)
        for name, f in hd.shapes(lod).items():
            shift = f(root[::3]).repeat(3, axis=0)
            if np.abs(shift).max() < 1e-5:
                continue
            # A lash turns with the lid at its root, or it would lift off when the eye shuts.
            a, b = root - c, root + shift - c
            turn = np.arctan2(b[:, 2], b[:, 0]) - np.arctan2(a[:, 2], a[:, 0])
            r = q - root
            cs, sn = np.cos(turn), np.sin(turn)
            lash.morphs[name] = (shift + np.stack((r[:, 0] * cs - r[:, 2] * sn, r[:, 1], r[:, 0] * sn + r[:, 2] * cs), 1) - r) * hd.scale
        lash.verts = [tuple(x) for x in hd.world(q).tolist()]
        out.append(lash)
    return hd, out
