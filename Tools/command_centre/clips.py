# SPDX-License-Identifier: Apache-2.0
"""Brings recorded movements (FBX or GLB files that you have a licence for) onto the skeleton of the game's people.

    python Tools/command_centre/clips.py <folder with the files> [--to <folder of the saved cities>] [--names names.json] [--check]

Writes clips.json next to the saved cities. The game uses it from its next start and its own movements for everything else; delete
the file to go back. The files themselves are neither copied nor sent anywhere, and clips.json belongs to you: it is made from
material under somebody else's terms (Adobe Mixamo, for example), so it must not be added to this repository or passed on by itself.
Which files are looked for is in Documentation/ANIMATION.md. Needs nothing but Python.
"""
import argparse
import hashlib
import json
import math
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SKELETON = ROOT / "CityAssets/Exports/character/municipal_officer_LOD2.glb"
FPS = 30
MOST_SECONDS = 20

# --- Turning things: quaternions are (x, y, z, w) ---------------------------------------------------------------------------


def mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def inv(q):
    return (-q[0], -q[1], -q[2], q[3])


def unit(v):
    n = math.sqrt(sum(x * x for x in v))
    return tuple(x / n for x in v) if n > 1e-12 else tuple(v)


def turn(q, v):
    return mul(mul(q, (*v, 0.0)), inv(q))[:3]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def between(a, b):
    """The smallest turn that brings direction a onto direction b."""
    a, b = unit(a), unit(b)
    w = 1 + dot(a, b)
    if w < 1e-6:
        other = cross(a, (1, 0, 0)) if abs(a[0]) < 0.9 else cross(a, (0, 1, 0))
        return (*unit(other), 0.0)
    return unit((*cross(a, b), w))


def from_axes(x, y, z):
    """The turn whose columns are these three directions."""
    m = [[x[i], y[i], z[i]] for i in range(3)]
    t = m[0][0] + m[1][1] + m[2][2]
    if t > 0:
        s = 2 * math.sqrt(t + 1)
        return unit(((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, s / 4))
    i = max(range(3), key=lambda k: m[k][k])
    j, k = (i + 1) % 3, (i + 2) % 3
    s = 2 * math.sqrt(1 + m[i][i] - m[j][j] - m[k][k])
    q = [0.0] * 4
    q[i], q[j], q[k], q[3] = s / 4, (m[j][i] + m[i][j]) / s, (m[k][i] + m[i][k]) / s, (m[k][j] - m[j][k]) / s
    return unit(q)


def euler(degrees, order=0):
    """FBX angles. The order names the axis that is turned about first."""
    axes = ((0, 1, 2), (0, 2, 1), (1, 2, 0), (1, 0, 2), (2, 0, 1), (2, 1, 0))[order if 0 <= order < 6 else 0]
    q = (0.0, 0.0, 0.0, 1.0)
    for axis in axes:
        half = math.radians(degrees[axis]) / 2
        one = [0.0, 0.0, 0.0, math.cos(half)]
        one[axis] = math.sin(half)
        q = mul(one, q)
    return q


def slerp(a, b, t):
    d = dot(a, b)
    if d < 0:
        b, d = tuple(-x for x in b), -d
    if d > 0.9995:
        return unit(tuple(x + t * (y - x) for x, y in zip(a, b)))
    angle = math.acos(min(1, d))
    return tuple((math.sin((1 - t) * angle) * x + math.sin(t * angle) * y) / math.sin(angle) for x, y in zip(a, b))


# --- A skeleton that moves ---------------------------------------------------------------------------------------------------


class Joint:
    def __init__(self, name, parent, t, q):
        self.name, self.parent, self.t, self.q = name, parent, tuple(t), tuple(q)  # where it is at rest, relative to its parent


class Motion:
    """Joints in an order in which parents come first, and what moves them: `pose(name, seconds)` gives (place, turn) or None for rest."""

    def __init__(self, joints, clips):
        self.joints, self.clips = joints, clips  # clips: [(name, seconds, {joint: pose function})]

    def world(self, channels=None, t=0.0):
        places, turns = {}, {}
        for j in self.joints:
            at, q = channels[j.name](t) if channels and j.name in channels else (j.t, j.q)
            if j.parent is not None:
                up = turns[j.parent]
                at, q = tuple(x + y for x, y in zip(places[j.parent], turn(up, at))), mul(up, q)
            places[j.name], turns[j.name] = at, unit(q)
        return places, turns


def sampled(times, values, mix):
    def at(t):
        if t <= times[0]:
            return values[0]
        if t >= times[-1]:
            return values[-1]
        low, high = 0, len(times) - 1
        while high - low > 1:
            mid = (low + high) // 2
            low, high = (mid, high) if times[mid] <= t else (low, mid)
        return mix(values[low], values[high], (t - times[low]) / (times[high] - times[low]))

    return at


def lerp(a, b, t):
    return tuple(x + t * (y - x) for x, y in zip(a, b)) if isinstance(a, tuple) else a + t * (b - a)


# --- GLB ---------------------------------------------------------------------------------------------------------------------


def read_glb(data):
    if data[:4] != b"glTF":
        raise ValueError("not a GLB file")
    size = struct.unpack_from("<I", data, 12)[0]
    g, blob = json.loads(data[20:20 + size]), data[28 + size:]

    def column(index):
        a = g["accessors"][index]
        view = g["bufferViews"][a["bufferView"]]
        n = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[a["type"]]
        kind, scale = {5126: ("f", 1), 5122: ("h", 32767), 5120: ("b", 127)}[a["componentType"]]
        step = view.get("byteStride") or n * struct.calcsize(kind)
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        rows = [tuple(v / scale for v in struct.unpack_from(f"<{n}{kind}", blob, start + i * step)) for i in range(a["count"])]
        return [r[0] for r in rows] if n == 1 else rows

    nodes, parent = g["nodes"], {c: i for i, x in enumerate(g["nodes"]) for c in x.get("children", [])}
    joints, seen = [], {}

    def add(i):
        if i in seen:
            return
        if i in parent:
            add(parent[i])
        n = nodes[i]
        seen[i] = n.get("name", f"node{i}")
        joints.append(Joint(seen[i], seen.get(parent.get(i)), n.get("translation", (0, 0, 0)), n.get("rotation", (0, 0, 0, 1))))

    for i in [i for s in g.get("skins", []) for i in s["joints"]] or range(len(nodes)):  # a mesh may have the name of a bone
        add(i)
    rest, clips = {j.name: j for j in joints}, []
    for a in g.get("animations", []):
        move, turns, end = {}, {}, 0.0
        for c in a["channels"]:
            s = a["samplers"][c["sampler"]]
            if c["target"]["path"] not in ("rotation", "translation") or c["target"]["node"] not in seen:
                continue
            times = column(s["input"])
            end = max(end, times[-1])
            into, mix = (turns, slerp) if c["target"]["path"] == "rotation" else (move, lerp)
            into[seen[c["target"]["node"]]] = sampled(times, column(s["output"]), mix)
        channels = {name: (lambda t, n=name: (move[n](t) if n in move else rest[n].t, turns[n](t) if n in turns else rest[n].q)) for name in {*move, *turns}}
        clips.append((a.get("name", "clip"), end, channels))
    return Motion(joints, clips)


# --- FBX (binary, version 7) -------------------------------------------------------------------------------------------------


def fbx_nodes(data):
    if data[:20] != b"Kaydara FBX Binary  ":
        raise ValueError("not a binary FBX file (choose \"FBX Binary\" when you download it)")
    wide = struct.unpack_from("<I", data, 23)[0] >= 7500
    head = struct.Struct("<QQQB" if wide else "<IIIB")
    plain = {"Y": "h", "C": "b", "I": "i", "F": "f", "D": "d", "L": "q"}

    def value(at):
        kind = chr(data[at])
        at += 1
        if kind in plain:
            return struct.unpack_from("<" + plain[kind], data, at)[0], at + struct.calcsize(plain[kind])
        if kind in "SR":
            n = struct.unpack_from("<I", data, at)[0]
            raw = data[at + 4:at + 4 + n]
            return raw.decode("utf-8", "replace") if kind == "S" else raw, at + 4 + n
        if kind in "fdlib":
            count, packed, n = struct.unpack_from("<III", data, at)
            raw = data[at + 12:at + 12 + n]
            letter = {"f": "f", "d": "d", "l": "q", "i": "i", "b": "b"}[kind]
            if packed:
                raw = zlib.decompress(raw)
            return list(struct.unpack_from(f"<{count}{letter}", raw)), at + 12 + n
        raise ValueError(f"unknown kind of value {kind!r}")

    def nodes(at, end):
        out = []
        while at + head.size <= end:
            stop, count, _, n = head.unpack_from(data, at)
            if not stop:
                break
            at += head.size
            name, at = data[at:at + n].decode("ascii", "replace"), at + n
            values = []
            for _ in range(count):
                v, at = value(at)
                values.append(v)
            out.append((name, values, nodes(at, stop) if at < stop else []))
            at = stop
        return out

    return nodes(27, len(data))


def read_fbx(data):
    top = {name: children for name, _, children in fbx_nodes(data)}
    ticks = 46186158000.0

    def child(children, name):
        return next((c for c in children if c[0] == name), None)

    def properties(children):
        return {p[1][0]: p[1][4:] for p in (child(children, "Properties70") or (0, 0, []))[2] if p[0] == "P"}

    models, moves, curves = {}, {}, {}
    for kind, values, children in top.get("Objects", []):
        if kind == "Model":
            name = re.split(r"[\x00:]", values[1].split("\x00")[0])[-1]
            p = properties(children)
            models[values[0]] = (name, p, values[2] if len(values) > 2 else "")
        elif kind == "AnimationCurveNode":
            moves[values[0]] = properties(children)
        elif kind == "AnimationCurve":
            curves[values[0]] = ([t / ticks for t in child(children, "KeyTime")[1][0]], [float(v) for v in child(children, "KeyValueFloat")[1][0]])
    parent, of_curve, of_move = {}, {}, {}
    for _, v, _ in top.get("Connections", []):
        kind, one, other = v[0], v[1], v[2]
        if one in models and other in models:
            parent[one] = other
        elif one in curves and other in moves and len(v) > 3:
            of_curve.setdefault(other, {})[v[3][-1]] = one
        elif one in moves and other in models and len(v) > 3:
            of_move.setdefault(other, {})[v[3]] = one
    limbs = {i for i, m in models.items() if m[2] in ("LimbNode", "Root", "Limb")} or set(models)
    for i in list(limbs):  # what stands above the skeleton may turn or scale it
        while i in parent:
            i = parent[i]
            limbs.add(i)
    joints, seen, channels, end = [], {}, {}, 0.0

    def add(i):
        nonlocal end
        if i in seen:
            return
        if parent.get(i) in limbs:
            add(parent[i])
        name, p, _ = models[i]
        seen[i] = name
        before, after = euler(p.get("PreRotation", (0, 0, 0))), inv(euler(p.get("PostRotation", (0, 0, 0))))
        order = int((p.get("RotationOrder") or [0])[0])
        place = tuple(p.get("Lcl Translation", (0.0, 0.0, 0.0)))
        angles = tuple(p.get("Lcl Rotation", (0.0, 0.0, 0.0)))
        # At rest a recorded joint stands as its own axes do: in Mixamo's files that is the pose with the arms stretched out.
        recorded = of_move.get(i, {})
        rest = mul(before, after) if "Lcl Rotation" in recorded else mul(mul(before, euler(angles, order)), after)
        joints.append(Joint(name, seen.get(parent.get(i)), place, unit(rest)))

        def track(which, usual):
            node = recorded.get(which)
            if node is None:
                return None
            first = [float((moves[node].get("d|" + axis) or [usual[k]])[0]) for k, axis in enumerate("XYZ")]
            return [sampled(*curves[of_curve[node][axis]], lerp) if axis in of_curve.get(node, {}) else (lambda t, v=first[k]: v) for k, axis in enumerate("XYZ")]

        moved, turned = track("Lcl Translation", place), track("Lcl Rotation", angles)
        for node in recorded.values():
            for c in of_curve.get(node, {}).values():
                end = max(end, curves[c][0][-1])
        if moved or turned:
            still = mul(mul(before, euler(angles, order)), after)
            channels[name] = lambda t: (tuple(f(t) for f in moved) if moved else place, unit(mul(mul(before, euler([f(t) for f in turned], order)), after)) if turned else still)

    for i in limbs:
        add(i)
    return Motion(joints, [("fbx", end, channels)] if channels else [])


# --- From one skeleton to another --------------------------------------------------------------------------------------------

FINGERS = {"Index": "index", "Middle": "middle", "Ring": "ring", "Pinky": "pinky", "Thumb": "thumb"}
MIXAMO = {"Hips": "pelvis", "Spine": "spine_01", "Spine1": "spine_02", "Spine2": "spine_03", "Neck": "neck_01", "Head": "head"}
for _side, _s in (("Left", "l"), ("Right", "r")):
    MIXAMO |= {f"{_side}{a}": f"{b}_{_s}" for a, b in (("Shoulder", "clavicle"), ("Arm", "upperarm"), ("ForeArm", "lowerarm"), ("Hand", "hand"), ("UpLeg", "thigh"), ("Leg", "calf"), ("Foot", "foot"), ("ToeBase", "ball"))}
    MIXAMO |= {f"{_side}Hand{a}{n}": f"{b}_0{n}_{_s}" for a, b in FINGERS.items() for n in (1, 2, 3)}
NEEDED = ["pelvis", "spine_01", "head", *(f"{b}_{s}" for b in ("upperarm", "lowerarm", "hand", "thigh", "calf", "foot") for s in "lr")]
# The bone that shows in which direction another one points.
ALONG = {"spine_01": "spine_02", "spine_02": "spine_03", "spine_03": "neck_01", "neck_01": "head"}
for _s in "lr":
    ALONG |= {f"clavicle_{_s}": f"upperarm_{_s}", f"upperarm_{_s}": f"lowerarm_{_s}", f"lowerarm_{_s}": f"hand_{_s}", f"hand_{_s}": f"middle_01_{_s}", f"thigh_{_s}": f"calf_{_s}", f"calf_{_s}": f"foot_{_s}", f"foot_{_s}": f"ball_{_s}"}
    ALONG |= {f"{f}_0{n}_{_s}": f"{f}_0{n + 1}_{_s}" for f in FINGERS.values() for n in (1, 2)}


def facing(places):
    """Left, up and ahead of somebody, from where their hips and head are."""
    up = unit(sub(places["head"], places["pelvis"]))
    left = sub(places["thigh_l"], places["thigh_r"])
    left = unit(sub(left, tuple(dot(left, up) * x for x in up)))
    return from_axes(left, up, cross(left, up))


class Retarget:
    """Keeps every bone pointing where it points in the recording; lengths stay those of the game's people."""

    def __init__(self, body, source):
        self.body, self.source = body, source
        known = {j.name for j in source.joints}
        ours = {j.name for j in body.joints}
        self.names = {ours_: theirs for theirs, ours_ in MIXAMO.items() if theirs in known} or {n: n for n in ours & known}
        missing = [n for n in NEEDED if n not in self.names]
        if missing:
            raise ValueError("bones are missing or have other names: " + ", ".join(missing[:6]))
        here, self.rest = body.world()
        there, theirs = source.world()
        self.high = here["pelvis"][1] - here["foot_l"][1]
        named = {n: there[m] for n, m in self.names.items()}
        self.across = mul(facing(here), inv(facing(named)))  # from their world to ours
        up = turn(inv(self.across), (0, 1, 0))
        self.ratio = self.high / max(1e-6, dot(sub(named["pelvis"], named["foot_l"]), up))
        self.begin = named["pelvis"]
        self.fix = {}
        for n in self.names:
            other = ALONG.get(n)
            match = (0.0, 0.0, 0.0, 1.0)
            if other in self.names and other in here:  # their arms may be stretched out where ours hang down
                match = between(sub(here[other], here[n]), turn(self.across, sub(named[other], named[n])))
            elif n != "pelvis":
                match = None  # goes on as the bone before it
            self.fix[n] = (theirs[self.names[n]], match)
        for j in body.joints:
            if j.name in self.fix and self.fix[j.name][1] is None:
                self.fix[j.name] = (self.fix[j.name][0], self.fix[j.parent][1] if j.parent in self.fix else (0.0, 0.0, 0.0, 1.0))

    def frame(self, channels, t):
        places, turns = self.source.world(channels, t)
        world, out = {}, {}
        for j in self.body.joints:
            up = world.get(j.parent, (0.0, 0.0, 0.0, 1.0))
            if j.name in self.names:
                rest, match = self.fix[j.name]
                moved = mul(mul(self.across, mul(turns[self.names[j.name]], inv(rest))), inv(self.across))
                world[j.name] = unit(mul(mul(moved, match), self.rest[j.name]))
                out[j.name] = unit(mul(inv(up), world[j.name]))
            else:
                world[j.name] = mul(up, j.q)
        gone = turn(self.across, sub(places[self.names["pelvis"]], self.begin))
        return out, tuple(self.ratio * x for x in gone)


def convert(body, motion, loop):
    """One clip for the game: turns of the bones, how high the hips are, and how fast the person would get along."""
    name, seconds, channels = max(motion.clips, key=lambda c: c[1])
    if not 0.1 <= seconds <= MOST_SECONDS:
        raise ValueError(f"lasts {seconds:.1f} seconds; between 0.1 and {MOST_SECONDS} are possible")
    way, count = Retarget(body, motion), max(2, round(seconds * FPS) + 1)
    bones, lift, along = {}, [], []
    for i in range(count):
        turns, hips = way.frame(channels, seconds * i / (count - 1))
        for n, q in turns.items():
            row = bones.setdefault(n, [])
            if row and dot(row[-1], q) < 0:
                q = tuple(-x for x in q)
            row.append(q)
        lift.append(hips[1])
        along.append((hips[0], hips[2]))
    far = math.hypot(along[-1][0] - along[0][0], along[-1][1] - along[0][1])
    if loop and count > 12:  # the last picture is the first one again; what is missing is made up over the last six
        for row in bones.values():
            rest = mul(row[0], inv(row[-1]))
            for k in range(6):
                row[count - 1 - k] = slerp(row[count - 1 - k], mul(rest, row[count - 1 - k]), 1 - k / 6)
        rest = lift[0] - lift[-1]
        for k in range(6):
            lift[count - 1 - k] += rest * (1 - k / 6)
    return {
        "seconds": round(seconds, 4), "loop": loop, "speed": round(far / seconds, 3) if far > 0.3 else 0,
        "lift": [round(v, 4) for v in lift], "bones": {n: [round(x, 5) for q in row for x in q] for n, row in bones.items()},
    }


# --- Which file is which movement --------------------------------------------------------------------------------------------

# Movement of the game: (goes round and round, names of files that are taken for it, the first that is there).
WANTED = {
    "idle": (True, ["Idle", "Breathing Idle", "Standing Idle"]),
    "walk": (True, ["Walking", "Walk", "Standard Walk"]),
    "run": (True, ["Running", "Run", "Standard Run", "Jogging"]),
    "sprint": (True, ["Sprint", "Fast Run"]),
    "limp": (True, ["Injured Walk", "Limping"]),
    "crouch": (True, ["Crouching Idle", "Crouch Idle"]),
    "crouch_walk": (True, ["Crouched Walking", "Crouch Walk Forward", "Rifle Crouch Walk"]),
    "talk": (True, ["Talking", "Having A Conversation"]),
    "radio": (True, ["Talking On Phone", "Radio"]),
    "sit": (True, ["Sitting Idle", "Sitting"]),
    "lie": (True, ["Laying Idle", "Lying Down"]),
    "lie_hurt": (True, ["Writhing In Pain"]),
    "collapse": (False, ["Dying", "Falling Forward Death"]),
    "drop_back": (False, ["Falling Back Death", "Standing Death Backward 01"]),
    "rise_front": (False, ["Getting Up", "Stand Up"]),
    "rise_back": (False, ["Getting Up From Back", "Standing Up"]),
    "stagger": (False, ["Hit Reaction", "Reaction"]),
    "ready": (True, ["Rifle Idle"]),
    "aim": (True, ["Rifle Aiming Idle"]),
    "guard": (True, ["Fighting Idle", "Standing Block Idle"]),
    "strike": (False, ["Punching", "Hook Punch"]),
    "shove": (False, ["Pushing", "Standing Push"]),
    "jump": (False, ["Jumping Up", "Jump"]),
    "land": (False, ["Falling To Landing", "Hard Landing"]),
    "dodge": (False, ["Dodging", "Standing Dodge Backward"]),
    "treat": (True, ["Kneeling Idle", "Administering Cpr"]),
    "hurt": (True, ["Wounded Idle", "Injured Idle"]),
}


def plain(name):
    return re.sub(r"[^a-z0-9]+", " ", name.lower()).strip()


def pick(folder, names=None):
    """Movement -> file. `names` (movement: file name) goes before the usual names."""
    files = {plain(p.stem): p for p in sorted(folder.rglob("*")) if p.suffix.lower() in (".fbx", ".glb")}
    out = {}
    for clip, (_, usual) in WANTED.items():
        for name in [*([names[clip]] if names and clip in names else []), *usual]:
            if found := files.get(plain(Path(name).stem if name.lower().endswith((".fbx", ".glb")) else name)):
                out[clip] = found
                break
    return out


def build(folder, body=None, names=None, say=print):
    body = body or read_glb(SKELETON.read_bytes())
    found, out = pick(folder, names), {"version": 1, "clips": {}, "from": {}}
    for clip, path in found.items():
        data = path.read_bytes()
        try:
            motion = (read_fbx if path.suffix.lower() == ".fbx" else read_glb)(data)
            if not motion.clips:
                raise ValueError("no movement in it")
            out["clips"][clip] = convert(body, motion, WANTED[clip][0])
        except (ValueError, KeyError, IndexError, TypeError, struct.error, zlib.error) as e:
            say(f"  {clip}: {path.name} cannot be used: {e}")
            continue
        out["from"][clip] = {"file": path.name, "sha256": hashlib.sha256(data).hexdigest()}
        say(f"  {clip}: {path.name}, {out['clips'][clip]['seconds']:.1f} s" + (f", {out['clips'][clip]['speed']:.2f} m/s" if out["clips"][clip]["speed"] else ""))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("folder", type=Path)
    ap.add_argument("--to", type=Path, default=ROOT / "saves", help="folder of the saved cities")
    ap.add_argument("--names", type=Path, help='JSON such as {"walk": "My walk.fbx"}')
    ap.add_argument("--check", action="store_true", help="only say what would be used")
    a = ap.parse_args(argv)
    if not a.folder.is_dir():
        ap.error("no such folder")
    if not SKELETON.is_file():
        ap.error(f"the game's people are missing: {SKELETON}")
    out = build(a.folder, names=json.loads(a.names.read_text("utf-8")) if a.names else None)
    missing = [c for c in WANTED if c not in out["clips"]]
    print(f"{len(out['clips'])} of {len(WANTED)} movements found. The game keeps its own for: {', '.join(missing) or 'none'}")
    if a.check or not out["clips"]:
        return 0 if out["clips"] else 1
    a.to.mkdir(parents=True, exist_ok=True)
    target = a.to / "clips.json"
    target.write_text(json.dumps(out, separators=(",", ":")), "utf-8")
    print(f"Written to {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
