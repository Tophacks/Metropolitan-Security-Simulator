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
        droop = math.radians(DROOP)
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
            r = turned(n, pose.get(n, (0, 0, 0)))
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


DROOP = 52  # degrees below horizontal at which the arms are built


def turned(bone, angles):
    """Rotation of one bone. Forearm angles are given as if the arm hung straight down, so that a turn about Y bends the elbow like a
    hinge; taken in the A-pose they would swing the forearm outward."""
    r = rotation(*angles)
    if bone.startswith("lowerarm_"):
        down = rotation(DROOP - 90 if bone.endswith("_l") else 90 - DROOP, 0, 0)
        return down.T @ r @ down
    return r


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


def legs(pose, thigh, knee, foot=None, side="lr"):
    """Same bend for one or both legs. Unless told otherwise the foot stays level with the ground."""
    for s in side:
        pose[f"thigh_{s}"], pose[f"calf_{s}"], pose[f"foot_{s}"] = (0, thigh, 0), (0, knee, 0), (0, -thigh - knee if foot is None else foot, 0)


def blend(a, b, u):
    return {n: tuple(x + (y - x) * u for x, y in zip(a.get(n, (0, 0, 0)), b.get(n, (0, 0, 0)))) for n in {**a, **b}}


def frames(t, *keys):
    """Ease between whole poses given as (phase, pose). Angles are mixed as numbers, so a full turn can be written as 360 degrees."""
    for (a, pa), (b, pb) in zip(keys, keys[1:]):
        if t <= b:
            u = min(1.0, max(0.0, (t - a) / (b - a)))
            return blend(pa, pb, u * u * (3 - 2 * u))
    return dict(keys[-1][1])


def pose_of(base=None, **bones):
    return {**(base if base is not None else idle(0.0)), **bones}


def crouch_walk(t):
    p = gait(t, 17, 34, 10, 40, 6, 4, 9)
    for s in "lr":
        for bone, turn in (("thigh", -42), ("calf", 72), ("foot", -30)):
            x, y, z = p[f"{bone}_{s}"]
            p[f"{bone}_{s}"] = (x, y + turn, z)
    p["spine_01"], p["spine_02"] = (0, 15, 0), (0, 13, 0)
    p["head"] = (0, -22, 0)
    return p


def jump(t):
    """Push-off: arms thrown up, one knee leading."""
    p = pose_of(spine_01=(0, 4, 0), spine_02=(0, 2, 0), head=(0, -6, 0))
    legs(p, -52 + 8 * t, 74, 18, "l")
    legs(p, 8 - 10 * t, 22 + 14 * t, 38, "r")
    arms(p, -62, -48, 52, 58, REST_ARM - 14)
    return p


def fall(t):
    w = math.sin(2 * math.pi * t)
    p = pose_of(spine_01=(0, 8, 0), head=(0, 10, 0))
    legs(p, -30 + 5 * w, 46 + 6 * w, 14, "l")
    legs(p, -10 - 5 * w, 38 - 6 * w, 20, "r")
    arms(p, -18 + 9 * w, -18 - 9 * w, 34, 34, REST_ARM - 46)
    return p


def land(t):
    low = pose_of(spine_01=(0, 22, 0), spine_02=(0, 16, 0), head=(0, -20, 0))
    legs(low, -78, 104)
    arms(low, -22, -22, 40, 40, REST_ARM - 18)
    return frames(t, (0.0, blend(idle(0.0), low, 0.35)), (0.30, low), (1.0, idle(0.0)))


def dodge(t):
    """Forward roll. The turn is carried by the pelvis; the ground contact keeps the body on the floor."""
    tuck = pose_of(spine_01=(0, 34, 0), spine_02=(0, 34, 0), spine_03=(0, 18, 0), head=(0, 34, 0))
    legs(tuck, -112, 128, 10)
    arms(tuck, -62, -62, 84, 84)
    ready = pose_of(spine_01=(0, 20, 0), spine_02=(0, 16, 0), head=(0, 6, 0))
    legs(ready, -66, 92)
    arms(ready, -58, -58, 34, 34)
    turned = lambda p, a: {**p, "pelvis": (0, a, 0)}
    return frames(t, (0.0, idle(0.0)), (0.16, turned(ready, 34)), (0.40, turned(tuck, 150)), (0.62, turned(tuck, 268)), (0.82, turned(ready, 350)), (1.0, turned(idle(0.0), 360)))


def sit(t):
    b = math.sin(2 * math.pi * t)
    p = {"spine_01": (0, -3, 0), "spine_02": (0, 2 - 0.8 * b, 0), "spine_03": (0, 2 - 0.8 * b, 0), "head": (0, 1 + b, 9 * math.sin(2 * math.pi * t + 0.6))}
    legs(p, -86, 84)
    arms(p, -30, -30, 48, 48)
    return p


def drive(t):
    b = math.sin(2 * math.pi * t)
    p = {"pelvis": (0, -14, 0), "spine_01": (0, -4, 0), "spine_03": (0, 4 - 0.5 * b, 0), "head": (0, 10, 5 * b)}
    legs(p, -62, 58, 4)
    arms(p, -52, -52, 40, 40, REST_ARM - 4)
    return p


def lie(t):
    """On the back, breathing."""
    b = math.sin(2 * math.pi * t)
    p = {"pelvis": (0, -90, 0), "spine_03": (0, -1.5 * b, 0), "head": (0, -6, 14), "thigh_l": (5, -4, 0), "calf_l": (0, 8, 0), "thigh_r": (-5, -22, 0), "calf_r": (0, 40, 0), "foot_l": (0, 24, 0), "foot_r": (0, 10, 0)}
    arms(p, 0, -6, 14, 30, REST_ARM - 24)
    return p


def prone(t):
    p = {"pelvis": (0, 90, 0), "spine_03": (0, -2, 0), "head": (0, -14, 30), "thigh_l": (6, 0, 0), "calf_l": (0, 6, 0), "thigh_r": (-6, 0, 0), "calf_r": (0, 14, 0), "foot_l": (0, 50, 0), "foot_r": (0, 46, 0)}
    arms(p, -28, -20, 60, 52, REST_ARM - 40)
    return p


def kneel():
    p = pose_of(spine_01=(0, 14, 0), spine_02=(0, 12, 0), head=(0, 2, 0))
    legs(p, -92, 98, side="l")
    p["thigh_r"], p["calf_r"], p["foot_r"], p["ball_r"] = (0, -8, 0), (0, 100, 0), (0, -8, 0), (0, -38, 0)
    arms(p, -34, -24, 30, 30)
    return p


def rise_back(t):
    seated = pose_of(pelvis=(0, -28, 0), spine_01=(0, 16, 0), spine_02=(0, 16, 0), head=(0, 6, 0))
    legs(seated, -72, 104, -10)
    arms(seated, 38, 38, 12, 12)
    return frames(t, (0.0, lie(0.0)), (0.36, seated), (0.68, kneel()), (1.0, idle(0.0)))


def rise_front(t):
    fours = pose_of(pelvis=(0, 66, 0), spine_01=(0, 6, 0), spine_02=(0, 4, 0), head=(0, -40, 0))
    legs(fours, -78, 96, 34)
    arms(fours, -74, -74, 10, 10)
    return frames(t, (0.0, prone(0.0)), (0.36, fours), (0.68, kneel()), (1.0, idle(0.0)))


def guard(t):
    b = math.sin(2 * math.pi * t)
    p = pose_of(pelvis=(0, 0, -16), spine_01=(0, 7, 4), spine_02=(0, 6 - b, 4), head=(0, -6, 10))
    legs(p, -26, 34, side="l")
    legs(p, 8, 24, side="r")
    p["upperarm_l"], p["lowerarm_l"], p["upperarm_r"], p["lowerarm_r"] = (-22, -58, 0), (0, -88, 0), (22, -48, 0), (0, -100, 0)
    return p


def strike(t):
    """Broad stage punch: readable from a distance, not a technique."""
    wind = pose_of(guard(0.0), pelvis=(0, 0, -26), spine_02=(0, 2, -12), spine_03=(0, 0, -14))
    wind["upperarm_r"], wind["lowerarm_r"] = (14, 8, 0), (0, -104, 0)
    hit = pose_of(guard(0.0), pelvis=(0, 4, 14), spine_02=(0, 8, 16), spine_03=(0, 0, 18), head=(0, -6, -26))
    hit["upperarm_r"], hit["lowerarm_r"] = (18, -86, 0), (0, -8, 0)
    return frames(t, (0.0, guard(0.0)), (0.22, wind), (0.44, hit), (0.56, hit), (1.0, guard(0.0)))


def shove(t):
    back = pose_of(guard(0.0), spine_01=(0, -4, 0), spine_02=(0, -4, 0))
    arms(back, -34, -34, 104, 104)
    out = pose_of(guard(0.0), pelvis=(0, 10, 0), spine_01=(0, 10, 0), spine_02=(0, 10, 0), head=(0, -14, 0))
    arms(out, -84, -84, 12, 12)
    return frames(t, (0.0, guard(0.0)), (0.30, back), (0.50, out), (0.62, out), (1.0, guard(0.0)))


def pulse(t):
    """One arm levelled with the invented pulse emitter."""
    out = pose_of(guard(0.0), pelvis=(0, 0, -30), spine_02=(0, 0, 10), spine_03=(0, 0, 10), head=(0, 0, 8))
    out["upperarm_l"], out["lowerarm_l"] = (-20, -84, 0), (0, -6, 0)
    kick = pose_of(out, spine_02=(0, -6, 10), upperarm_l=(-20, -100, 0), lowerarm_l=(0, -22, 0))
    return frames(t, (0.0, guard(0.0)), (0.34, out), (0.42, out), (0.52, kick), (1.0, guard(0.0)))


def stagger(t):
    bent = pose_of(pelvis=(0, -8, 8), spine_01=(0, -10, 0), spine_02=(0, -12, 8), spine_03=(0, -6, 8), head=(0, -14, -12))
    legs(bent, -30, 30, 10, "l")
    legs(bent, 12, 26, side="r")
    arms(bent, -36, 14, 40, 24, REST_ARM - 34)
    return frames(t, (0.0, idle(0.0)), (0.26, bent), (1.0, idle(0.0)))


def treat(t):
    p = kneel()
    w = math.sin(2 * math.pi * t)
    p["spine_01"], p["spine_02"], p["head"] = (0, 26, 0), (0, 22 + 2 * w, 0), (0, 10, 0)
    arms(p, -44 + 5 * w, -44 - 5 * w, 24 - 6 * w, 24 + 6 * w)
    return p


def talk(t):
    p = idle(t)
    lift = curve(t, (0.0, 0.0), (0.2, 1.0), (0.45, 0.35), (0.65, 0.9), (0.9, 0.0))
    p["upperarm_r"], p["lowerarm_r"] = (REST_ARM - 6 * lift, -30 * lift, 0), (0, -14 - 70 * lift, 12 * lift)
    p["head"] = (0, 3 * lift, 5 * math.sin(4 * math.pi * t))
    return p


#: name -> (seconds, pose function)
ANIMATIONS = {
    "idle": (4.0, idle),
    "walk": (1.10, lambda t: gait(t, 25, 58, 13, 16, 3, 5, 20)),
    "run": (0.80, lambda t: gait(t, 35, 80, 28, 82, 11, 9, 36)),
    "sprint": (0.62, lambda t: gait(t, 46, 106, 30, 92, 17, 11, 50)),
    "limp": (1.45, lambda t: gait(t, 19, 44, 16, 22, 8, 3, 11, limp=1.0)),
    "crouch": (4.0, crouch),
    "crouch_walk": (1.30, crouch_walk),
    "radio": (4.0, radio),
    "talk": (3.2, talk),
    "work": (1.8, work),
    "fall": (1.2, fall),
    "sit": (5.0, sit),
    "drive": (4.0, drive),
    "lie": (4.0, lie),
    "guard": (1.6, guard),
    "treat": (1.6, treat),
    "jump": (0.40, jump),
    "land": (0.36, land),
    "dodge": (0.70, dodge),
    "strike": (0.60, strike),
    "shove": (0.70, shove),
    "pulse": (0.80, pulse),
    "stagger": (0.60, stagger),
    "rise_back": (1.60, rise_back),
    "rise_front": (1.60, rise_front),
}
#: Played once from start to end; everything else loops.
ONCE = {"jump", "land", "dodge", "strike", "shove", "pulse", "stagger", "rise_back", "rise_front"}
#: Poses in which something other than a shoe can carry the body.
FLOOR = {"lie", "dodge", "rise_back", "rise_front", "treat"}


def supports(sk, mats, whole_body):
    """Heights of the points that can touch the ground, in metres. Limb thickness is that of a body of average build."""
    k = sk.head["head"][2] / (0.872 * 1.75)
    low = [(mats[f"{b}_{s}"] @ np.array((x * k, sk.head[f"foot_{s}"][1], z, 1)))[2] for s in "lr" for b, pts in (("foot", ((-0.075, 0), (0.09, 0))), ("ball", ((0.10, 0), (0.185, 0.01)))) for x, z in pts]
    if whole_body:
        for bone, r in (("pelvis", 0.115), ("spine_02", 0.105), ("spine_03", 0.10), ("neck_01", 0.07), ("calf_l", 0.055), ("calf_r", 0.055), ("lowerarm_l", 0.04), ("lowerarm_r", 0.04), ("hand_l", 0.03), ("hand_r", 0.03)):
            low.append((mats[bone] @ np.array((*sk.head[bone], 1)))[2] - r * k)
        low += [(mats["head"] @ np.array((x * k, 0, z * sk.tail["head"][2], 1)))[2] - 0.02 * k for x, z in ((-0.09, 0.95), (0.08, 0.93), (0, 1.0))]
        low += [(mats["pelvis"] @ np.array((-0.105 * k, y * k, sk.head["pelvis"][2] - 0.10 * k, 1)))[2] for y in (-0.09, 0.09)]  # seat
        low += [(mats[f"hand_{s}"] @ np.array((*sk.tail[f"hand_{s}"], 1)))[2] for s in "lr"]
    return low


def grounded(sk, name, t, flight=True):
    """Pose at phase t with the pelvis moved so that the lowest point of the body touches the ground."""
    seconds, f = ANIMATIONS[name]
    pose = f(t if name in ONCE else t % 1.0)
    low = min(supports(sk, sk.matrices(pose), name in FLOOR))
    hop = 0.0
    if flight and name in ("run", "sprint"):  # short airborne phase after each push-off
        hop = (0.045 if name == "run" else 0.06) * max(0.0, math.sin(4 * math.pi * (t - 0.42))) * sk.head["head"][2] / (0.872 * 1.75)
    pose["offset"] = (0, 0, -low + hop)
    return pose


def quaternion(r):
    """(x, y, z, w) of a rotation matrix, with w >= 0."""
    w = math.sqrt(max(0.0, 1 + r[0, 0] + r[1, 1] + r[2, 2])) / 2
    x, y, z = (math.copysign(math.sqrt(max(0.0, 1 + s)) / 2, d) for s, d in ((r[0, 0] - r[1, 1] - r[2, 2], r[2, 1] - r[1, 2]), (-r[0, 0] + r[1, 1] - r[2, 2], r[0, 2] - r[2, 0]), (-r[0, 0] - r[1, 1] + r[2, 2], r[1, 0] - r[0, 1])))
    return x, y, z, w


def clip_library(height=1.75, rate=15):
    """Every clip as plain numbers for the browser's animation system: Y-up axes (x, z, -y), rotations relative to the parent in
    character space, and the pelvis offset. It needs no Blender, and one library drives every character because they share a skeleton."""
    sk = Skeleton.human(height)
    turn = lambda v: [round(float(v[0]), 4) + 0.0, round(float(v[2]), 4) + 0.0, round(float(-v[1]), 4) + 0.0]
    clips = {}
    for name, (seconds, _) in ANIMATIONS.items():
        n = max(8, round(seconds * rate)) if seconds < 2 else 16
        rot, move = [], []
        for k in range(n + 1):
            pose = grounded(sk, name, k / n)
            move.append(turn(pose["offset"]))
            for bone in sk.parent:
                x, y, z, w = quaternion(turned(bone, pose.get(bone, (0, 0, 0))))
                rot += [*turn((x, y, z)), round(w, 4)]
        clips[name] = {"seconds": seconds, "loop": name not in ONCE, "frames": n + 1, "offset": [c for m in move for c in m], "rotation": rot}
    return {"height": height, "bones": [{"name": n, "parent": p, "head": turn(sk.head[n]), "tail": turn(sk.tail[n])} for n, p in sk.parent.items()], "clips": clips}
