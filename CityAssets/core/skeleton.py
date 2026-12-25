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

    def bone(self, name, parent, head, tail):
        self.parent[name], self.head[name], self.tail[name] = parent, tuple(map(float, head)), tuple(map(float, tail))

    @staticmethod
    def human(h, shoulders=1.0, hips=1.0):
        s = Skeleton()
        s.bone("root", None, (0, 0, 0), (0.12, 0, 0))
        s.bone("pelvis", "root", (0, 0, 0.535 * h), (0, 0, 0.575 * h))
        s.bone("spine_01", "pelvis", (0, 0, 0.575 * h), (0, 0, 0.635 * h))
        s.bone("spine_02", "spine_01", (0, 0, 0.635 * h), (0, 0, 0.705 * h))
        s.bone("spine_03", "spine_02", (0, 0, 0.705 * h), (0, 0, 0.822 * h))
        s.bone("neck_01", "spine_03", (-0.006 * h, 0, 0.822 * h), (0, 0, 0.872 * h))
        s.bone("head", "neck_01", (0, 0, 0.872 * h), (0, 0, h))
        k = h / 1.75
        droop = math.radians(52)
        for side, y in (("l", 1), ("r", -1)):
            sh = 0.166 * k * shoulders
            s.bone(f"clavicle_{side}", "spine_03", (0, y * 0.02 * k, 0.800 * h), (0, y * sh, 0.786 * h))
            p = np.array((0, y * sh, 0.786 * h))
            d = np.array((0, y * math.cos(droop), -math.sin(droop)))
            e = p + d * 0.168 * h
            w = e + (d + np.array((0.10, 0, 0))) / np.linalg.norm(d + np.array((0.10, 0, 0))) * 0.150 * h
            t = w + d * 0.104 * h
            s.bone(f"upperarm_{side}", f"clavicle_{side}", p, e)
            s.bone(f"lowerarm_{side}", f"upperarm_{side}", e, w)
            s.bone(f"hand_{side}", f"lowerarm_{side}", w, t)
            hy = y * 0.090 * k * hips
            s.bone(f"thigh_{side}", "pelvis", (0, hy, 0.515 * h), (0.006 * k, hy, 0.283 * h))
            s.bone(f"calf_{side}", f"thigh_{side}", (0.006 * k, hy, 0.283 * h), (-0.012 * k, hy, 0.047 * h))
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
        out = np.zeros((len(v), 3))
        for i, w in enumerate(mesh.bones):
            for name, weight in w:
                out[i] += weight * (mats[name] @ v[i])[:3]
        return out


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


def angles(r):
    """Inverse of `rotation`, in degrees."""
    return tuple(math.degrees(a) for a in (math.atan2(r[2, 1], r[2, 2]), -math.asin(max(-1.0, min(1.0, r[2, 0]))), math.atan2(r[1, 0], r[0, 0])))


def unit(v):
    return np.array(v, float) / np.linalg.norm(v)


def axes(x, z):
    """Right-handed frame with X along `x` and Z as close to `z` as possible."""
    x = unit(x)
    y = unit(np.cross(z, x))
    return np.c_[x, y, np.cross(x, y)]


def palm(sk, side):
    """Where and how a held item sits in the rest pose: X along the hand, Z toward the thumb."""
    a, c = np.array(sk.head[f"hand_{side}"]), np.array(sk.tail[f"hand_{side}"])
    f = axes(c - a, (1, 0, 0))
    k = np.linalg.norm(c - a) / 0.182
    return a + (c - a) * 0.52 + f[:, 1] * (0.020 if side == "r" else -0.020) * k, f


def reach(sk, pose):
    """Place hands by two-bone inverse kinematics. `pose['hands']` holds side -> (point, forward, up); points are metres from the middle of
    the shoulders of a 1.75 m person and turn with the chest, so one pose serves every body."""
    k = sk.head["head"][2] / (0.872 * 1.75)
    for side, (point, forward, up) in pose.pop("hands").items():
        m = sk.matrices(pose)
        chest, clav = m["spine_03"], m[f"clavicle_{side}"]
        p, e, w = (np.array(sk.head[f"{b}_{side}"]) for b in ("upperarm", "lowerarm", "hand"))
        grip, rest = palm(sk, side)
        hand = chest[:3, :3] @ axes(forward, up) @ rest.T
        target = (chest @ np.append(np.array((0, 0, sk.head[f"clavicle_{side}"][2])) + np.array(point) * k, 1))[:3] - hand @ (grip - w)
        s = (clav @ np.append(p, 1))[:3]
        a, b = np.linalg.norm(e - p), np.linalg.norm(w - e)
        line = target - s
        d = min(np.linalg.norm(line), (a + b) * 0.995)
        line = unit(line)
        along = (a * a + d * d - b * b) / (2 * d)
        pole = chest[:3, :3] @ np.array((-0.25, 0.75 if side == "l" else -0.75, -1.0))
        pole = unit(pole - line * (pole @ line))
        elbow = s + line * along + pole * math.sqrt(max(0.0, a * a - along * along))
        wrist = s + line * d

        def frame(u, v):  # the elbow bends in one plane only
            return np.c_[unit(u), unit(np.cross(u, v)), unit(np.cross(u, np.cross(u, v)))]

        upper = frame(elbow - s, wrist - elbow) @ frame(e - p, w - e).T
        lower = np.c_[unit(wrist - elbow), unit(np.cross(elbow - s, wrist - elbow)), unit(np.cross(wrist - elbow, np.cross(elbow - s, wrist - elbow)))] @ np.c_[unit(w - e), unit(np.cross(e - p, w - e)), unit(np.cross(w - e, np.cross(e - p, w - e)))].T
        pose[f"upperarm_{side}"] = angles(clav[:3, :3].T @ upper)
        pose[f"lowerarm_{side}"] = angles(upper.T @ lower)
        pose[f"hand_{side}"] = angles(lower.T @ hand)
    return pose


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


def stance(t, bend=8.0):
    """Stable standing position with one foot forward."""
    p = idle(t)
    p.update(thigh_l=(3, -20 - bend, 0), calf_l=(0, 14 + bend, 0), foot_l=(-3, 6, 0), thigh_r=(-5, 10 - bend, 0), calf_r=(0, 10 + bend, 0), foot_r=(5, -20, 0))
    p["head"] = (0, 0, 0)
    return p


def hold(t, grip, forward, support, up=(0, 0, 1), lean=4.0):
    """Two hands on a long item: the right at the grip, the left `support` metres further along."""
    p = stance(t)
    sway = 0.004 * math.sin(2 * math.pi * t)
    g, f = np.array(grip) + (0, 0, sway), unit(forward)
    p["spine_01"], p["spine_02"], p["spine_03"] = (0, lean, 0), (0, lean, 0), (0, 0, 0)
    side = unit(np.cross(up, f))
    p["hands"] = {"r": (g, f, up), "l": (g + f * support + unit(np.cross(f, side)) * 0.022, f * 0.75 - side * 0.62, side * 0.8 + f * 0.5)}
    return p


def ready(t):
    return hold(t, (0.25, -0.13, -0.17), (0.80, 0.30, -0.52), 0.25)


def aim(t):
    p = hold(t, (0.27, -0.105, 0.075), (1, 0.06, 0), 0.25)
    p["head"], p["neck_01"] = (10, 8, 0), (0, 4, 0)
    return p


def present(t):
    """Both hands around a small device held out in front."""
    p = stance(t)
    y = 0.004 * math.sin(2 * math.pi * t)
    p["hands"] = {"r": ((0.44, -0.015, 0.05 + y), (1, 0, 0), (0, 0, 1)), "l": ((0.425, 0.030, 0.030 + y), (0.94, -0.34, 0), (0, 0, 1))}
    p["spine_01"], p["spine_02"] = (0, 4, 0), (0, 4, 0)
    return p


def shield(t):
    p = stance(t, 16)
    p["hands"] = {"l": ((0.36, -0.06, -0.13 + 0.004 * math.sin(2 * math.pi * t)), (0.35, -1, 0.10), (0.1, 0, 1))}
    p["spine_01"], p["spine_02"] = (0, 7, 0), (0, 5, 0)
    return p


def treat(t):
    """Kneeling beside somebody and giving first aid."""
    p = crouch(t)
    press = 0.5 - 0.5 * math.cos(4 * math.pi * t)
    p["spine_01"], p["spine_02"], p["head"] = (0, 24 + 3 * press, 0), (0, 18 + 2 * press, 0), (0, 14, 0)
    p["hands"] = {"r": ((0.36, -0.07, -0.34 - 0.03 * press), (0.75, 0.25, -0.65), (0.6, 0, 0.75)), "l": ((0.36, 0.07, -0.33 + 0.02 * press), (0.75, -0.25, -0.65), (0.6, 0, 0.75))}
    return p


def hurt(t):
    """Down on one knee, holding the side."""
    p = crouch(t)
    b = math.sin(2 * math.pi * t)
    p["spine_01"], p["spine_02"], p["head"] = (0, 26 + 2 * b, 6), (0, 20 + b, 4), (6, 22, 0)
    p["hands"] = {"r": ((0.17, 0.05, -0.24), (0.25, 1, -0.1), (0, 0, 1))}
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
    "ready": (4.0, ready),
    "aim": (4.0, aim),
    "present": (4.0, present),
    "shield": (4.0, shield),
    "treat": (3.2, treat),
    "hurt": (3.0, hurt),
}


def grounded(sk, name, t, flight=True):
    """Pose at phase t with the pelvis moved so that the lowest point of either shoe touches the ground."""
    seconds, f = ANIMATIONS[name]
    pose = f(t % 1.0)
    if "hands" in pose:
        reach(sk, pose)
    mats = sk.matrices(pose)
    k = sk.head["head"][2] / (0.872 * 1.75)
    low = min((mats[f"{b}_{s}"] @ np.array((x * k, sk.head[f"foot_{s}"][1], z, 1)))[2] for s in "lr" for b, pts in (("foot", ((-0.075, 0), (0.09, 0))), ("ball", ((0.10, 0), (0.185, 0.01)))) for x, z in pts)
    hop = 0.0
    if flight and name == "run":  # short airborne phase after each push-off
        hop = 0.045 * max(0.0, math.sin(4 * math.pi * (t - 0.42))) * k
    pose["offset"] = (0, 0, -low + hop)
    return pose
