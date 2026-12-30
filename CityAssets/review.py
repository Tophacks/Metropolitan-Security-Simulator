# SPDX-License-Identifier: Apache-2.0
"""Review sheets: groups of assets laid out in one scene, for people to judge."""
from __future__ import annotations

import json
import math
from functools import lru_cache

import numpy as np

from . import blender
from .core.skeleton import grip_frame, grounded, hand_pose
from .generators import characters
from .registry import ROOT, generate, merge, specifications

CIVIL = ["sedan", "hatchback", "suv", "delivery_van", "city_bus"]
POLICE = ["patrol_car", "patrol_suv", "unmarked_car", "federal_guard_suv", "armoured_response"]
WORKS = ["ambulance", "fire_engine", "tow_truck", "dump_truck", "repair_van", "excavator"]
CRAFT = ["patrol_boat", "police_helicopter", "rescue_helicopter", "cutter_vessel"]
PEOPLE = ["municipal_officer", "provincial_officer", "federal_guard", "investigative_agent", "paramedic", "firefighter", "construction_worker", "government_official", "civilian_a", "civilian_b", "civilian_c", "civilian_d", "suspect"]
SECURITY = ["police_station", "fire_station", "operations_centre", "police_headquarters", "intelligence_headquarters", "prison"]
CIVIC = ["government_building", "hospital", "railway_station", "airport_terminal", "marine_facility", "maintenance_depot"]
CITY = ["house", "shop", "school", "warehouse", "factory", "apartment", "office"]
WAYS = ["bridge", "tunnel", "road_highway", "road_arterial", "scaffold", "barrier", "street_light", "traffic_signal"]
AGENCIES = ["metropolitan", "provincial", "guard", "bureau", "marine", "coast_guard", "transit", "protective"]
PATROL = {"metropolitan": "municipal_officer", "provincial": "provincial_officer", "guard": "federal_guard", "bureau": "investigative_agent"}
PORTRAITS = ["civilian_a", "civilian_b", "civilian_c", "government_official", "paramedic", "marine_administrative", "coast_guard_administrative", "protective_administrative"]
FACE = ["", "eyeBlinkLeft eyeBlinkRight", "mouthSmileLeft mouthSmileRight eyeSquintLeft eyeSquintRight", "jawOpen browInnerUp eyeWideLeft eyeWideRight", "browDownLeft browDownRight noseSneerLeft noseSneerRight mouthFrownLeft mouthFrownRight", "mouthPucker", "mouthFunnel jawOpen:0.4", "cheekPuff eyeLookInLeft eyeLookOutRight"]
#: character, pose and view of each hand on the hands sheet
HAND_ROWS = [[("civilian_a", "", v) for v in ("back", "palm", "side")] + [("civilian_a", "relaxed", "side"), ("civilian_a", "loose_fist", "front")],
             [("government_official", p, v) for p, v in (("relaxed", "back"), ("point", "side"), ("press", "palm"))] + [("paramedic", "grip", "front"), ("coast_guard_formal", "relaxed", "back")]]
#: person, clip, moment, tool and heading on the tools sheet
USERS = [("construction_worker", "work", 0.0, "tool_pickaxe", -65), ("construction_worker", "work", 0.27, "tool_sledgehammer", -65), ("construction_worker", "work", 0.5, "tool_pickaxe", -40), ("municipal_officer", "radio", 0.1, "tool_radio", -25), ("paramedic", "radio", 0.1, "tool_radio", -60)]
#: person, clip, moment, tool, and the side each close-up is seen from (forward, left, up)
GRIPS = [("civilian_a", "work", 0.5, "tool_pickaxe", (0.8, -1.0, 0.1)), ("civilian_a", "work", 0.5, "tool_sledgehammer", (0.6, 1.0, 0.3)), ("government_official", "radio", 0.1, "tool_radio", (1.0, -0.2, 0.0)), ("government_official", "radio", 0.1, "tool_radio", (-1.0, 0.35, 0.1)), ("paramedic", "work", 0.0, "tool_pickaxe", (0.5, -1.0, 0.5))]
#: physique for the anatomy sheet; the models wear a plain fitted base layer
BODIES = [dict(height=1.58, weight=49, age=24, fat=0.21, frame=0.05), dict(height=1.66, weight=62, age=35, fat=0.27, frame=0.10), dict(height=1.64, weight=88, age=52, fat=0.40, frame=0.10), dict(height=1.76, weight=64, age=22, fat=0.12, frame=0.85), dict(height=1.80, weight=84, age=34, fat=0.15, frame=1.0), dict(height=1.76, weight=108, age=49, fat=0.35, frame=0.9), dict(height=1.70, weight=68, age=78, fat=0.24, frame=0.8)]
POSES = ["idle", "walk", "run", "limp", "crouch", "radio", "work"]


@lru_cache(maxsize=12)
def _generated(text, lod):
    return generate(json.loads(text), lod)


def place(spec, at, yaw=0.0, lod=0, livery=None):
    asset = _generated(json.dumps(spec), lod)
    ob = blender.build(asset, livery=livery)
    ob.location = at
    ob.rotation_euler = (0, 0, math.radians(yaw))
    return ob, asset


def row(ids, gap, yaw, per_row, depth, lod=0):
    """Fill rows centred on x = 0, nearest row first."""
    specs = specifications()
    items = [(specs[i], generate(specs[i], lod)) for i in ids]
    y = 0.0
    for start in range(0, len(items), per_row):
        line = items[start:start + per_row]
        c, s = abs(math.cos(math.radians(yaw))), abs(math.sin(math.radians(yaw)))
        size = [(a.bounds()[1] - a.bounds()[0]) for _, a in line]
        width = [d[0] * c + d[1] * s for d in size]
        x = -(sum(width) + gap * (len(line) - 1)) / 2
        for (spec, asset), w in zip(line, width):
            ob = blender.build(asset)
            ob.location = (x + w / 2, y, 0)
            ob.rotation_euler = (0, 0, math.radians(yaw))
            if asset.skeleton:
                blender.set_pose(ob, grounded(asset.skeleton, "idle", 0.1))
            x += w + gap
        y += depth


SHEETS = {
    "people_uniforms_patrol": lambda: uniforms("patrol"),
    "people_uniforms_administrative": lambda: uniforms("administrative"),
    "people_uniforms_formal": lambda: uniforms("formal"),
    "people_uniforms_response": lambda: uniforms("response"),
    "people_portraits": lambda: (gallery(named(PORTRAITS), 4, 0.46, 0.56), front(1.93, 7, 1.95)),
    "people_faces": lambda: (lineup(named(["civilian_b", "guard_administrative", "marine_administrative", "civilian_a"]), 0.44, -14, 1.6), front(1.655, 6, 1.78)),
    "people_expressions": lambda: (gallery([(named(["investigative_agent"], livery={"skin": "skin_4", "hair": "hair_brown"})[0], 0, s) for s in FACE], 4, 0.40, 0.50), front(1.90, 7, 1.72)),
    "people_bodies": lambda: (lineup(bodies(), 0.92, -25, None), front(0.95, 9, 6.7)),
    "people_backs": lambda: (lineup(named(["civilian_a", "municipal_officer", "provincial_officer", "transit_patrol", "coast_guard_formal", "government_official", "firefighter", "paramedic"]), 0.92, 162), front(1.0, 9, 7.2)),
    "people_lods": lambda: (lineup([(s, n) for s in named(["municipal_officer", "civilian_b"]) for n in (0, 1, 2)], 0.92, -18), front(1.0, 9, 5.8)),
    "people_materials": lambda: (lineup(named(["municipal_officer", "coast_guard_formal", "firefighter"]), 0.62, -25, 1.6), front(1.36, 4, 1.75)),
    "people_hands": lambda: (left_hands(HAND_ROWS), front(0.8, 4, 0.98)),
    "people_tools": lambda: (users(1.3), front(1.05, 9, 7.9)),
    "people_grips": lambda: (grips(), front(1.0, 4, 1.45)),
    "people_comparison": lambda: (comparison(), front(1.0, 9, 7.2)),
    "vehicles_civilian": lambda: (row(CIVIL, 0.6, -55, 5, 9), dict(camera=(0, -28, 8.0), target=(1, 0.3, 1.2), lens=30)),
    "vehicles_security": lambda: (row(POLICE, 0.5, -55, 5, 9), dict(camera=(0, -24, 6.2), target=(0, 0, 1.2), lens=30)),
    "vehicles_response": lambda: (row(WORKS, 0.9, -55, 3, 9.5), dict(camera=(0, -27, 11.5), target=(0, 3.4, 1.0), lens=42)),
    "vessels_aircraft": lambda: (row(CRAFT, 3.0, -50, 3, 26), dict(camera=(0, -52, 17), target=(0, 6, 2.0), lens=34, ground=(0.05, 0.16, 0.20))),
    "characters": lambda: (row(PEOPLE, 0.02, -78, 7, 1.7), dict(camera=(0, -10.4, 3.1), target=(0, 0.7, 1.0), lens=41)),
    "animations": lambda: (poses(), dict(camera=(0, -10.6, 1.9), target=(0, 0, 1.0), lens=46)),
    "buildings_security": lambda: (row(SECURITY, 14, 20, 3, 78), dict(camera=(0, -190, 105), target=(0, 26, 10), lens=38)),
    "buildings_civic": lambda: (row(CIVIC, 16, 20, 3, 88), dict(camera=(0, -230, 125), target=(0, 32, 10), lens=36)),
    "buildings_city": lambda: (row(CITY, 12, 20, 4, 62), dict(camera=(0, -190, 85), target=(0, 26, 32), lens=36)),
    "infrastructure": lambda: (ways(), dict(camera=(30, -118, 44), target=(4, 4, 16), lens=30)),
}


def lineup(items, gap, yaw=0.0, level=None, pose="idle"):
    """Specs from left to right as seen from +X. `level` puts every head at that height."""
    for i, item in enumerate(items):
        spec, lod, shapes = item + ("",) * (3 - len(item)) if isinstance(item, tuple) else (item, 0, "")
        ob, a = place(spec, (0, (i - (len(items) - 1) / 2) * gap, 0), yaw, lod)
        if level is not None:
            ob.location.z = level - a.skeleton.head["head"][2]
        if pose:
            blender.set_pose(ob, grounded(a.skeleton, pose, 0.1))
        for word in shapes.split():
            name, _, amount = word.partition(":")
            for part in ob.children:
                keys = getattr(part.data, "shape_keys", None)
                if keys and name in keys.key_blocks:
                    keys.key_blocks[name].value = float(amount or 1)


def users(gap=1.35):
    specs = specifications()
    for i, (name, clip, t, tool, yaw) in enumerate(USERS):
        ob, a = place(specs[name], (0, (i - (len(USERS) - 1) / 2) * gap, 0), yaw)
        blender.set_pose(ob, grounded(a.skeleton, clip, t))
        held, _ = place(specs[tool], (0, 0, 0))
        blender.attach(held, ob)


def grips(gap=0.29):
    """Hands around their tools, cut off at the forearm."""
    specs = specifications()
    for i, (name, clip, t, tool, view) in enumerate(GRIPS):
        a = generate(specs[name], 0)
        a.parts = [p for p in a.parts if p.name == "arms"]
        sk, pose = a.skeleton, grounded(a.skeleton, clip, t)
        ends = [(np.array(sk.head[f"hand_{s}"]), np.array(sk.tail[f"hand_{s}"])) for s in ("lr" if clip == "work" else "r")]
        ob = blender.build(a)
        for part in (o for o in ob.children_recursive if o.type == "MESH"):
            blender.trim(part, lambda p: any((np.array(p) - w) @ (e - w) > -0.05 * np.linalg.norm(e - w) and p[1] * w[1] > 0 for w, e in ends))
        blender.set_pose(ob, pose)
        held, _ = place(specs[tool], (0, 0, 0))
        blender.attach(held, ob)
        held.parent, held.matrix_parent_inverse = ob, ob.matrix_world.inverted()
        mid, along, _ = grip_frame(sk, sk.matrices(pose))
        toward = np.array(view) / np.linalg.norm(view)
        up = along - toward * (along @ toward)
        up /= np.linalg.norm(up)
        blender.turn(ob, np.stack((toward, np.cross(up, toward), up)), mid - along * (0.09 if clip == "work" else 0), (0, (i - (len(GRIPS) - 1) / 2) * gap, 1.0))


def left_hands(rows, gap=0.19, rise=0.26):
    """Left hands cut off above the wrist, seen from chosen sides in chosen poses."""
    specs = specifications()
    for n, line in enumerate(rows):
        for c, (name, pose, view) in enumerate(line):
            a = generate(specs[name], 0)
            a.parts = [p for p in a.parts if p.name == "arms"]
            wrist = np.array(a.skeleton.head["hand_l"])
            along = np.array(a.skeleton.tail["hand_l"]) - wrist
            along /= np.linalg.norm(along)
            x = np.array((1.0, 0, 0))
            palm = np.cross(along, x)
            toward = {"back": -palm, "palm": palm, "side": x * 0.9 + palm * 0.25, "front": palm * 0.7 + along * 0.6 + x * 0.4}[view]
            up = palm * 0.6 - along if view == "front" else -along
            ob = blender.build(a)
            for part in (o for o in ob.children_recursive if o.type == "MESH"):
                blender.trim(part, lambda p: p[1] > 0 and (np.array(p) - wrist) @ along > -0.05)
            if pose:
                blender.set_pose(ob, hand_pose(pose))
            toward = toward / np.linalg.norm(toward)
            up = up - toward * (up @ toward)
            up /= np.linalg.norm(up)
            blender.turn(ob, np.stack((toward, np.cross(up, toward), up)), wrist + along * 0.075, (0, (c - (len(line) - 1) / 2) * gap, ((len(rows) - 1) / 2 - n) * rise + 0.8))


def gallery(items, per_row, gap, rise, yaw=-12):
    """Portraits in rows: each further row stands behind and above the one before."""
    rows = [items[i:i + per_row] for i in range(0, len(items), per_row)]
    for n, line in enumerate(rows):
        before = set(blender.bpy.data.objects)
        lineup(line, gap, yaw, 1.6)
        for ob in set(blender.bpy.data.objects) - before:
            if ob.parent is None:
                ob.location.x -= n * 0.9
                ob.location.z += n * rise


def named(ids, **over):
    specs = specifications()
    return [merge(specs[i], over) for i in ids]


def bodies():
    return [dict(id=f"body_{i}", category="character", generator="character", physique=p, face={"seed": f"body {i}"}, outfit={"top": "base", "sleeves": "short", "bottom": "shorts", "shoes": "trainers", "hair": "crop" if p["frame"] > 0.5 else "bun"},
                 livery={"top": "body_suit", "legs": "body_suit", "shoes": "white", "skin": f"skin_{(i * 2) % 6 + 1}", "hair": "hair_grey" if p["age"] > 60 else "hair_dark"}) for i, p in enumerate(BODIES)]


def front(height, distance, width, size=(1600, 900)):
    """Camera on +X that frames `width` metres."""
    return dict(camera=(distance, 0, height + 0.05), target=(0, 0, height), lens=36 * distance / width, azimuth=30, elevation=38)


def uniforms(kind):
    ids = [PATROL.get(a, f"{a}_patrol") if kind == "patrol" else f"{a}_{kind}" for a in AGENCIES]
    return lineup(named(ids), 0.86, -18), front(1.0, 9, 7.0)


def comparison(folder=ROOT / "Exports" / "before"):
    """The previous generator's models (exported earlier into `folder`) beside today's."""
    ids = ["municipal_officer", "federal_guard", "firefighter", "civilian_b"]
    if not all((folder / f"{i}_LOD0.glb").exists() for i in ids):
        raise FileNotFoundError(f"put the earlier *_LOD0.glb files in {folder} first")
    for i, name in enumerate(ids):
        y = (i - 1.5) * 1.75
        root = blender.load(folder / f"{name}_LOD0.glb")
        root.location, root.rotation_euler = (0, y - 0.42, 0), (0, 0, math.radians(-18))
        ob, a = place(specifications()[name], (0, y + 0.42, 0), -18)
        blender.set_pose(ob, grounded(a.skeleton, "idle", 0.1))


def poses():
    specs = specifications()
    phase = {"walk": 0.0, "run": 0.93, "limp": 0.52, "work": 0.5}
    for i, name in enumerate(POSES):
        ob, a = place(specs[["civilian_a", "municipal_officer", "suspect", "civilian_c", "provincial_officer", "federal_guard", "construction_worker"][i]], ((i - 3) * 1.05, 0, 0), -35)
        blender.set_pose(ob, grounded(a.skeleton, name, phase.get(name, 0.1)))


def ways():
    s = specifications()
    place(s["bridge"], (0, 60, 0))
    place(s["tunnel"], (-46, 4, 0.05), -60)
    place(s["road_arterial"], (4, -10, 0.05), 0)
    place(s["road_arterial"], (28, -10, 0.05), 0)
    place(s["road_street"], (16, -34, 0.05), 0)
    place(s["road_street"], (40, -34, 0.05), 0)
    for x in (0, 16, 32):
        place(s["street_light"], (x, 1.0, 0.19), -90)
    place(s["traffic_signal"], (38, -18, 0.19), 90)
    place(s["scaffold"], (6, -24, 0.05), 0)
    for i in range(4):
        place(s["barrier"], (8 + i * 2.6, -34, 0.05), 0)
    place(s["excavator"], (24, -33, 0.05), 200)
    place(s["dump_truck"], (36, -35, 0.05), 180)
    place(s["sedan"], (10, -13, 0.05), 0)
    place(s["patrol_car"], (22, -6.8, 0.05), 180)
    place(s["city_bus"], (30, -13.5, 0.05), 0)


#: sheets that show faces closely enough to need the full texture
CLOSE = ("people_portraits", "people_faces", "people_expressions", "people_materials", "people_hands", "people_grips")


def sheet(name, path, size=(1600, 900), samples=40):
    blender.reset()
    if name not in CLOSE:
        characters.FACE_PIXELS = (384, 256, 256)
    _, view = SHEETS[name]()
    blender.stage(size, samples=samples, **view)
    blender.render(path)
