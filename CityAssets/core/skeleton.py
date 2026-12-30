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


def _axes(y, z):
    """Right-handed frame with the given Y, and Z as close to the given one as possible."""
    y = np.asarray(y, float) / np.linalg.norm(y)
    z = np.asarray(z, float) - y * (np.asarray(z, float) @ y)
    z /= np.linalg.norm(z)
    return np.stack((np.cross(y, z), y, z), 1)


def reach(sk, pose, side, at, along, palm=None):
    """Bend one arm so that its grip bone lies at `at`, runs along `along` and has the palm facing `palm`. Shoulder and body stay as posed.
    A point out of reach is approached as far as the arm goes. Without `palm` the hand turns around the handle until it continues the forearm."""
    if palm is None:
        u = np.asarray(along, float) / np.linalg.norm(along)
        palm = np.array((0, -1.0 if side == "l" else 1.0, 0))
        for _ in range(6):
            reach(sk, pose, side, at, along, palm)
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
    reach(sk, pose, "r", at, along)
    # The handle turns inside the hand, so that the head keeps striking in the plane of the swing.
    hand = sk.matrices(pose)["hand_r"][:3, :3]
    rest = _axes(np.array(sk.tail["grip_r"]) - np.array(sk.head["grip_r"]), sk.roll["grip_r"])
    pose["grip_r"] = _degrees(hand.T @ _axes(along, (0, 1, 0)) @ rest.T)
    reach(sk, pose, "l", at - along * SECOND_GRIP, along)


def _hold_radio(sk, pose, t):
    """The radio's front a hand's breadth from the mouth, leaning away from the face at the top."""
    m, z = sk.matrices(pose)["head"], sk.head["head"][2]
    k = z / 1.526
    at = (m @ np.array((0.185 * k, -0.025 * k, z + 0.005 * k, 1)))[:3]
    turn = m[:3, :3]
    reach(sk, pose, "r", at, turn @ np.array((0.12, -0.50, 0.86)), turn @ np.array((-1.0, 0.10, 0.10)))


#: clip -> function that puts the hands on what they hold
HOLDS = {"work": _hold_tool, "radio": _hold_radio}


def grounded(sk, name, t, flight=True):
    """Pose at phase t with the pelvis moved so that the lowest point of either shoe touches the ground."""
    seconds, f = ANIMATIONS[name]
    pose = f(t % 1.0)
    for side, y in (("l", 1), ("r", -1)):
        rx, ry, rz = pose[f"upperarm_{side}"]
        pose[f"upperarm_{side}"] = (rx + y * sk.clearance, ry, rz)
    if name in HOLDS:
        HOLDS[name](sk, pose, t % 1.0)
    mats = sk.matrices(pose)
    k = sk.head["head"][2] / (0.872 * 1.75)
    low = min((mats[f"{b}_{s}"] @ np.array((x * k, sk.head[f"foot_{s}"][1], z, 1)))[2] for s in "lr" for b, pts in (("foot", ((-0.075, 0), (0.09, 0))), ("ball", ((0.10, 0), (0.185, 0.01)))) for x, z in pts)
    hop = 0.0
    if flight and name == "run":  # short airborne phase after each push-off
        hop = 0.045 * max(0.0, math.sin(4 * math.pi * (t - 0.42))) * k
    pose["offset"] = (0, 0, -low + hop)
    return pose
