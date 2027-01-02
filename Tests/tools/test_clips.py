# SPDX-License-Identifier: Apache-2.0
"""Recorded movements on the game's skeleton. No file of anybody else is needed: the test writes an FBX of its own, built the way
Mixamo's are (centimetres, facing +Z, arms stretched out, joints with axes of their own), from a movement whose result is known."""
import json
import math
import struct
import sys
import zlib
from pathlib import Path

import pytest

ROOT = Path(__file__).parents[2]
sys.path.insert(0, str(ROOT / "Tools/command_centre"))
import clips as c  # noqa: E402

TICKS = 46186158000


def body():
    """A person of the size of the game's: arms hanging down, facing +X, left at -Z, and every bone along its own Y."""
    places = {"pelvis": (0, 0.96, 0), "spine_01": (0, 1.03, 0), "spine_02": (0, 1.14, 0), "spine_03": (0, 1.27, 0), "neck_01": (0, 1.49, 0), "head": (0, 1.57, 0)}
    parents = {"pelvis": None, "spine_01": "pelvis", "spine_02": "spine_01", "spine_03": "spine_02", "neck_01": "spine_03", "head": "neck_01"}
    for s, z in (("l", -1), ("r", 1)):
        places |= {f"clavicle_{s}": (0, 1.45, 0.02 * z), f"upperarm_{s}": (0, 1.44, 0.19 * z), f"lowerarm_{s}": (0, 1.16, 0.33 * z), f"hand_{s}": (0.02, 0.92, 0.42 * z), f"middle_01_{s}": (0.03, 0.83, 0.45 * z)}
        places |= {f"thigh_{s}": (0, 0.93, 0.09 * z), f"calf_{s}": (0, 0.51, 0.1 * z), f"foot_{s}": (-0.02, 0.08, 0.1 * z), f"ball_{s}": (0.12, 0.03, 0.1 * z)}
        parents |= {f"clavicle_{s}": "spine_03", f"upperarm_{s}": f"clavicle_{s}", f"lowerarm_{s}": f"upperarm_{s}", f"hand_{s}": f"lowerarm_{s}", f"middle_01_{s}": f"hand_{s}"}
        parents |= {f"thigh_{s}": "pelvis", f"calf_{s}": f"thigh_{s}", f"foot_{s}": f"calf_{s}", f"ball_{s}": f"foot_{s}"}
    return skeleton(places, parents, lambda n, way: c.between((0, 1, 0), way))


def skeleton(places, parents, axes):
    joints, turns = [], {}
    for n, up in parents.items():
        to = c.ALONG.get(n)
        turns[n] = axes(n, c.sub(places[to], places[n]) if to in places else (0, 1, 0))
        if up is None:
            joints.append(c.Joint(n, None, places[n], turns[n]))
        else:
            back = c.inv(turns[up])
            joints.append(c.Joint(n, up, c.turn(back, c.sub(places[n], places[up])), c.mul(back, turns[n])))
    return c.Motion(joints, [])


def about(axis, degrees):
    h = math.radians(degrees) / 2
    return (*(x * math.sin(h) for x in axis), math.cos(h))


def stride(t):
    """Turns in the world, as they are laid over the rest: legs and arms swing, one elbow bends, the trunk leans and twists."""
    w = math.sin(2 * math.pi * t)
    legs, lean = {"l": about((0, 0, 1), 28 * w), "r": about((0, 0, 1), -28 * w)}, c.mul(about((0, 1, 0), 9 * w), about((0, 0, 1), -7))
    out = {"pelvis": about((0, 1, 0), 5 * w), "spine_01": lean, "spine_02": lean, "spine_03": lean, "clavicle_l": lean, "clavicle_r": lean, "neck_01": lean, "head": about((0, 1, 0), 20 * w)}
    for s, k in (("l", -1), ("r", 1)):
        arm = about((0, 0, 1), 24 * k * w)
        out |= {f"thigh_{s}": legs[s], f"calf_{s}": c.mul(about((0, 0, 1), -20 - 15 * k * w), legs[s]), f"foot_{s}": legs[s], f"ball_{s}": legs[s]}
        out |= {f"upperarm_{s}": arm, f"lowerarm_{s}": c.mul(about((0, 0, 1), 35), arm), f"hand_{s}": c.mul(about((0, 0, 1), 35), arm), f"middle_01_{s}": c.mul(about((0, 0, 1), 35), arm)}
    return out


def angles(q):
    """Turn to FBX angles: about X first, then Y, then Z."""
    x, y, z, w = q
    return tuple(map(math.degrees, (math.atan2(2 * (w * x + y * z), 1 - 2 * (x * x + y * y)), math.asin(max(-1, min(1, 2 * (w * y - z * x)))), math.atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z)))))


def fbx(nodes, version=7400):
    wide = version >= 7500

    def value(v):
        if isinstance(v, bytes):
            return b"R" + struct.pack("<I", len(v)) + v
        if isinstance(v, str):
            return b"S" + struct.pack("<I", len(v.encode())) + v.encode()
        if isinstance(v, int):
            return b"L" + struct.pack("<q", v)
        if isinstance(v, float):
            return b"D" + struct.pack("<d", v)
        kind, rows = v
        raw = struct.pack(f"<{len(rows)}{'q' if kind == 'l' else kind}", *rows)
        packed = zlib.compress(raw) if kind == "f" else raw
        return kind.encode() + struct.pack("<III", len(rows), int(kind == "f"), len(packed)) + packed

    head = struct.Struct("<QQQB" if wide else "<IIIB")

    def write(node, at):
        name, values, children = node
        body = b"".join(map(value, values))
        out = name.encode() + body
        for k in children:
            out += write(k, at + head.size + len(out))
        if children:
            out += bytes(head.size)
        return head.pack(at + head.size + len(out), len(values), len(body), len(name)) + out

    data = b"Kaydara FBX Binary  \x00\x1a\x00" + struct.pack("<I", version)
    for n in nodes:
        data += write(n, len(data))
    return data + bytes(head.size)


def recording(version=7400, seconds=1.0, leave_out=()):
    """The same movement as Mixamo would deliver it."""
    ours = body()
    here, rest = ours.world()
    quarter = about((0, 1, 0), -90)  # from facing +X to facing +Z
    raised = {}
    for s, side in (("l", (1, 0, 0)), ("r", (-1, 0, 0))):  # arms out to the sides
        for n in ("upperarm", "lowerarm", "hand", "middle_01"):
            raised[f"{n}_{s}"] = side
    parents = {j.name: j.parent for j in ours.joints}
    places = {}
    for j in ours.joints:
        if j.parent is None:
            places[j.name] = c.turn(quarter, here[j.name])
            continue
        step = c.turn(quarter, c.sub(here[j.name], here[j.parent]))
        if j.parent in raised and j.name in raised or j.name.startswith("middle"):
            step = tuple(math.dist(step, (0, 0, 0)) * x for x in raised[j.name])
        places[j.name] = tuple(a + b for a, b in zip(places[j.parent], step))
    scaled = {n: tuple(91.0 * x for x in p) for n, p in places.items()}  # somebody a little smaller, in centimetres
    rolls = {n: 37.0 * k for k, n in enumerate(parents)}
    theirs = skeleton(scaled, parents, lambda n, way: c.mul(c.between((0, 1, 0), way), about((0, 1, 0), rolls[n])))
    there, still = theirs.world()
    names = {ours_: f"mixamorig:{t}" for t, ours_ in c.MIXAMO.items()} | {"middle_01_l": "mixamorig:LeftHandMiddle1", "middle_01_r": "mixamorig:RightHandMiddle1"}
    # Where each bone points in the movement, asked of the game's own body; theirs has to point there too, from another rest.
    times = [seconds * k / 30 for k in range(31)]
    frames = []
    for t in times:
        turns = {}
        for n, over in stride(t / seconds).items():
            lay = c.mul(c.mul(quarter, over), c.inv(quarter))
            to = c.ALONG.get(n)
            match = (0, 0, 0, 1)
            if to in here:
                match = c.inv(c.between(c.turn(quarter, c.sub(here[to], here[n])), c.sub(places[to], places[n])))
            elif n.startswith(("ball", "head")):
                match = (0, 0, 0, 1)
            elif n.startswith("middle"):
                match = frames_match[n]
            if n.startswith("hand"):
                frames_match[n.replace("hand", "middle_01")] = match
            turns[n] = c.unit(c.mul(c.mul(lay, match), still[n]))
        frames.append(turns)
    objects, links, number = [], [], iter(range(1000, 100000))
    ids = {n: next(number) for n in parents if n not in leave_out}
    for j in theirs.joints:
        if j.name in leave_out:
            continue
        before = angles(j.q)
        row = lambda key, v: ("P", [key, "", "", "A", *map(float, v)], [])  # noqa: E731
        objects.append(("Model", [ids[j.name], names[j.name] + "\x00\x01Model", "LimbNode"], [("Properties70", [], [row("PreRotation", before), row("Lcl Translation", j.t), row("Lcl Rotation", (3.0, 2.0, 1.0))])]))
        links.append(("C", ["OO", ids[j.name], ids.get(j.parent, 0)], []))
        rows = []
        for turns in frames:
            local = c.mul(c.inv(turns[j.parent]), turns[j.name]) if j.parent else turns[j.name]
            rows.append(angles(c.unit(c.mul(c.inv(c.euler(before)), local))))
        sets = {"Lcl Rotation": rows}
        if j.parent is None:
            sets["Lcl Translation"] = [(there["pelvis"][0], there["pelvis"][1] + 2 * math.cos(4 * math.pi * t / seconds) - 2, there["pelvis"][2] + 118.3 * t) for t in times]
        for what, table in sets.items():
            node = next(number)
            objects.append(("AnimationCurveNode", [node, "R\x00\x01AnimCurveNode", ""], [("Properties70", [], [("P", ["d|X", "Number", "", "A", table[0][0]], [])])]))
            links.append(("C", ["OP", node, ids[j.name], what], []))
            for k, axis in enumerate("XYZ"):
                curve = next(number)
                objects.append(("AnimationCurve", [curve, "\x00\x01AnimCurve", ""], [("KeyTime", [("l", [round(t * TICKS) for t in times])], []), ("KeyValueFloat", [("f", [r[k] for r in table])], [])]))
                links.append(("C", ["OP", curve, node, "d|" + axis], []))
    return fbx([("Objects", [], objects), ("Connections", [], links)], version)


frames_match = {}


def points(motion, turns):
    """Direction of each bone in the world for local turns of the game's body."""
    world = {}
    for j in motion.joints:
        world[j.name] = c.mul(world[j.parent], turns[j.name]) if j.parent else turns[j.name]
    return {n: c.turn(q, (0, 1, 0)) for n, q in world.items()}


@pytest.mark.parametrize("version", [7400, 7700])
def test_a_recording_from_another_skeleton_looks_the_same_on_ours(version):
    ours, motion = body(), c.read_fbx(recording(version))
    assert [j.name for j in motion.joints][:2] == ["Hips", "Spine"]
    way, (_, rest) = c.Retarget(ours, motion), ours.world()
    (_, seconds, channels), = motion.clips
    assert abs(seconds - 1) < 1e-6 and 1.05 < way.ratio * 100 < 1.15
    for t in (0, 0.1, 0.25, 0.5, 0.8):
        got, hips = way.frame(channels, t)
        for n, d in points(ours, got).items():
            want = c.turn(c.mul(stride(t)[n], rest[n]), (0, 1, 0))
            assert math.degrees(math.acos(min(1, c.dot(d, want)))) < 0.6, (n, t)
        assert abs(hips[0] - 1.3 * t) < 0.01 and abs(hips[2]) < 1e-6  # ahead, and not to the side


def test_a_folder_becomes_clips_and_bad_files_are_named(tmp_path):
    (tmp_path / "Walking.fbx").write_bytes(recording())
    (tmp_path / "Running.fbx").write_bytes(b"; FBX 7.3.0 project file")
    (tmp_path / "Idle.fbx").write_bytes(recording()[:4000])
    (tmp_path / "my own.fbx").write_bytes(recording(seconds=0.5))
    (tmp_path / "Sitting Idle.fbx").write_bytes(recording(leave_out=("calf_l", "foot_l", "ball_l")))
    said = []
    out = c.build(tmp_path, body(), {"strike": "my own.fbx"}, said.append)
    assert set(out["clips"]) == {"walk", "strike"}, said
    assert any("Running.fbx cannot be used" in s and "FBX Binary" in s for s in said) and any("calf_l" in s for s in said)
    walk = out["clips"]["walk"]
    n = len(walk["lift"])
    assert walk["loop"] and n == 31 and abs(walk["speed"] - 1.3) < 0.02 and len(walk["bones"]["thigh_l"]) == 4 * n
    for row in walk["bones"].values():
        assert abs(c.dot(row[:4], row[-4:])) > 0.99999  # it begins again where it ends
        assert all(abs(math.dist(row[i:i + 4], (0, 0, 0, 0)) - 1) < 1e-3 for i in range(0, len(row), 4))
    assert not out["clips"]["strike"]["loop"] and len(out["from"]["walk"]["sha256"]) == 64
    json.dumps(out)


@pytest.mark.skipif(not c.SKELETON.is_file(), reason="the models are not built")
def test_the_games_own_movements_come_back_unchanged():
    ours = c.read_glb(c.SKELETON.read_bytes())
    way = c.Retarget(ours, ours)
    assert len(ours.clips) > 20
    for _, seconds, channels in ours.clips:
        for k in range(4):
            got, _ = way.frame(channels, seconds * k / 4)
            for n, q in got.items():
                if n in channels:
                    assert abs(c.dot(c.unit(channels[n](seconds * k / 4)[1]), q)) > 0.99999, n
