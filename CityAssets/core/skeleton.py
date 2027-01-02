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
    roll: dict = field(default_factory=dict)  # bone -> direction of its Z axis, where that matters
    clearance: float = 0.0  # extra degrees between arm and body in the clips, for wide hips

    def bone(self, name, parent, head, tail):
        self.parent[name], self.head[name], self.tail[name] = parent, tuple(map(float, head)), tuple(map(float, tail))

    @staticmethod
    def human(h, shoulders=1.0, hips=1.0):
        """Fifty-five bones named like the Unreal mannequin, in an A-pose; the two grip bones carry whatever a hand holds. Fractions of stature follow Drillis and Contini (1966)."""
        s = Skeleton()
        k = h / 1.75
        s.bone("root", None, (0, 0, 0), (0.12, 0, 0))
        s.bone("pelvis", "root", (0, 0, 0.535 * h), (0, 0, 0.575 * h))
        s.bone("spine_01", "pelvis", (0, 0, 0.575 * h), (0, 0, 0.635 * h))
        s.bone("spine_02", "spine_01", (0, 0, 0.635 * h), (0, 0, 0.705 * h))
        s.bone("spine_03", "spine_02", (0, 0, 0.705 * h), (-0.012 * k, 0, 0.828 * h))
        s.bone("neck_01", "spine_03", (-0.020 * k, 0, 0.828 * h), (-0.004 * k, 0, 0.872 * h))
        s.bone("head", "neck_01", (-0.004 * k, 0, 0.872 * h), (0, 0, h))
        droop = math.radians(DROOP)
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
#: direction of each thumb bone as built: toward the thumb's side, along the hand, out of the palm
THUMB_AIM = ((0.44, 0.78, 0.42), (0.22, 0.92, 0.34), (0.06, 0.96, 0.34))
#: middle of a held handle: along the hand and out of the palm in hand lengths, and degrees by which it leans toward the fingers
GRIP = (0.420, 0.147, 10)
HANDLE = 0.016       # radius in metres of the handles the grip is shaped for
SECOND_GRIP = 0.21   # metres from the right hand back along the handle to the left hand
DROOP = 52  # degrees below the horizontal at which the arms are built


def hand(s, side, wrist, d, length):
    """Hand and finger bones. `d` points along the arm; the thumb is toward +X and the palm faces the body."""
    y = 1 if side == "l" else -1
    d = np.asarray(d, float)
    toward = np.array((1.0, 0, 0))
    palm = np.cross(d, toward) * y  # unit vector out of the palm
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
        v = toward * THUMB_AIM[i][0] + d * THUMB_AIM[i][1] + palm * THUMB_AIM[i][2]
        b = a + v / np.linalg.norm(v) * ln * length
        s.bone(f"thumb_0{i + 1}_{side}", parent, a, b)
        a, parent = b, f"thumb_0{i + 1}_{side}"
    # The middle of a handle in the closed hand: along the bone toward the thumb, Z out of the palm.
    at, tilt = wrist + (d * GRIP[0] + palm * GRIP[1]) * length, math.radians(GRIP[2])
    s.bone(f"grip_{side}", f"hand_{side}", at, at + (toward * math.cos(tilt) + d * math.sin(tilt)) * 0.25 * length)
    s.roll[f"grip_{side}"] = tuple(map(float, palm))


#: hand pose -> degrees that each finger's three joints close beyond the built pose, and directions of the thumb bones as in THUMB_AIM
HANDS = {
    "relaxed": dict(index=(9, 13, 7), middle=(13, 18, 9), ring=(17, 22, 11), pinky=(21, 24, 12), thumb=((0.26, 0.84, 0.48), (0.06, 0.93, 0.36), (-0.06, 0.93, 0.36))),
    "loose_fist": dict(index=(42, 58, 26), middle=(47, 60, 28), ring=(50, 62, 30), pinky=(52, 62, 30), thumb=((0.23, 0.73, 0.60), (0.04, 0.72, 0.70), (-0.10, 0.67, 0.74))),
    # Closed around a handle of radius HANDLE, and around the sides of a hand-held radio
    "grip": dict(index=(48, 69, 22), middle=(62, 73, 5), ring=(64, 62, 25), pinky=(54, 43, 26), thumb=((0.09, 0.80, 0.78), (-0.35, 0.53, 0.72), (-0.75, 0.62, 0.54))),
    "hold": dict(index=(5, 76, 11), middle=(14, 87, 7), ring=(15, 78, 13), pinky=(10, 56, 20), thumb=((0.82, 0.23, 0.84), (-0.16, 0.75, 0.26), (0.15, 0.89, 0.35))),
    "press": dict(index=(6, 8, 4), middle=(14, 16, 8), ring=(44, 58, 28), pinky=(50, 60, 30), thumb=((0.12, 0.70, 0.70), (-0.14, 0.84, 0.52), (-0.36, 0.84, 0.40))),
    "point": dict(index=(-6, -10, -6), middle=(54, 66, 34), ring=(57, 66, 34), pinky=(60, 64, 34), thumb=((0.10, 0.62, 0.78), (-0.30, 0.66, 0.70), (-0.74, 0.52, 0.42))),
    "open": dict(index=(-6, -10, -10), middle=(-6, -10, -10), ring=(-6, -10, -10), pinky=(-6, -10, -10), thumb=((0.60, 0.74, 0.28), (0.46, 0.86, 0.22), (0.36, 0.90, 0.22))),
}


def _align(a, b):
    """Smallest rotation that turns direction a into b."""
    a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
    v, c = np.cross(a, b), float(a @ b)
    k = np.array(((0, -v[2], v[1]), (v[2], 0, -v[0]), (-v[1], v[0], 0)))
    return np.eye(3) + k + k @ k / (1 + c)


def _degrees(m):
    """The three angles that `rotation` turns back into matrix m."""
    return tuple(math.degrees(x) for x in (math.atan2(m[2, 1], m[2, 2]), math.asin(max(-1.0, min(1.0, -m[2, 0]))), math.atan2(m[1, 0], m[0, 0])))


def hand_pose(name, sides="lr", pose=None, amount=1.0):
    """Finger rotations for a pose from HANDS, added to `pose`. `amount` runs from 0, the hand as built, to 1."""
    pose, p = {} if pose is None else pose, HANDS[name]
    dr = math.radians(DROOP)
    axes = np.array(((1, 0, 0), (0, math.cos(dr), -math.sin(dr)), (0, -math.sin(dr), -math.cos(dr))))  # left hand: across, along, out of the palm
    for f in FINGERS:
        for i, deg in enumerate(p[f]):
            for s in sides:
                pose[f"{f}_0{i + 1}_{s}"] = (deg * amount * (-1 if s == "l" else 1), 0.0, 0.0)
    before = np.eye(3)
    for i, aim in enumerate(p["thumb"]):
        rest, goal = np.array(THUMB_AIM[i]), np.array(aim)
        rest = rest / np.linalg.norm(rest)
        now = _align(rest @ axes, (rest + (goal / np.linalg.norm(goal) - rest) * amount) @ axes)
        m = before.T @ now
        before = now
        rx, ry, rz = _degrees(m)
        for s in sides:
            pose[f"thumb_0{i + 1}_{s}"] = (rx, ry, rz) if s == "l" else (-rx, ry, -rz)
    return pose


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
        down = hanging(bone)
        return down.T @ r @ down
    return r


def hanging(bone):
    """Turn that takes a forearm of the A-pose to one hanging straight down."""
    return rotation(DROOP - 90 if bone.endswith("_l") else 90 - DROOP, 0, 0)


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
    k = np.linalg.norm(c - a) / 0.0945  # the bone ends at the knuckles
    return a + (c - a) + f[:, 1] * (0.020 if side == "r" else -0.020) * k, f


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
        down = hanging(f"lowerarm_{side}")
        pose[f"lowerarm_{side}"] = angles(down @ upper.T @ lower @ down.T)
        pose[f"hand_{side}"] = angles(lower.T @ hand)
    return pose


REST_ARM = 35  # degrees that bring the A-pose arm down beside the body


def arms(pose, swing_l=0.0, swing_r=0.0, elbow_l=12.0, elbow_r=12.0, down=REST_ARM, turn=34.0):
    """`turn` rolls the forearm and hand inward, half each, so that the thumb points forward and in as it does on a relaxed arm."""
    # The swing happens in the lowered position, so turn about Y after dropping the arm about X.
    pose.update(upperarm_l=(-down, swing_l, 0), upperarm_r=(down, swing_r, 0), lowerarm_l=(0, -elbow_l, 0), lowerarm_r=(0, -elbow_r, 0))
    half, dr = math.radians(turn / 2), math.radians(DROOP)
    a = np.array((0, math.cos(dr), -math.sin(dr)))
    k = np.array(((0, -a[2], a[1]), (a[2], 0, -a[0]), (-a[1], a[0], 0)))
    roll = np.eye(3) + math.sin(half) * k + (1 - math.cos(half)) * k @ k
    for side, sign, elbow in (("l", 1, elbow_l), ("r", -1, elbow_r)):
        for bone, m in (("lowerarm", rotation(0, -elbow, 0)[:3, :3] @ roll), ("hand", roll)):
            rx, ry, rz = _degrees(m)
            pose[f"{bone}_{side}"] = (sign * rx, ry, sign * rz)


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
    # Hands close a little as each arm swings forward, and stay nearly shut in a run.
    for side, sign in (("l", 1), ("r", -1)):
        hand_pose("loose_fist" if elbow > 45 else "relaxed", side, p, 1.0 if elbow > 45 else 1.0 - 0.18 * sign * w)
    return p


def flow(u, *keys):
    """Smooth curve through (place, value) keys that keeps its speed at each of them, unlike `curve`, which rests there."""
    for i in range(len(keys) - 1):
        (a, va), (b, vb) = keys[i], keys[i + 1]
        if u <= b or i == len(keys) - 2:
            before, after = keys[i - 1] if i else None, keys[i + 2] if i + 2 < len(keys) else None
            m0 = (vb - before[1]) / (b - before[0]) if before else (vb - va) / (b - a)
            m1 = (after[1] - va) / (after[0] - a) if after else (vb - va) / (b - a)
            h, w = b - a, (u - a) / (b - a)
            return (2 * w ** 3 - 3 * w ** 2 + 1) * va + (w ** 3 - 2 * w ** 2 + w) * h * m0 + (3 * w ** 2 - 2 * w ** 3) * vb + (w ** 3 - w ** 2) * h * m1


#: Sagittal measures of the 1.75 m rig in metres: thigh, shin, height of the hip, ankle above the sole, ball ahead of and below the ankle, heel behind it.
THIGH, SHIN, HIP, ANKLE, BALL, DROP, HEEL = 0.4113, 0.4169, 0.910, 0.0823, 0.117, 0.0578, 0.050


def tread(t, length, duty, ahead, strike, rise, push, swing, height, tilt=0.0, shift=0.0):
    """Joint angles (thigh, knee, ankle, toes) of one leg at phase t, from where its foot has to be. While it carries the body the foot stands
    still on the ground and the hip passes over it: down on the heel at `strike` degrees, flat, then up over the ball from phase `rise` to `push`
    degrees. `length` is the way in one cycle, `ahead` the ball in front of the hip at contact, `swing` the (height, pitch) keys of the free foot."""
    t %= 1.0

    def planted(t):
        ball, pitch = ahead - length * t, 0.0
        if t < 0.09 and strike < 0:  # rolls down over the heel
            pitch = strike * (1 - t / 0.09) ** 1.5
            a = math.radians(pitch)
            return ball - BALL - HEEL + HEEL * math.cos(a) + ANKLE * math.sin(a), ANKLE * math.cos(a) - HEEL * math.sin(a), pitch
        if t > rise:
            pitch = push * ((t - rise) / (duty - rise)) ** 1.7
        a = math.radians(pitch)
        return ball - BALL * math.cos(a) + DROP * math.sin(a), ANKLE - DROP + DROP * math.cos(a) + BALL * math.sin(a), pitch

    if t <= duty:
        x, z, pitch = planted(t)
    else:
        u, (x0, z0, p0), (x1, z1, p1) = (t - duty) / (1 - duty), planted(duty), planted(0.0)
        v0, v1 = (x0 - planted(duty - 0.01)[0]) / 0.01 * (1 - duty), -0.45 * length * (1 - duty)
        x = (2 * u ** 3 - 3 * u ** 2 + 1) * x0 + (u ** 3 - 2 * u ** 2 + u) * v0 * 0.6 + (3 * u ** 2 - 2 * u ** 3) * x1 + (u ** 3 - u ** 2) * v1
        z, pitch = flow(u, (0.0, z0), *((k, h) for k, h, _ in swing), (1.0, z1)), flow(u, (0.0, p0), *((k, a) for k, _, a in swing), (1.0, p1))
    x, down = x - shift, height - z
    far = min(math.hypot(x, down), (THIGH + SHIN) * 0.9985)
    knee = math.pi - math.acos(max(-1.0, min(1.0, (THIGH ** 2 + SHIN ** 2 - far ** 2) / (2 * THIGH * SHIN))))
    thigh = -math.atan2(x, down) - math.asin(SHIN * math.sin(knee) / far)
    thigh, knee = math.degrees(thigh) + 0.84, math.degrees(knee) - 3.31  # the bones do not hang quite straight at rest
    return thigh - tilt, knee, pitch - thigh - knee, -max(0.0, pitch) * 0.9 if t <= duty else -max(0.0, pitch) * 0.9 * (1 - (t - duty) / (1 - duty)) ** 3


def stride(t, step, height, bob, low, elbow, lean, twist, arm, sway=0.0, inward=0.0):
    """Walking and running with feet that stay on the ground: `step` holds the measures of `tread`; `bob` is how far the hip rises above its
    lowest point, reached at phase `low`; `sway` how far the weight goes over to the leg that carries it."""
    p, w = {}, math.cos(2 * math.pi * t)
    side_way, roll, tilt = math.sin(2 * math.pi * t), 2.0, lean * 0.25
    h = height + bob * 0.5 * (1 - math.cos(4 * math.pi * (t - low)))
    for side, ph, y in (("l", t, 1), ("r", t + 0.5, -1)):
        thigh, knee, ankle, toes = tread(ph, height=h, tilt=tilt, shift=0.09 * y * math.sin(math.radians(twist * w)), **step)
        out = -roll * side_way - math.degrees(sway * side_way / (THIGH + SHIN)) - y * inward
        p[f"thigh_{side}"], p[f"calf_{side}"], p[f"foot_{side}"], p[f"ball_{side}"] = (out, thigh, twist * w), (0, knee, 0), (-out - roll * side_way, ankle, 0), (0, toes, 0)
    arms(p, arm * w, -arm * w, elbow - 0.4 * arm * w, elbow + 0.4 * arm * w)
    p["pelvis"], p["offset"] = (roll * side_way, tilt, -twist * w), (0, sway * side_way, h - HIP)
    p["spine_01"], p["spine_02"], p["spine_03"] = (-0.6 * roll * side_way, lean * 0.4, twist * 0.5 * w), (-0.6 * roll * side_way, lean * 0.35, twist * 0.7 * w), (0, 0, twist * 0.8 * w)
    p["head"] = (0.2 * roll * side_way, -lean * 0.7, -twist * w)
    for side, sign in (("l", 1), ("r", -1)):
        hand_pose("loose_fist" if elbow > 45 else "relaxed", side, p, 1.0 if elbow > 45 else 1.0 - 0.18 * sign * w)
    return p


WALK = dict(length=1.42, duty=0.61, ahead=0.445, strike=-19, rise=0.33, push=60, swing=((0.18, 0.195, 48), (0.5, 0.135, 8), (0.8, 0.118, -16)))
RUN = dict(length=2.40, duty=0.33, ahead=0.36, strike=-5, rise=0.13, push=60, swing=((0.28, 0.42, 72), (0.52, 0.44, 42), (0.78, 0.23, 6)))
SPRINT = dict(length=3.10, duty=0.25, ahead=0.33, strike=0, rise=0.06, push=62, swing=((0.28, 0.55, 82), (0.52, 0.58, 46), (0.78, 0.30, 6)))


def idle(t):
    b = math.sin(2 * math.pi * t)
    p = {"spine_02": (0, -0.8 * b, 0), "spine_03": (0, -1.0 * b, 0), "head": (0, 1.2 * b, 6 * math.sin(2 * math.pi * t + 1.0)), "thigh_l": (2, -2, 0), "calf_l": (0, 4, 0), "foot_l": (-2, -2, 0), "thigh_r": (-2, -2, 0), "calf_r": (0, 4, 0), "foot_r": (2, -2, 0)}
    arms(p, 1.5 * b, 1.5 * b, 14, 14, REST_ARM - 1 + b)
    hand_pose("relaxed", "l", p, 1.0 + 0.06 * b)
    hand_pose("relaxed", "r", p, 0.86 - 0.06 * b)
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
    p["hand_r"] = (0, 0, 0)
    p["head"] = (6, 8, -8 + 4 * math.sin(2 * math.pi * t))
    hand_pose("hold", "r", p)
    return p


def _lift(t):
    """Height of the tool in the working swing, from 0 at the ground to 1."""
    return curve(t, (0.0, 0.0), (0.45, 1.0), (0.55, 1.0), (0.72, 0.0))


def work(t):
    """Two-handed tool swing for repair crews."""
    p = crouch(t)
    lift = _lift(t)
    for s, bend in (("l", -64 + 40 * lift), ("r", -56 + 40 * lift)):
        knee = 82 - 48 * lift
        p[f"thigh_{s}"], p[f"calf_{s}"], p[f"foot_{s}"] = (0, bend, 0), (0, knee, 0), (0, -knee - bend, 0)
    p["spine_01"], p["spine_02"], p["spine_03"] = (0, 28 - 27 * lift, 0), (0, 20 - 22 * lift, 0), (0, 6 - 10 * lift, 0)
    p["head"] = (0, -14 + 12 * lift, 0)
    arms(p, -35 - 45 * lift, -35 - 45 * lift, 40 + 30 * lift, 40 + 30 * lift, turn=0)
    hand_pose("grip", "lr", p)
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
    hand_pose("relaxed", pose=p)
    return p


def drive(t):
    b = math.sin(2 * math.pi * t)
    p = {"pelvis": (0, -14, 0), "spine_01": (0, -4, 0), "spine_03": (0, 4 - 0.5 * b, 0), "head": (0, 10, 5 * b)}
    legs(p, -62, 58, 4)
    arms(p, -52, -52, 40, 40, REST_ARM - 4)
    hand_pose("loose_fist", pose=p)
    return p


def lie(t):
    """On the back, breathing."""
    b = math.sin(2 * math.pi * t)
    p = {"pelvis": (0, -90, 0), "spine_03": (0, -1.5 * b, 0), "head": (0, -6, 14), "thigh_l": (5, -4, 0), "calf_l": (0, 8, 0), "thigh_r": (-5, -22, 0), "calf_r": (0, 40, 0), "foot_l": (0, 24, 0), "foot_r": (0, 10, 0)}
    arms(p, 0, -6, 14, 30, REST_ARM - 24)
    hand_pose("relaxed", pose=p)
    return p


def lie_hurt(t):
    """On the side with the knees drawn up and an arm across the body, breathing hard."""
    b, slow = math.sin(4 * math.pi * t), math.sin(2 * math.pi * t)
    p = {"pelvis": (-82, 0, 0), "spine_01": (0, 14 + 1.5 * b, 0), "spine_02": (0, 12 + 2 * b, 0), "spine_03": (0, 8, 0), "head": (6, 12 + 3 * slow, 0),
         "thigh_l": (-4, -58 - 4 * slow, 0), "calf_l": (0, 76 + 5 * slow, 0), "foot_l": (0, 20, 0), "thigh_r": (0, -34 + 5 * slow, 0), "calf_r": (0, 58 - 6 * slow, 0), "foot_r": (0, 24, 0)}
    arms(p, -34, -30, 92, 80, REST_ARM + 2)
    hand_pose("relaxed", pose=p)
    return p


def collapse(t):
    """The knees give way, then the body goes over to the side."""
    sag = pose_of(spine_01=(0, 16, 4), spine_02=(0, 14, 4), head=(0, 18, 0))
    legs(sag, -46, 78, 4)
    arms(sag, -22, -34, 52, 66, REST_ARM - 8)
    knees = pose_of(pelvis=(-6, 6, 0), spine_01=(0, 24, 4), spine_02=(0, 20, 4), head=(0, 26, 0))
    legs(knees, -26, 116, 34)
    arms(knees, -30, -40, 60, 74, REST_ARM - 4)
    over = pose_of(pelvis=(-56, 2, 0), spine_01=(8, 26, 0), spine_02=(6, 22, 0), head=(8, 20, 0))
    legs(over, -72, 112, 30, "l")
    legs(over, -62, 118, 34, "r")
    arms(over, -44, -30, 84, 30, REST_ARM - 10)
    return frames(t, (0.0, idle(0.0)), (0.22, sag), (0.44, knees), (0.72, over), (1.0, lie_hurt(0.0)))


def drop_back(t):
    """Thrown back a step, then down on the seat and the back."""
    reel = pose_of(pelvis=(0, -12, 6), spine_01=(0, -8, 4), spine_02=(0, -10, 6), head=(0, 16, 0))
    legs(reel, -34, 34, 8, "l")
    legs(reel, 14, 24, side="r")
    arms(reel, -48, -26, 36, 28, REST_ARM - 40)
    seat = pose_of(pelvis=(0, -40, 4), spine_01=(0, 12, 0), spine_02=(0, 14, 0), head=(0, 24, 0))
    legs(seat, -66, 88, -4)
    arms(seat, 26, 30, 16, 14, REST_ARM - 22)
    return frames(t, (0.0, idle(0.0)), (0.26, reel), (0.60, seat), (0.90, blend(seat, lie(0.0), 0.94)), (1.0, lie(0.0)))


def prone(t):
    p = {"pelvis": (0, 90, 0), "spine_03": (0, -2, 0), "head": (0, -14, 30), "thigh_l": (6, 0, 0), "calf_l": (0, 6, 0), "thigh_r": (-6, 0, 0), "calf_r": (0, 14, 0), "foot_l": (0, 50, 0), "foot_r": (0, 46, 0)}
    arms(p, -28, -20, 60, 52, REST_ARM - 40)
    hand_pose("relaxed", pose=p)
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


def talk(t):
    p = idle(t)
    lift = curve(t, (0.0, 0.0), (0.2, 1.0), (0.45, 0.35), (0.65, 0.9), (0.9, 0.0))
    p["upperarm_r"], p["lowerarm_r"] = (REST_ARM - 6 * lift, -30 * lift, 0), (0, -14 - 70 * lift, 12 * lift)
    p["head"] = (0, 3 * lift, 5 * math.sin(4 * math.pi * t))
    return p


#: name -> (seconds, pose function)
ANIMATIONS = {
    "idle": (4.0, idle),
    "walk": (1.10, lambda t: stride(t, WALK, 0.872, 0.028, 0.02, 14, 3, 5, 19, sway=0.018, inward=1.2)),
    "run": (0.80, lambda t: stride(t, RUN, 0.808, 0.052, 0.15, 82, 11, 9, 36, inward=1.6)),
    "sprint": (0.62, lambda t: stride(t, SPRINT, 0.806, 0.052, 0.115, 92, 17, 11, 50, inward=1.8)),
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
    "lie_hurt": (3.6, lie_hurt),
    "collapse": (1.30, collapse),
    "drop_back": (1.15, drop_back),
    "guard": (1.6, guard),
    "jump": (0.40, jump),
    "land": (0.36, land),
    "dodge": (0.70, dodge),
    "strike": (0.60, strike),
    "shove": (0.70, shove),
    "pulse": (0.80, pulse),
    "stagger": (0.60, stagger),
    "rise_back": (1.60, rise_back),
    "rise_front": (1.60, rise_front),
    "ready": (4.0, ready),
    "aim": (4.0, aim),
    "present": (4.0, present),
    "shield": (4.0, shield),
    "treat": (3.2, treat),
    "hurt": (3.0, hurt),
}
#: Played once from start to end; everything else loops.
ONCE = {"jump", "land", "dodge", "strike", "shove", "pulse", "stagger", "rise_back", "rise_front", "collapse", "drop_back"}
#: Poses in which something other than a shoe can carry the body.
FLOOR = {"lie", "lie_hurt", "collapse", "drop_back", "dodge", "rise_back", "rise_front", "treat"}


def supports(sk, mats, whole_body):
    """Heights of the points that can touch the ground, in metres. Limb thickness is that of a body of average build."""
    k = sk.head["head"][2] / (0.872 * 1.75)
    low = [(mats[f"{b}_{s}"] @ np.array((x * k, sk.head[f"foot_{s}"][1], z, 1)))[2] for s in "lr" for b, pts in (("foot", ((-0.075, 0), (0.09, 0))), ("ball", ((0.10, 0), (0.185, 0.01)))) for x, z in pts]
    if whole_body:
        for bone, r in (("pelvis", 0.115), ("spine_02", 0.105), ("spine_03", 0.10), ("neck_01", 0.07), ("calf_l", 0.055), ("calf_r", 0.055), ("lowerarm_l", 0.04), ("lowerarm_r", 0.04), ("hand_l", 0.03), ("hand_r", 0.03)):
            low.append((mats[bone] @ np.array((*sk.head[bone], 1)))[2] - r * k)
        low += [(mats["head"] @ np.array((x * k, 0, z * sk.tail["head"][2], 1)))[2] - 0.02 * k for x, z in ((-0.09, 0.95), (0.08, 0.93), (0, 1.0))]
        low += [(mats["pelvis"] @ np.array((-0.105 * k, y * k, sk.head["pelvis"][2] - 0.10 * k, 1)))[2] for y in (-0.09, 0.09)]  # seat
        low += [(mats[f"{b}_{s}"] @ np.array((x * k, sk.head[f"foot_{s}"][1] + y * k, 0.012 * k, 1)))[2] for s in "lr" for b, x in (("foot", -0.05), ("ball", 0.12)) for y in (-0.046, 0.046)]  # sides of the shoes, for whoever lies on one
        low += [(mats[f"middle_03_{s}"] @ np.array((*sk.tail[f"middle_03_{s}"], 1)))[2] for s in "lr"]
    return low


def _axes(y, z):
    """Right-handed frame with the given Y, and Z as close to the given one as possible."""
    y = np.asarray(y, float) / np.linalg.norm(y)
    z = np.asarray(z, float) - y * (np.asarray(z, float) @ y)
    z /= np.linalg.norm(z)
    return np.stack((np.cross(y, z), y, z), 1)


def reach_grip(sk, pose, side, at, along, palm=None):
    """Bend one arm so that its grip bone lies at `at`, runs along `along` and has the palm facing `palm`. Shoulder and body stay as posed.
    A point out of reach is approached as far as the arm goes. Without `palm` the hand turns around the handle until it continues the forearm."""
    if palm is None:
        u = np.asarray(along, float) / np.linalg.norm(along)
        palm = np.array((0, -1.0 if side == "l" else 1.0, 0))
        for _ in range(6):
            reach_grip(sk, pose, side, at, along, palm)
            m = sk.matrices(pose)
            fore = m[f"lowerarm_{side}"][:3, :3] @ (np.array(sk.tail[f"lowerarm_{side}"]) - np.array(sk.head[f"lowerarm_{side}"]))
            palm = np.cross(fore, u) if side == "l" else np.cross(u, fore)
        return
    y = 1 if side == "l" else -1
    names = [f"{b}_{side}" for b in ("upperarm", "lowerarm", "hand", "grip")]
    s0, e0, w0, g0 = (np.array(sk.head[n]) for n in names)
    base = sk.matrices(pose)[f"clavicle_{side}"]
    shoulder = (base @ np.append(s0, 1))[:3]
    hand = _axes(along, palm) @ _axes(np.array(sk.tail[names[3]]) - g0, sk.roll[names[3]]).T
    wrist = np.asarray(at, float) - hand @ (g0 - w0)
    a, b = np.linalg.norm(e0 - s0), np.linalg.norm(w0 - e0)
    c = wrist - shoulder
    far = min(np.linalg.norm(c), 0.998 * (a + b))
    c /= np.linalg.norm(c)
    bend = math.acos(max(-1.0, min(1.0, (a * a + far * far - b * b) / (2 * a * far))))
    out = np.array((-0.25, 0.55 * y, -1.0))  # elbows hang down and a little outward
    out -= c * (out @ c)
    out /= np.linalg.norm(out)
    upper = c * math.cos(bend) + out * math.sin(bend)
    fore = c * far - upper * a
    hinge = np.cross(upper, fore)
    rest = np.cross(e0 - s0, (1.0, 0, 0))
    r_upper = _axes(upper, hinge) @ _axes(e0 - s0, rest).T
    r_fore = _axes(fore, hinge) @ _axes(w0 - e0, rest).T
    # The forearm takes half of the hand's roll, as the two bones in it do.
    axis = (w0 - e0) / b
    m = r_fore.T @ hand
    roll = math.atan2(float(np.array((m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1])) @ axis), float(np.trace(m)) + 1)
    k = np.array(((0, -axis[2], axis[1]), (axis[2], 0, -axis[0]), (-axis[1], axis[0], 0)))
    r_fore = r_fore @ (np.eye(3) + math.sin(roll) * k + (1 - math.cos(roll)) * k @ k)
    for name, r in zip(names, (base[:3, :3].T @ r_upper, r_upper.T @ r_fore, r_fore.T @ hand)):
        if name.startswith("lowerarm_"):
            down = hanging(name)
            r = down @ r @ down.T
        pose[name] = _degrees(r)


def grip_frame(sk, mats, side="r"):
    """Middle, direction and palm side of a hand's grip in a pose."""
    n = f"grip_{side}"
    m = mats[n]
    way = np.array(sk.tail[n]) - np.array(sk.head[n])
    return (m @ np.append(sk.head[n], 1))[:3], m[:3, :3] @ way / np.linalg.norm(way), m[:3, :3] @ np.array(sk.roll[n])


#: right hand in front of and above the shoulders in arm lengths, and rise of the handle in degrees: at the ground, then raised
SWING = (0.58, -0.56, -45, 0.75, 0.40, 118)


def _hold_tool(sk, pose, t):
    """Both hands on one handle that swings in the middle plane of the body."""
    lift, mats = _lift(t), sk.matrices(pose)
    chest = sum((mats[f"upperarm_{s}"] @ np.append(sk.head[f"upperarm_{s}"], 1))[:3] for s in "lr") / 2
    arm = 0.322 * sk.head["head"][2] / 0.872
    x0, z0, a0, x1, z1, a1 = SWING
    angle = math.radians(a0 + (a1 - a0) * lift)
    along = np.array((math.cos(angle), 0.0, math.sin(angle)))
    at = chest + arm * np.array((x0 + (x1 - x0) * lift, 0.0, z0 + (z1 - z0) * lift))
    reach_grip(sk, pose, "r", at, along)
    # The handle turns inside the hand, so that the head keeps striking in the plane of the swing.
    hand = sk.matrices(pose)["hand_r"][:3, :3]
    rest = _axes(np.array(sk.tail["grip_r"]) - np.array(sk.head["grip_r"]), sk.roll["grip_r"])
    pose["grip_r"] = _degrees(hand.T @ _axes(along, (0, 1, 0)) @ rest.T)
    reach_grip(sk, pose, "l", at - along * SECOND_GRIP, along)


def _hold_radio(sk, pose, t):
    """The radio's front a hand's breadth from the mouth, leaning away from the face at the top."""
    m, z = sk.matrices(pose)["head"], sk.head["head"][2]
    k = z / 1.526
    at = (m @ np.array((0.185 * k, -0.025 * k, z + 0.005 * k, 1)))[:3]
    turn = m[:3, :3]
    reach_grip(sk, pose, "r", at, turn @ np.array((0.12, -0.50, 0.86)), turn @ np.array((-1.0, 0.10, 0.10)))


#: clip -> function that puts the hands on what they hold
HOLDS = {"work": _hold_tool, "radio": _hold_radio}


def grounded(sk, name, t, flight=True):
    """Pose at phase t with the pelvis moved so that the lowest point of the body touches the ground."""
    seconds, f = ANIMATIONS[name]
    pose = f(t if name in ONCE else t % 1.0)
    for side, y in (("l", 1), ("r", -1)):
        rx, ry, rz = pose[f"upperarm_{side}"]
        pose[f"upperarm_{side}"] = (rx + y * sk.clearance, ry, rz)
    if "hands" in pose:
        reach(sk, pose)
    if name in HOLDS:
        HOLDS[name](sk, pose, t % 1.0)
    aside = pose.pop("offset", (0, 0, 0))
    low = min(supports(sk, sk.matrices(pose), name in FLOOR))
    size = sk.head["head"][2] / (0.872 * 1.75)
    rise = -low + 0.07 * math.tanh(max(0.0, aside[2] * size + low) / 0.07) if flight and name in ("run", "sprint") else -low  # both feet leave the ground between two steps
    pose["offset"] = (aside[0] * size, aside[1] * size, rise)
    return pose


#: Metres that one cycle covers at a height of 1.75 m, for the clips whose feet stand still on the ground
STRIDES = {"walk": WALK["length"], "run": RUN["length"], "sprint": SPRINT["length"]}


def quaternion(r):
    """(x, y, z, w) of a rotation matrix, with w >= 0."""
    w = math.sqrt(max(0.0, 1 + r[0, 0] + r[1, 1] + r[2, 2])) / 2
    x, y, z = (math.copysign(math.sqrt(max(0.0, 1 + s)) / 2, d) for s, d in ((r[0, 0] - r[1, 1] - r[2, 2], r[2, 1] - r[1, 2]), (-r[0, 0] + r[1, 1] - r[2, 2], r[0, 2] - r[2, 0]), (-r[0, 0] - r[1, 1] + r[2, 2], r[1, 0] - r[0, 1])))
    return x, y, z, w


def clip_library(height=1.75, rate=15):
    """Every clip as plain numbers for the browser's animation system: Y-up axes (x, z, -y), rotations relative to the parent in
    character space, and the pelvis offset. It needs no Blender, and one library drives every character because they share a skeleton."""
    sk = Skeleton.human(height)
    moved = [n for n in sk.parent if not any(f in n for f in (*FINGERS, "thumb"))]  # the compact browser rig retains the mesh’s rest fingers
    ends = {**sk.tail, **{f"hand_{s}": sk.tail[f"middle_03_{s}"] for s in "lr"}}
    turn = lambda v: [round(float(v[0]), 4) + 0.0, round(float(v[2]), 4) + 0.0, round(float(-v[1]), 4) + 0.0]
    clips = {}
    for name, (seconds, _) in ANIMATIONS.items():
        n = round(seconds * 30) if name in STRIDES else max(8, round(seconds * rate)) if seconds < 2 else 16
        rot, move = [], []
        for k in range(n + 1):
            pose = grounded(sk, name, k / n)
            move.append(turn(pose["offset"]))
            for bone in moved:
                x, y, z, w = quaternion(turned(bone, pose.get(bone, (0, 0, 0))))
                rot += [*turn((x, y, z)), round(w, 4)]
        clips[name] = {"seconds": seconds, "loop": name not in ONCE, "frames": n + 1, "offset": [c for m in move for c in m], "rotation": rot, **({"stride": STRIDES[name]} if name in STRIDES else {})}
    return {"height": height, "bones": [{"name": n, "parent": p, "head": turn(sk.head[n]), "tail": turn(ends[n])} for n, p in sk.parent.items() if n in moved], "clips": clips}
