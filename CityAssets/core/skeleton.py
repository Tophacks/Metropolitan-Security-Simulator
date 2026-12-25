# SPDX-License-Identifier: Apache-2.0
"""Skeleton and procedural animation, computed without Blender so that poses can be tested numerically.

Rotations are given per bone in character space (X forward, Y left, Z up) relative to the parent, starting from the A-pose the mesh is
built in. A negative turn about Y lifts a leg or arm forward.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np


@dataclass
class Skeleton:
    parent: dict = field(default_factory=dict)
    head: dict = field(default_factory=dict)
    tail: dict = field(default_factory=dict)
    clearance: float = 0.0  # extra degrees between arm and body in the clips, for wide hips

    def bone(self, name, parent, head, tail):
        self.parent[name], self.head[name], self.tail[name] = parent, tuple(map(float, head)), tuple(map(float, tail))

    @staticmethod
    def human(h, shoulders=1.0, hips=1.0):
        """Fifty-three bones named like the Unreal mannequin, in an A-pose. Fractions of stature follow Drillis and Contini (1966)."""
        s = Skeleton()
        k = h / 1.75
        s.bone("root", None, (0, 0, 0), (0.12, 0, 0))
        s.bone("pelvis", "root", (0, 0, 0.535 * h), (0, 0, 0.575 * h))
        s.bone("spine_01", "pelvis", (0, 0, 0.575 * h), (0, 0, 0.635 * h))
        s.bone("spine_02", "spine_01", (0, 0, 0.635 * h), (0, 0, 0.705 * h))
        s.bone("spine_03", "spine_02", (0, 0, 0.705 * h), (-0.012 * k, 0, 0.828 * h))
        s.bone("neck_01", "spine_03", (-0.020 * k, 0, 0.828 * h), (-0.004 * k, 0, 0.872 * h))
        s.bone("head", "neck_01", (-0.004 * k, 0, 0.872 * h), (0, 0, h))
        droop = math.radians(52)
        for side, y in (("l", 1), ("r", -1)):
            sh = 0.187 * k * shoulders
            s.bone(f"clavicle_{side}", "spine_03", (0, y * 0.02 * k, 0.808 * h), (0, y * sh, 0.803 * h))
            p = np.array((-0.008 * k, y * sh, 0.803 * h))
            d = np.array((0, y * math.cos(droop), -math.sin(droop)))
            e = p + d * 0.176 * h
            fore = d + np.array((0.10, 0, 0))
            w = e + fore / np.linalg.norm(fore) * 0.146 * h
            s.bone(f"upperarm_{side}", f"clavicle_{side}", p, e)
            s.bone(f"lowerarm_{side}", f"upperarm_{side}", e, w)
            hand(s, side, w, d, 0.108 * h)
            hy = y * 0.090 * k * hips
            s.bone(f"thigh_{side}", "pelvis", (0, hy, 0.520 * h), (0.006 * k, hy, 0.285 * h))
            s.bone(f"calf_{side}", f"thigh_{side}", (0.006 * k, hy, 0.285 * h), (-0.012 * k, hy, 0.047 * h))
            s.bone(f"foot_{side}", f"calf_{side}", (-0.012 * k, hy, 0.047 * h), (0.105 * k, hy, 0.014 * h))
            s.bone(f"ball_{side}", f"foot_{side}", (0.105 * k, hy, 0.014 * h), (0.180 * k, hy, 0.014 * h))
        return s

    def matrices(self, pose):
        """Skinning matrix per bone for a pose {bone: (rx, ry, rz) in degrees, 'offset': (x, y, z)}."""
        out = {}
        for n, p in self.parent.items():
            r = rotation(*pose.get(n, (0, 0, 0)))
            head = np.array(self.head[n])
            m = np.eye(4)
            m[:3, :3] = r
            m[:3, 3] = head - r @ head
            if n == "pelvis":
                m[:3, 3] += np.array(pose.get("offset", (0, 0, 0)))
            out[n] = m if p is None else out[p] @ m
        return out

    def skin(self, mesh, pose):
        mats = self.matrices(pose)
        v = np.c_[np.array(mesh.verts), np.ones(len(mesh.verts))]
        index = {n: i for i, n in enumerate(mats)}
        table = np.stack(list(mats.values()))
        rows = np.array([(i, index[n], x) for i, w in enumerate(mesh.bones) for n, x in w])
        i, b = rows[:, 0].astype(int), rows[:, 1].astype(int)
        out = np.zeros((len(v), 3))
        np.add.at(out, i, rows[:, 2:3] * np.einsum("kij,kj->ki", table[b], v[i])[:, :3])
        return out


#: finger -> (start along the hand, offset toward the thumb, lengths of the three phalanges), as fractions of hand length
FINGERS = {"index": (0.500, 0.125, (0.215, 0.135, 0.100)), "middle": (0.520, 0.020, (0.235, 0.150, 0.105)), "ring": (0.495, -0.085, (0.215, 0.140, 0.100)), "pinky": (0.450, -0.180, (0.170, 0.105, 0.090))}
THUMB = (0.130, 0.150, (0.225, 0.175, 0.140))


def hand(s, side, wrist, d, length):
    """Hand and finger bones. `d` points along the arm; the thumb is toward +X and the palm faces the body."""
    y = 1 if side == "l" else -1
    d = np.asarray(d, float)
    toward = np.array((1.0, 0, 0))
    palm = np.cross(toward, d) * y  # unit vector out of the palm
    s.bone(f"hand_{side}", f"lowerarm_{side}", wrist, wrist + d * length * 0.50)
    for name, (start, across, bones) in FINGERS.items():
        spread = across * 0.20
        a, parent = wrist + (d * start + toward * across) * length, f"hand_{side}"
        for i, ln in enumerate(bones):
            curl = math.radians((9, 26, 34)[i])
            v = d * math.cos(curl) + palm * math.sin(curl) + toward * spread
            b = a + v / np.linalg.norm(v) * ln * length
            s.bone(f"{name}_0{i + 1}_{side}", parent, a, b)
            a, parent = b, f"{name}_0{i + 1}_{side}"
    a, parent = wrist + (d * THUMB[0] + toward * THUMB[1] + palm * 0.04) * length, f"hand_{side}"
    for i, ln in enumerate(THUMB[2]):
        v = d * (0.78, 0.92, 0.96)[i] + toward * (0.44, 0.22, 0.06)[i] + palm * (0.42, 0.34, 0.34)[i]
        b = a + v / np.linalg.norm(v) * ln * length
        s.bone(f"thumb_0{i + 1}_{side}", parent, a, b)
        a, parent = b, f"thumb_0{i + 1}_{side}"


def rotation(rx, ry, rz):
    x, y, z = (math.radians(a) for a in (rx, ry, rz))
    cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
    return np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]) @ np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]]) @ np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])


def curve(t, *keys):
    """Smooth periodic curve through (phase, value) keys."""
    t %= 1.0
    keys = sorted(keys)
    keys = [(keys[-1][0] - 1, keys[-1][1])] + keys + [(keys[0][0] + 1, keys[0][1])]
    for (a, va), (b, vb) in zip(keys, keys[1:]):
        if a <= t <= b:
            u = (t - a) / (b - a)
            return va + (vb - va) * u * u * (3 - 2 * u)
    return keys[0][1]


REST_ARM = 35  # degrees that bring the A-pose arm down beside the body


def arms(pose, swing_l=0.0, swing_r=0.0, elbow_l=12.0, elbow_r=12.0, down=REST_ARM):
    # The swing happens in the lowered position, so turn about Y after dropping the arm about X.
    pose.update(upperarm_l=(-down, swing_l, 0), upperarm_r=(down, swing_r, 0), lowerarm_l=(0, -elbow_l, 0), lowerarm_r=(0, -elbow_r, 0))


def gait(t, stride, knee_swing, knee_stance, elbow, lean, twist, arm, limp=0.0):
    p = {}
    for side, ph in (("l", t), ("r", t + 0.5)):
        s = stride * (1 - (0.45 * limp if side == "r" else 0))
        thigh = curve(ph, (0.0, -s), (0.28, 0.05 * s), (0.55, 0.72 * s), (0.78, -0.50 * s), (0.94, -1.05 * s))
        knee = curve(ph, (0.0, knee_stance * 0.35), (0.14, knee_stance), (0.40, 4), (0.58, knee_swing * 0.55), (0.72, knee_swing), (0.96, 3))
        ankle = curve(ph, (0.0, -0.25 * s), (0.12, 0.10 * s), (0.40, -0.35 * s), (0.57, 0.62 * s), (0.75, 0.0), (0.95, -0.30 * s))
        p[f"thigh_{side}"], p[f"calf_{side}"], p[f"foot_{side}"] = (0, thigh, 0), (0, knee, 0), (0, ankle, 0)
        p[f"ball_{side}"] = (0, curve(ph, (0.0, 0), (0.40, 0), (0.54, -0.9 * s), (0.66, 0), (0.9, 0)), 0)
    w = math.cos(2 * math.pi * t)
    arms(p, arm * w, -arm * w, elbow - 0.4 * arm * w, elbow + 0.4 * arm * w)
    p["pelvis"] = (2.0 * math.sin(2 * math.pi * t) + 5 * limp * math.sin(2 * math.pi * t), lean * 0.25, -twist * w)
    p["spine_01"], p["spine_02"], p["spine_03"] = (0, lean * 0.4, twist * 0.5 * w), (0, lean * 0.35, twist * 0.7 * w), (0, 0, twist * 0.8 * w)
    p["head"] = (0, -lean * 0.7, -twist * w)
    return p


def idle(t):
    b = math.sin(2 * math.pi * t)
    p = {"spine_02": (0, -0.8 * b, 0), "spine_03": (0, -1.0 * b, 0), "head": (0, 1.2 * b, 6 * math.sin(2 * math.pi * t + 1.0)), "thigh_l": (2, -2, 0), "calf_l": (0, 4, 0), "foot_l": (-2, -2, 0), "thigh_r": (-2, -2, 0), "calf_r": (0, 4, 0), "foot_r": (2, -2, 0)}
    arms(p, 1.5 * b, 1.5 * b, 14, 14, REST_ARM - 1 + b)
    return p


def crouch(t):
    p = idle(t)
    for s in "lr":
        p[f"thigh_{s}"], p[f"calf_{s}"], p[f"foot_{s}"] = (0, -88 if s == "l" else -62, 0), (0, 112 if s == "l" else 118, 0), (0, -24 if s == "l" else -56, 0)
    p["spine_01"], p["spine_02"] = (0, 14, 0), (0, 12, 0)
    arms(p, -28, -28, 48, 48)
    return p


def radio(t):
    p = idle(t)
    p["upperarm_r"], p["lowerarm_r"] = (24, -30, 18), (0, -112, 30)
    p["head"] = (6, 8, -8 + 4 * math.sin(2 * math.pi * t))
    return p


def work(t):
    """Two-handed tool swing for repair crews."""
    p = crouch(t)
    for s, bend in (("l", -46), ("r", -40)):
        p[f"thigh_{s}"], p[f"calf_{s}"], p[f"foot_{s}"] = (0, bend, 0), (0, 66, 0), (0, -66 - bend, 0)
    lift = curve(t, (0.0, 0.0), (0.45, 1.0), (0.55, 1.0), (0.72, 0.0))
    p["spine_01"], p["spine_02"] = (0, 22 - 12 * lift, 0), (0, 16 - 10 * lift, 0)
    arms(p, -35 - 45 * lift, -35 - 45 * lift, 40 + 30 * lift, 40 + 30 * lift)
    return p


#: name -> (seconds, pose function)
ANIMATIONS = {
    "idle": (4.0, idle),
    "walk": (1.10, lambda t: gait(t, 25, 58, 13, 16, 3, 5, 20)),
    "run": (0.80, lambda t: gait(t, 35, 80, 28, 82, 11, 9, 36)),
    "limp": (1.45, lambda t: gait(t, 19, 44, 16, 22, 8, 3, 11, limp=1.0)),
    "crouch": (4.0, crouch),
    "radio": (4.0, radio),
    "work": (1.8, work),
}


def grounded(sk, name, t, flight=True):
    """Pose at phase t with the pelvis moved so that the lowest point of either shoe touches the ground."""
    seconds, f = ANIMATIONS[name]
    pose = f(t % 1.0)
    for side, y in (("l", 1), ("r", -1)):
        rx, ry, rz = pose[f"upperarm_{side}"]
        pose[f"upperarm_{side}"] = (rx + y * sk.clearance, ry, rz)
    mats = sk.matrices(pose)
    k = sk.head["head"][2] / (0.872 * 1.75)
    low = min((mats[f"{b}_{s}"] @ np.array((x * k, sk.head[f"foot_{s}"][1], z, 1)))[2] for s in "lr" for b, pts in (("foot", ((-0.075, 0), (0.09, 0))), ("ball", ((0.10, 0), (0.185, 0.01)))) for x, z in pts)
    hop = 0.0
    if flight and name == "run":  # short airborne phase after each push-off
        hop = 0.045 * max(0.0, math.sin(4 * math.pi * (t - 0.42))) * k
    pose["offset"] = (0, 0, -low + hop)
    return pose
