# SPDX-License-Identifier: Apache-2.0
"""Review sheets: groups of assets laid out in one scene, for people to judge."""
from __future__ import annotations

import math

from . import blender  # bpy first: it is what makes mathutils importable
import mathutils  # isort: skip
from .core.skeleton import grounded
from .registry import generate, specifications

CIVIL = ["sedan", "hatchback", "suv", "delivery_van", "city_bus"]
POLICE = ["patrol_car", "patrol_suv", "unmarked_car", "federal_guard_suv", "armoured_response"]
WORKS = ["ambulance", "fire_engine", "tow_truck", "dump_truck", "repair_van", "excavator"]
CRAFT = ["patrol_boat", "police_helicopter", "rescue_helicopter", "cutter_vessel"]
PEOPLE = ["municipal_officer", "provincial_officer", "federal_guard", "investigative_agent", "paramedic", "firefighter", "construction_worker", "government_official", "civilian_a", "civilian_b", "civilian_c", "civilian_d", "suspect"]
SECURITY = ["police_station", "fire_station", "operations_centre", "police_headquarters", "intelligence_headquarters", "prison"]
CIVIC = ["government_building", "hospital", "railway_station", "airport_terminal", "marine_facility", "maintenance_depot"]
CITY = ["house", "shop", "school", "warehouse", "factory", "apartment", "office"]
WAYS = ["bridge", "tunnel", "road_highway", "road_arterial", "scaffold", "barrier", "street_light", "traffic_signal"]
ARMS = ["sidearm_aldane_p4", "sidearm_corvane_s9", "device_lumenar_arc", "device_lumenar_arc2", "spray_fenwick_mist", "baton_greywell", "carbine_aldane_k7", "carbine_hexley_strand", "rifle_tarnfield_warden", "rifle_corvane_r2", "shotgun_tarnfield_bulwark", "precision_tarnfield_longview"]
WORN = ["armour_greywell_shift", "armour_orrin_guardian", "armour_orrin_bastion", "armour_hexley_carapace", "helmet_fenwick_dome", "helmet_orrin_crest", "goggles_fenwick_clearline", "respirator_fenwick", "respirator_hexley_aerie", "shield_orrin_rampart", "shield_fenwick_round"]
TOOLS = ["radio_brightmoor_link", "radio_lumenar_chorus", "camera_brightmoor_witness", "camera_lumenar_iris", "restraints_greywell", "flashlight_brightmoor_beam", "binoculars_brightmoor_scout", "medkit_caldera_field", "medkit_caldera_responder", "rescue_caldera_ropeworks", "comms_brightmoor_relay", "comms_lumenar_mast", "robot_hexley_burrow"]
SPECIALISTS = ["traffic_officer", "response_officer", "public_order_officer", "canine_officer", "flight_officer", "marine_officer", "hazard_officer", "rescue_officer", "forensic_officer"]
#: people with equipment: (character, pose, [(item, socket)])
KITTED = [
    ("municipal_officer", "present", [("armour_greywell_shift", "chest"), ("sidearm_aldane_p4", "hip_r"), ("device_lumenar_arc", "hand_r"), ("baton_greywell", "belt_l"), ("radio_brightmoor_link", "shoulder_l"), ("camera_brightmoor_witness", "sternum")]),
    ("response_officer", "aim", [("armour_orrin_bastion", "chest"), ("helmet_orrin_crest", "head"), ("goggles_fenwick_clearline", "head"), ("carbine_hexley_strand", "hand_r"), ("sidearm_corvane_s9", "hip_r")]),
    ("response_officer", "ready", [("armour_hexley_carapace", "chest"), ("helmet_orrin_crest", "head"), ("respirator_hexley_aerie", "head"), ("rifle_corvane_r2", "hand_r"), ("medkit_caldera_field", "back_low")]),
    ("public_order_officer", "shield", [("armour_orrin_bastion", "chest"), ("helmet_fenwick_dome", "head"), ("shield_orrin_rampart", "forearm_l"), ("baton_greywell", "hand_r")]),
    ("rescue_officer", "treat", [("medkit_caldera_responder", "back_low"), ("radio_lumenar_chorus", "shoulder_l")]),
    ("provincial_officer", "idle", [("armour_orrin_guardian", "chest"), ("rifle_tarnfield_warden", "back"), ("sidearm_corvane_s9", "hip_r"), ("flashlight_brightmoor_beam", "hand_l")]),
    ("hazard_officer", "radio", [("armour_orrin_bastion", "chest"), ("helmet_fenwick_dome", "head"), ("robot_hexley_burrow", "ground")]),
]
POSES = ["idle", "walk", "run", "limp", "crouch", "radio", "work"]


def equip(ob, items):
    """Attach items to the sockets of a character and hide the clothes they replace."""
    specs = specifications()
    for item, socket in items:
        i = blender.build(generate(specs[item], 0))
        i.parent = next(c for c in ob.children if c.name.split(".")[0] == f"SOCKET_{socket}")
        covers = ("vest",) if item.startswith("armour") else ("headwear",) if item.startswith("helmet") else ()
        for c in ob.children:
            if c.name.split(".")[0] in covers:
                c.hide_render = True


def kitted():
    specs = specifications()
    for n, (who, pose, items) in enumerate(KITTED):
        ob, a = place(specs[who], ((n - (len(KITTED) - 1) / 2) * 1.12 - 0.35, 0, 0), -40)
        equip(ob, items)
        blender.set_pose(ob, grounded(a.skeleton, pose, 0.1))


def display(ids, columns, dx, dz, yaw=0.0):
    """Items in front of a wall, side view, evenly spaced."""
    specs = specifications()
    for n, i in enumerate(ids):
        asset = generate(specs[i], 0)
        lo, hi = asset.bounds()
        c, r = n % columns, n // columns
        t = math.radians(yaw)
        x, y, z = (lo + hi) / 2
        ob = blender.build(asset)
        ob.location = ((c - (columns - 1) / 2) * dx - x * math.cos(t) + y * math.sin(t), -x * math.sin(t) - y * math.cos(t), -r * dz - z)
        ob.rotation_euler = (0, 0, t)


def place(spec, at, yaw=0.0, lod=0, livery=None):
    asset = generate(spec, lod)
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
    "vehicles_civilian": lambda: (row(CIVIL, 0.6, -55, 5, 9), dict(camera=(0, -28, 8.0), target=(1, 0.3, 1.2), lens=30)),
    "vehicles_security": lambda: (row(POLICE, 0.5, -55, 5, 9), dict(camera=(0, -24, 6.2), target=(0, 0, 1.2), lens=30)),
    "vehicles_response": lambda: (row(WORKS, 0.9, -55, 3, 9.5), dict(camera=(0, -27, 11.5), target=(0, 3.4, 1.0), lens=42)),
    "vessels_aircraft": lambda: (row(CRAFT, 3.0, -50, 3, 26), dict(camera=(0, -52, 17), target=(0, 6, 2.0), lens=34, ground=(0.05, 0.16, 0.20))),
    "characters": lambda: (row(PEOPLE, 0.02, -78, 7, 1.7), dict(camera=(0, -10.4, 3.1), target=(0, 0.7, 1.0), lens=41)),
    "equipment_weapons": lambda: (display(ARMS, 3, 1.25, 0.40, 14), dict(camera=(0, -5.2, -0.1), target=(0, 0, -0.60), lens=48, ground_z=-1.75)),
    "equipment_protection": lambda: (display(WORN, 6, 0.74, 1.15, -50), dict(camera=(0, -6.0, 0.4), target=(0, 0, -0.62), lens=46, ground_z=-1.95)),
    "equipment_tools": lambda: (display(TOOLS, 7, 0.62, 0.84, -45), dict(camera=(0, -5.2, 0.4), target=(0, 0, -0.42), lens=44, ground_z=-1.25)),
    "characters_specialist": lambda: (row(SPECIALISTS, 0.02, -78, 9, 1.7), dict(camera=(0, -13.5, 2.4), target=(0, 0.2, 0.95), lens=39)),
    "characters_equipped": lambda: (kitted(), dict(camera=(0, -12.0, 2.0), target=(0, 0, 0.98), lens=44)),
    "animations": lambda: (poses(), dict(camera=(0, -10.6, 1.9), target=(0, 0, 1.0), lens=46)),
    "buildings_security": lambda: (row(SECURITY, 14, 20, 3, 78), dict(camera=(0, -190, 105), target=(0, 26, 10), lens=38)),
    "buildings_civic": lambda: (row(CIVIC, 16, 20, 3, 88), dict(camera=(0, -230, 125), target=(0, 32, 10), lens=36)),
    "buildings_city": lambda: (row(CITY, 12, 20, 4, 62), dict(camera=(0, -190, 85), target=(0, 26, 32), lens=36)),
    "destruction": lambda: (broken(), dict(camera=(1.6, -19.5, 7.5), target=(1.6, 1.0, 1.5), lens=31)),
    "infrastructure": lambda: (ways(), dict(camera=(30, -118, 44), target=(4, 4, 16), lens=30)),
}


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


def broken():
    """Each panel three ways: whole, struck, and struck harder. Lost pieces lie in front of the wall. Below: furniture before and after."""
    s = specifications()
    for k, name in enumerate(["masonry", "concrete", "timber", "cladding"]):
        ob, asset = place(s[f"fracture_{name}"], (-8.7 + 5.0 * k, 4.0, 0), -90)
        collapse(ob, asset, (0.0, 1.9 - 0.3 * k), 0.9 + 0.12 * k)
    for k in range(3):
        ob, asset = place(s["fracture_glass"], (9.3 + 1.8 * k, 3.2, 0.5), -90)
        collapse(ob, asset, (0, 0.8), 0.42 * k, fall=False)
    ob, asset = place(s["fracture_asphalt"], (10.8, -1.4, 0.19))
    collapse(ob, asset, (0.2, 0.2), 1.1, fall=False)
    for k, name in enumerate(["bench", "litter_bin", "street_light"]):
        place(s[name], (-8.6 + 6.2 * k, -1.0, 0), -90)
        place(s[name + "_broken"], (-5.8 + 6.2 * k, -2.0, 0), -90)


def collapse(ob, asset, centre, radius, fall=True):
    for i, (part, child) in enumerate(zip(asset.parts, ob.children)):
        lo, hi = part.bounds()
        mid = (lo + hi) / 2
        flat = asset.id == "fracture_asphalt"
        away = math.hypot(mid[0 if flat else 1] - centre[0], mid[1 if flat else 2] - centre[1])
        if away < radius and fall:  # on the ground in front of the wall, lying on its back
            turn = mathutils.Euler((0, math.radians(-90 + 9 * math.sin(i)), i * 1.3), "XYZ")
            rest = mathutils.Vector((1.0 + 0.7 * math.sin(i * 2.4), 1.2 * math.sin(i * 5.1), 0.12 + (hi[0] - lo[0]) / 2))
            child.location = rest - turn.to_matrix() @ mathutils.Vector(mid)
            child.rotation_euler = turn
        elif away < radius:
            child.hide_render = True
        elif away < radius * 1.35 and radius > 0:
            child.location = (0, 0, -0.04) if flat else (0.05, 0, 0)
            child.rotation_euler = (0.03, 0.02, 0)


def sheet(name, path, size=(1600, 900), samples=40):
    blender.reset()
    _, view = SHEETS[name]()
    blender.stage(size, samples=samples, **view)
    blender.render(path)
