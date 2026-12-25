# SPDX-License-Identifier: Apache-2.0
import json
import re
from pathlib import Path

import numpy as np
import pytest

from CityAssets.core.mesh import Mesh
from CityAssets.core.skeleton import ANIMATIONS, FLOOR, ONCE, angles, clip_library, grounded, palm, rotation
from CityAssets.registry import bindings, generate, specifications
from CityAssets.validate import check

ROOT = Path(__file__).parents[2]
SPECS = specifications()
PEOPLE = [i for i, s in SPECS.items() if s["category"] == "character"]


@pytest.mark.parametrize("asset_id", SPECS)
def test_asset_is_valid_at_every_level_of_detail(asset_id):
    lods = [generate(SPECS[asset_id], n) for n in range(3)]
    assert [p for a in lods for p in check(SPECS[asset_id], a)] == []
    t = [a.triangles() for a in lods]
    assert t[0] >= t[1] >= t[2]
    # Silhouettes must agree, or assets would visibly change size when switching level.
    (a0, a1), (b0, b1) = lods[0].bounds(), lods[2].bounds()
    assert np.abs((a1 - a0) - (b1 - b0)).max() < 0.12 * (a1 - a0).max() + 0.25


@pytest.mark.parametrize("asset_id", ["patrol_car", "municipal_officer", "police_station", "bridge"])
def test_generation_is_deterministic_and_matches_the_registry(asset_id):
    a, b = generate(SPECS[asset_id], 0), generate(SPECS[asset_id], 0)
    assert a.digest() == b.digest()
    entry = next(e for e in json.loads((ROOT / "CityAssets/registry.json").read_text()) if e["id"] == asset_id)
    assert entry["lods"][0]["digest"] == a.digest()


def test_livery_changes_material_but_not_geometry():
    spec = json.loads(json.dumps(SPECS["patrol_car"]))
    spec["livery"]["paint"] = "wine"
    assert generate(spec).digest() == generate(SPECS["patrol_car"]).digest()


def test_validation_catches_broken_geometry():
    a = generate(SPECS["barrier"], 0)
    a.parts[0].faces[0] = a.parts[0].faces[0][::-1]
    assert any("winding" in p for p in check(SPECS["barrier"], a))
    a = generate(SPECS["barrier"], 0)
    a.parts[0].roles[0] = "nonsense"
    assert any("no finish" in p for p in check(SPECS["barrier"], a))
    a = generate(SPECS["sedan"], 0)
    a.parts[0].verts = [(x * 3, y, z) for x, y, z in a.parts[0].verts]
    assert any("length" in p for p in check(SPECS["sedan"], a))


@pytest.mark.parametrize("asset_id", [i for i, s in SPECS.items() if s["category"] == "fracture"])
def test_pieces_are_convex_and_fit_together(asset_id):
    """Together with the volume check in validate.py this means that they fill the panel without gaps or overlaps."""
    for lod in range(3):
        a = generate(SPECS[asset_id], lod)
        centres = []
        for p in a.parts:
            v = np.array(p.verts)
            for f in p.faces:
                q = v[list(f)]
                n = np.cross(q[1] - q[0], q[2] - q[1])
                assert ((v - q[0]) @ (n / np.linalg.norm(n))).max() < 1e-6
            centres.append(v.mean(axis=0))
        assert len({tuple(np.round(c, 4)) for c in centres}) == len(a.parts)
    a = generate(SPECS[asset_id], 0)
    a.parts.pop()
    assert any("of the panel" in p for p in check(SPECS[asset_id], a))


def test_box_volume_and_orientation():
    m = Mesh("m").box((1, 2, 3), (2, 3, 4), "paint").cleaned()
    assert m.signed_volume() == pytest.approx(24)


def test_all_people_share_one_skeleton_and_differ_in_body():
    sk = [generate(SPECS[i], 2).skeleton for i in PEOPLE]
    assert all(s.parent == sk[0].parent for s in sk)
    assert len({s.head["head"][2] for s in sk}) > 5
    names = [{p.name for p in generate(SPECS[i], 2).parts} for i in PEOPLE]
    assert all({"head", "top", "bottom", "shoes"} <= n for n in names)


@pytest.mark.parametrize("name", ANIMATIONS)
def test_animation_loops_stays_grounded_and_moves_smoothly(name):
    a = generate(SPECS["municipal_officer"], 2)
    parts = [p for p in a.parts if p.name in ("shoes", "bottom", "head") or (name in FLOOR and p.name in ("top", "arms"))]
    first = [a.skeleton.skin(p, grounded(a.skeleton, name, 0.0)) for p in parts]
    last = [a.skeleton.skin(p, grounded(a.skeleton, name, 1.0)) for p in parts]
    if name not in ONCE:
        assert all(np.abs(x - y).max() < 1e-6 for x, y in zip(first, last))
    previous = first
    for k in range(1, 25):
        now = [a.skeleton.skin(p, grounded(a.skeleton, name, k / 24)) for p in parts]
        low = min(x[:, 2].min() for x in now)
        assert -0.035 < low < (0.08 if name in ("run", "sprint") else 0.05 if name in FLOOR else 0.03)
        speed = max(np.abs(x - y).max() for x, y in zip(now, previous)) / (ANIMATIONS[name][0] / 24)
        assert speed < (18.0 if name in ("sprint", "dodge") else 9.0)  # m/s relative to the body. A sprinting toe and a rolling head peak smoothly at 14 to 17; a jump cut is faster
        previous = now


def test_browser_clips_match_the_generator():
    """The browser plays a committed export of these clips, so a change here must be exported again: python -m CityAssets clips"""
    saved, fresh = json.loads((ROOT / "Tools/command_centre/static/physical/clips.json").read_text()), clip_library()
    assert saved["bones"] == fresh["bones"]
    assert saved["clips"].keys() == fresh["clips"].keys() == ANIMATIONS.keys()
    for name, c in fresh["clips"].items():
        assert np.abs(np.array(saved["clips"][name]["rotation"]) - c["rotation"]).max() < 2e-4, name
        assert np.abs(np.array(saved["clips"][name]["offset"]) - c["offset"]).max() < 2e-4, name


def test_bindings_cover_every_name_the_simulation_uses():
    text = (ROOT / "Simulation/World/Enums.h").read_text() + (ROOT / "Physics/DamageModel.h").read_text()
    names = lambda array: set(re.findall(r'"(\w+)"', re.search(array + r"\[\] = \{(.*?)\};", text, re.S)[1]))
    b = bindings()
    assert set(b["vehicle"]) == names("kVehicleKindNames")
    assert set(b["building"]) == names("kBuildingKindNames")
    assert set(b["road"]) == names("kRoadKindNames") - {"water"}
    assert set(b["mover"]) == names("kMoverKindNames") - {"unit"}
    assert set(b["material"]) == names("kMaterialNames")
    slots = set(re.findall(r'\{"(\w+)", 0', (ROOT / "Simulation/World/Street.h").read_text()))
    assert set(b["furniture"]) == set(b["broken"]) == slots and all(k == v for k, v in b["furniture"].items())
    view = (ROOT / "Simulation/World/View.cpp").read_text()
    body = view[view.index("worksiteProps(const Damage"):view.index("std::string mapJson")]
    assert set(b["prop"]) == set(re.findall(r'"(\w+)"', body))
    assert all(a in SPECS for table in b.values() if isinstance(table, dict) for a in table.values())


def test_agencies_exist_in_a_scenario():
    keys = set()
    for f in (ROOT / "Simulation/Data").glob("*_*.json"):
        doc = json.loads(f.read_text())
        keys |= {a["key"] for a in doc.get("agencies", [])} if isinstance(doc, dict) else set()
    assert {s["agency"] for s in SPECS.values() if "agency" in s} - {"public_works"} <= keys


def test_equipment_matches_the_simulation():
    text = (ROOT / "Simulation/Establishment/Catalogue.cpp").read_text()
    prefixes = {i.split("_")[0] for i, s in SPECS.items() if s["category"] == "equipment"}
    used = {n for n in re.findall(r'"([a-z]+_[a-z0-9_]+)"', text) if n.split("_")[0] in prefixes}
    assert {i for i, s in SPECS.items() if s["category"] == "equipment"} <= used
    # Every place the simulation puts an item exists on every character, and follows a bone.
    table = text[text.index("Carry table[]"):text.index("static_assert(sizeof table")]
    sockets = set(re.findall(r'"(\w+)"', table))
    for i in PEOPLE:
        a = generate(SPECS[i], 2)
        assert sockets <= set(a.mounts)
        assert all(bone in a.skeleton.parent for bone, *_ in a.mounts.values())


def test_uniforms_exist_for_every_division():
    view = (ROOT / "Simulation/Establishment/View.cpp").read_text()
    used = set(re.findall(r'"(\w+)"', re.search(r"outfits\[\] = \{(.*?)\};", view, re.S)[1]))
    assert used == set(bindings()["uniform"])


@pytest.mark.parametrize("asset_id", ["municipal_officer", "provincial_officer", "hazard_officer"])
def test_hands_hold_long_items_with_both_hands(asset_id):
    sk = generate(SPECS[asset_id], 2).skeleton
    k = SPECS[asset_id]["physique"]["height"] / 1.75
    for name in ("ready", "aim"):
        m = sk.matrices(grounded(sk, name, 0.3))
        at = {s: (m[f"hand_{s}"] @ np.append(palm(sk, s)[0], 1))[:3] for s in "rl"}
        muzzle = m["hand_r"][:3, :3] @ palm(sk, "r")[1][:, 0]
        along = (at["l"] - at["r"]) @ muzzle
        assert 0.15 * k < along < 0.30 * k  # the supporting hand is on the fore-end, not in the air
        assert np.linalg.norm(at["l"] - at["r"] - muzzle * along) < 0.06 * k
    shield = sk.matrices(grounded(sk, "shield", 0.0))["lowerarm_l"][:3, :3] @ np.array(generate(SPECS[asset_id], 2).mounts["forearm_l"][2])
    assert np.allclose(shield, np.eye(3), atol=1e-6)


def test_angles_invert_rotation():
    for r in ((10, 20, 30), (-80, 45, 170), (5, -89, 12)):
        assert np.allclose(rotation(*angles(rotation(*r))), rotation(*r))
