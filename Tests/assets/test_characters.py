# SPDX-License-Identifier: Apache-2.0
"""Characters: anatomy, faces, clothing, rigging and compatibility with the rest of the project."""
import copy
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from CityAssets.core.mesh import Mesh
from CityAssets.core.skeleton import ANIMATIONS, HANDLE, HANDS, SECOND_GRIP, grip_frame, grounded, hand_pose
from CityAssets.core.texture import TILES, strands, tile
from CityAssets.people import evaluate, insignia
from CityAssets.people.anatomy import body, pack
from CityAssets.people.hair import STYLES, hair_parts
from CityAssets.people.hands import RADIUS, Hand, hands
from CityAssets.people.head import GENES, Head, genes
from CityAssets.people.skin import hairline
from CityAssets.people.wardrobe import TOPS
from CityAssets.registry import generate, specifications
from CityAssets.validate import check

ROOT = Path(__file__).parents[2]
SPECS = specifications()
PEOPLE = {i: s for i, s in SPECS.items() if s["category"] == "character"}
#: ids that the simulation, the observer and the Unreal bridge refer to by name
FIRST = ["civilian_a", "civilian_b", "civilian_c", "civilian_d", "suspect", "municipal_officer", "provincial_officer", "federal_guard", "investigative_agent", "paramedic", "firefighter", "construction_worker", "government_official"]
#: bones the first generator shipped with
BONES = {"root": None, "pelvis": "root", "spine_01": "pelvis", "spine_02": "spine_01", "spine_03": "spine_02", "neck_01": "spine_03", "head": "neck_01",
         **{f"{b}_{s}": (p if p == "spine_03" or p == "pelvis" else f"{p}_{s}") for s in "lr" for b, p in (("clavicle", "spine_03"), ("upperarm", "clavicle"), ("lowerarm", "upperarm"), ("hand", "lowerarm"), ("thigh", "pelvis"), ("calf", "thigh"), ("foot", "calf"), ("ball", "foot"))}}


@pytest.fixture(scope="module")
def officer():
    return generate(SPECS["municipal_officer"], 0)


def test_first_ids_bones_and_sockets_are_kept(officer):
    assert set(FIRST) <= set(PEOPLE)
    assert BONES.items() <= officer.skeleton.parent.items()
    assert {"hand_r", "hand_l", "head", "back"} <= set(officer.sockets)


@pytest.mark.parametrize("asset_id", PEOPLE)
def test_body_is_plausible_and_weighs_what_was_asked(asset_id):
    assert evaluate.implausible(body(PEOPLE[asset_id]["physique"])) == []


def test_height_weight_and_composition_change_the_body():
    m = lambda **p: evaluate.proportions(body({"height": 1.75, "weight": 75, "fat": 0.2, "frame": 0.8, "age": 35, **p}))
    base = m()
    assert m(weight=95, fat=0.32)["waist_girth"] > base["waist_girth"] + 0.08
    assert m(weight=95, fat=0.12)["upper_arm_girth"] > base["upper_arm_girth"] + 0.02  # same weight, more muscle
    assert m(weight=95, fat=0.12)["waist_girth"] < m(weight=95, fat=0.32)["waist_girth"]
    assert m(frame=0.0)["hip_girth"] / m(frame=0.0)["waist_girth"] > base["hip_girth"] / base["waist_girth"]
    assert body({"height": 1.90}).skeleton.head["head"][2] > body({"height": 1.60}).skeleton.head["head"][2] + 0.25


def test_implausible_bodies_are_reported():
    assert evaluate.implausible(body({"height": 1.75, "weight": 200, "fat": 0.2, "frame": 0.8, "age": 35}))


def test_faces_follow_their_seed():
    assert genes("a") == genes("a") != genes("b")
    assert set(genes("a")) == set(GENES)
    bd = body({})
    grid = np.random.default_rng(0).uniform((0.05, -0.05, 0.0), (0.12, 0.05, 0.17), (400, 3))
    d = [Head(bd, s).field(grid) for s in ("a", "a", "b")]
    assert (d[0] == d[1]).all() and np.abs(d[0] - d[2]).max() > 0.001
    old = Head(body({"age": 75}), "a")
    assert np.abs(old.relief(grid)).max() > 2 * np.abs(Head(bd, "a").relief(grid)).max()


def test_same_specification_gives_the_same_mesh_in_a_new_process():
    code = "from CityAssets.registry import *; print(generate(specifications()['civilian_b'], 1).digest())"
    seen = {subprocess.run([sys.executable, "-c", code], cwd=ROOT, capture_output=True, text=True, check=True, env={"PYTHONHASHSEED": s, "PATH": ""}).stdout for s in ("1", "2")}
    assert seen == {generate(SPECS["civilian_b"], 1).digest() + "\n"}


def test_noise_in_the_last_digit_does_not_change_the_weights():
    """Processors round differently, and a digest has to be the same on all of them."""
    tie = lambda e: pack({"hand_l": np.array([0.5 + e]), "lowerarm_l": np.array([0.5 - e])}, 1)
    assert [n for n, _ in tie(1e-15)[0]] == [n for n, _ in tie(-1e-15)[0]] == ["hand_l", "lowerarm_l"]


def test_every_agency_has_four_distinct_uniforms():
    table = {}
    for s in PEOPLE.values():
        if "agency" in s and "division" not in s:
            table.setdefault(s["agency"], []).append(s)
    for agency in ("metropolitan_police", "provincial_police", "federal_guard", "investigative_bureau", "marine_police", "coast_guard", "transit_police", "protective_services"):
        worn = [json.dumps({k: v for k, v in s["outfit"].items() if k != "hair"}, sort_keys=True) for s in table[agency]]
        assert len(set(worn)) == 4, agency
        # Officers of a division are dressed for its work, which none of the four uniforms may already be.
        special = [json.dumps({k: v for k, v in s["outfit"].items() if k != "hair"}, sort_keys=True) for s in PEOPLE.values() if s.get("agency") == agency and "division" in s]
        assert len(set(special) - set(worn)) == len(special), agency
    look = lambda s: (s["livery"]["top"], s["livery"]["legs"], s["livery"].get("hat"), s["livery"].get("trouser_stripe"))
    formal = [look(s) for i, s in PEOPLE.items() if i.endswith("_formal")]
    assert len(formal) == 8 == len(set(formal))


def test_agency_marks_are_all_different():
    marks = [insignia.MARKS[a][1:3] for a in insignia.MARKS]
    assert len({m[1] for m in marks}) == len(marks)
    pictures = [insignia.atlas(a, size=64) for a in insignia.MARKS]
    assert all(np.abs(a - b).mean() > 0.01 for i, a in enumerate(pictures) for b in pictures[:i])
    assert all(p.min() >= 0 and p.max() <= 1 for p in pictures)


@pytest.mark.parametrize("top", [t for t in TOPS if t != "base"])
def test_equipment_is_interchangeable(top):
    """Any top works with any body, vest and kit, without changing the specification format."""
    spec = copy.deepcopy(PEOPLE["civilian_b"])
    pick = list(TOPS).index(top)
    spec["agency"] = "transit_police"
    spec["physique"].update(weight=90, fat=0.38)
    spec["outfit"].update(top=top, bottom=["trousers", "cargo", "slacks"][pick % 3], vest=[None, "duty", "hi_vis", "life_jacket", "armour"][pick % 5], headwear=["cap", "beret", "helmet", "peaked_cap", "knit_cap", "campaign_hat"][pick % 6], rank=["bar:2", "chevron:2", "pip:3"][pick % 3], epaulettes=True, gear=["belt", "badge", "name", "radio", "gloves", ["bag", "air_tank", "tie"][pick % 3]])
    assert check(spec, generate(spec, 1)) == []


@pytest.mark.parametrize("asset_id", ["municipal_officer", "marine_response", "civilian_b", "firefighter", "coast_guard_response"])
def test_clothing_keeps_its_volume_in_motion(asset_id):
    assert evaluate.torn(evaluate.deformation(generate(PEOPLE[asset_id], 1), phases=3)) == []


@pytest.mark.parametrize("lod", [0, 1, 2])
@pytest.mark.parametrize("asset_id", ["civilian_b", "municipal_officer", "firefighter", "guard_formal", "provincial_officer", "transit_response"])
def test_hems_and_sleeves_do_not_close_to_a_point(asset_id, lod):
    """A ring of points that all coincide loses its faces, which leaves an open rim."""
    for part in generate(PEOPLE[asset_id], lod).parts:
        if part.name in ("top", "bottom"):
            assert len(evaluate._rims(part)) == 0, part.name


@pytest.mark.parametrize("asset_id", [i for i, s in PEOPLE.items() if s["outfit"].get("headwear")])
def test_heads_fit_inside_their_hats(asset_id):
    """Seen from above, as in the observer, hair must not show through the crown."""
    assert evaluate.through_hat(generate(PEOPLE[asset_id], 2)) < 0


@pytest.mark.parametrize("asset_id", ["civilian_a", "municipal_officer", "transit_formal", "government_official"])
def test_neck_ends_inside_the_clothes(asset_id):
    """Skin below the collar must not come through the upper back."""
    asset = generate(PEOPLE[asset_id], 0)
    parts = {p.name: p for p in asset.parts}
    neck, top = np.array(parts["head"].verts), np.array(parts["top"].verts)
    back = lambda v, z: v[(np.abs(v[:, 1]) < 0.03) & (np.abs(v[:, 2] - z) < 0.008) & (v[:, 0] < 0), 0]
    seen = 0
    for z in np.arange(neck[:, 2].min(), PEOPLE[asset_id]["physique"]["height"] * 0.840, 0.01):
        if len(back(neck, z)) and len(back(top, z)):
            assert back(neck, z).min() > back(top, z).min()
            seen += 1
    assert seen


def test_volume_counts_open_rims_as_closed():
    """A box without its lid still has the volume of the box, so open garments are really measured."""
    v = np.array([(x, y, z) for z in (0, 1) for x, y in ((0, 0), (2, 0), (2, 3), (0, 3))], float)
    box = Mesh("box", verts=v.tolist(), faces=[(3, 2, 1, 0), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)])
    rims = evaluate._rims(box)
    assert len(rims) == 4
    assert evaluate.volume(v + 5, evaluate.triangles(box), rims) == pytest.approx(6)


def test_blend_shapes_do_what_they_say(officer):
    head = next(p for p in officer.parts if p.name == "head")
    rest = evaluate.eye_exposure(officer)
    assert rest > 60
    assert evaluate.eye_exposure(officer, "eyeBlinkLeft") < 0.05 * rest
    assert evaluate.eye_exposure(officer, "eyeWideLeft") > 1.1 * rest
    assert evaluate.eye_exposure(officer, "eyeBlinkRight") == pytest.approx(rest)  # the other eye stays open
    v = np.array(head.verts)
    lips = np.array(sorted({i for f, r in zip(head.faces, head.roles) if r == "face_lips" for i in f}))
    assert head.morphs["jawOpen"][lips][:, 2].min() < -0.010
    assert head.morphs["mouthSmileLeft"][lips][:, 2].max() > 0.003 > abs(head.morphs["mouthSmileLeft"][lips][v[lips][:, 1] < -0.012][:, 2]).max()
    still = v[:, 2] > v[:, 2].max() - 0.03
    assert all(np.abs(d[still]).max() < 0.002 for d in head.morphs.values())


def test_hands_have_five_jointed_fingers(officer):
    arms = next(p for p in officer.parts if p.name == "arms")
    used = {b for w in arms.bones for b, _ in w}
    assert {f"{f}_0{i}_{s}" for f in ("thumb", "index", "middle", "ring", "pinky") for i in (1, 2, 3) for s in "lr"} <= used


@pytest.mark.parametrize("lod", (0, 1, 2))
@pytest.mark.parametrize("grow", (0.0, 0.003))
def test_each_hand_is_one_closed_surface(lod, grow):
    """Fingers, palm and a bare arm share their vertices, and no edge is open or wound against its neighbour."""
    for sleeve in (None, 0.4):
        m = Mesh("hands")
        hands(m, body({}), lod, nail=None, grow=grow, sleeve=sleeve)
        assert len(m.islands()) == 2
        edges = [(f[i - 1], f[i]) for f in m.faces for i in range(len(f))]
        assert len(set(edges)) == len(edges) and {(b, a) for a, b in edges} == set(edges)
        v = np.array(m.verts)
        half = len(v) // 2
        assert np.allclose(v[:half] * (1, -1, 1), v[half:])
        assert all(m._face_volumes()[g].sum() > 0 for g in m.islands())


@pytest.mark.parametrize("name", [None, *HANDS])
def test_fingers_do_not_pass_through_each_other(name):
    for shape in ({}, dict(height=1.93, weight=108, frame=1.0), dict(height=1.55, weight=50, frame=0.0)):
        contact = evaluate.hand_contact(body(shape), name)
        assert max(contact.values()) < 2.0, contact


def test_hand_poses_close_the_fingers_toward_the_palm():
    """The gap between fingertip and palm shrinks from open to relaxed to fist, and pointing leaves only the index finger out."""
    bd = body({})
    hand, sk = Hand(bd), bd.skeleton

    def gap(name):
        mats = sk.matrices(hand_pose(name))
        tips = {f: hand.local((mats[f"{f}_03_l"] @ np.append(sk.tail[f"{f}_03_l"], 1))[:3]) for f in ("index", "middle", "ring", "pinky")}
        right = sk.matrices(hand_pose(name))["index_03_r"] @ np.append(sk.tail["index_03_r"], 1)
        assert np.allclose(right[:3] * (1, -1, 1), hand.world(tips["index"])), "the right hand mirrors the left"
        return {f: float(t[1]) for f, t in tips.items()}

    wide, rest, fist, point = (gap(n) for n in ("open", "relaxed", "loose_fist", "point"))
    assert all(wide[f] > rest[f] > fist[f] + 0.15 for f in wide)
    assert point["index"] > 0.9 and point["middle"] < 0.7


def test_palms_face_the_body(officer):
    """On a hanging arm fingers curl toward the thigh with the thumb in front. The other way round is a left hand on a right arm."""
    sk = officer.skeleton
    mats = sk.matrices(ANIMATIONS["idle"][1](0.0))
    at = lambda bone, ends: (mats[bone] @ np.append(ends[bone], 1))[:3]
    for s, sign in (("l", 1), ("r", -1)):
        knuckle, tip, thumb, little = at(f"middle_01_{s}", sk.head), at(f"middle_03_{s}", sk.tail), at(f"thumb_03_{s}", sk.tail), at(f"pinky_01_{s}", sk.head)
        assert sign * tip[1] < sign * knuckle[1] - 0.02
        assert thumb[0] > little[0] + 0.03


def _wrist(sk, mats, side):
    """Degrees between forearm and hand."""
    way = lambda b: mats[b][:3, :3] @ (np.array(sk.tail[b]) - np.array(sk.head[b])) / np.linalg.norm(np.array(sk.tail[b]) - np.array(sk.head[b]))
    return np.degrees(np.arccos(np.clip(way(f"lowerarm_{side}") @ way(f"hand_{side}"), -1, 1)))


@pytest.mark.parametrize("person", sorted(PEOPLE))
def test_both_hands_stay_on_the_tool(person):
    """In the working swing the left hand holds the handle exactly where it should, and no wrist bends further than a wrist can."""
    sk = body(PEOPLE[person]["physique"]).skeleton
    before = None
    for t in np.arange(0, 1, 1 / 24):
        pose = grounded(sk, "work", t)
        mats = sk.matrices(pose)
        at, along, palm = grip_frame(sk, mats)
        other, way, _ = grip_frame(sk, mats, "l")
        assert np.linalg.norm(other - (at - along * SECOND_GRIP)) < 0.002 and way @ along > 0.999
        assert abs(at[1]) < 0.03 and palm[1] > 0.99, "the tool leaves the plane of the swing"
        assert max(_wrist(sk, mats, s) for s in "lr") < 60
        assert before is None or np.linalg.norm(at - before) < 0.40, "the hands jump"
        before = at
    mats = sk.matrices(grounded(sk, "work", 0.0))
    at, along, _ = grip_frame(sk, mats)
    assert (at + along * 0.5)[2] < 0.32 * sk.head["head"][2], "the tool comes down"


@pytest.mark.parametrize("person", ("civilian_b", "municipal_officer", "paramedic", "firefighter"))
def test_the_radio_is_held_before_the_mouth(person):
    sk = body(PEOPLE[person]["physique"]).skeleton
    for t in (0.0, 0.3, 0.7):
        mats = sk.matrices(grounded(sk, "radio", t))
        at, along, palm = grip_frame(sk, mats)
        ahead = mats["head"][:3, :3] @ np.array((1.0, 0, 0))
        mouth = (mats["head"] @ np.append(np.array(sk.head["head"]) + (0.10, 0, 0.045), 1))[:3]
        assert 0.03 < np.linalg.norm(at - mouth) < 0.16
        assert palm @ ahead < -0.9 and along[2] > 0.6 and _wrist(sk, mats, "r") < 60


@pytest.mark.parametrize("pose,shape", (("grip", "rod"), ("hold", "box")))
def test_fingers_close_on_what_they_hold(pose, shape):
    """Every finger touches the handle or the radio, within a few millimetres of skin."""
    bd = body({})
    hand, sk = Hand(bd), bd.skeleton
    mats = sk.matrices(hand_pose(pose, "l"))
    at, along, palm = grip_frame(sk, mats, "l")
    side = np.cross(palm, along)
    radio = SPECS["tool_radio"]["geometry"]
    for f in ("index", "middle", "ring", "pinky"):
        near = []
        for i in (1, 2, 3):
            b = f"{f}_0{i}_l"
            a, c = ((mats[b] @ np.append(p, 1))[:3] for p in (sk.head[b], sk.tail[b]))
            p = a + (c - a) * np.linspace(0, 1, 20)[:, None] - at
            if shape == "rod":
                d = np.linalg.norm(p - np.outer(p @ along, along), axis=1) - HANDLE
            else:
                q = np.abs(np.stack((p @ side, p @ palm), 1)) - np.array((radio["width"], radio["depth"])) / 2
                d = np.linalg.norm(np.maximum(q, 0), axis=1) + np.minimum(q.max(1), 0)
            near.append(d.min() - RADIUS[f] * hand.lean * hand.L * (1, 0.94, 0.90)[i - 1])
        assert -0.004 < min(near) < 0.002, (f, near)


def test_tools_fit_the_hand():
    """The origin of a tool is the grip: the shaft there has the radius the hand is posed for, and reaches past the second hand."""
    for i in ("tool_pickaxe", "tool_sledgehammer"):
        for lod in (0, 1, 2):
            a = generate(SPECS[i], lod)
            v = np.array(a.parts[0].verts)
            assert v[:, 2].min() < -SECOND_GRIP - 0.05
            assert a.sockets["grip_l"] == (0, 0, -SECOND_GRIP)
            shaft = v[np.abs(v[:, 0]) < 0.022]
            shaft = shaft[(shaft[:, 2] > -0.22) & (shaft[:, 2] < 0.15)]
            assert len(shaft) == 0 or abs(np.linalg.norm(shaft[:, :2], axis=1).mean() - HANDLE) < 0.002


@pytest.mark.parametrize("clip", sorted(ANIMATIONS))
def test_every_clip_poses_the_fingers(clip):
    for t in (0.0, 0.5):
        pose = ANIMATIONS[clip][1](t)
        assert {f"{f}_0{i}_{s}" for f in ("thumb", "index", "middle", "ring", "pinky") for i in (1, 2, 3) for s in "lr"} <= set(pose), clip


@pytest.mark.parametrize("style", sorted(STYLES))
def test_locks_of_hair_shade_like_the_head_and_stay_out_of_the_body(style):
    """Every lock carries outward unit normals, and long hair rests on the shoulders instead of passing through them."""
    bd = body(PEOPLE["civilian_b"]["physique"])
    hd = Head(bd, 7)
    for lod in (0, 1):
        locks = hair_parts(hd, bd, style, lod, 5, 0.0, None)[1]
        n, v = np.array(locks.shading), np.array(locks.verts)
        assert n.shape == v.shape and np.allclose(np.linalg.norm(n, axis=1), 1, atol=1e-3), style
        f = np.array([x for x in locks.faces if len(x) == 4])
        face = np.cross(v[f[:, 2]] - v[f[:, 0]], v[f[:, 3]] - v[f[:, 1]])
        assert ((face * n[f[:, 0]]).sum(1) > 0).mean() > 0.80, style  # wound to face outward
        assert bd.trunk(v).min() > -0.002, style
        assert len(locks.cleaned().shading) == len(locks.cleaned().verts)


def test_locks_do_not_cross_the_forehead():
    bd = body(PEOPLE["civilian_b"]["physique"])
    hd = Head(bd, 7)
    for style in ("swept", "bun", "ponytail"):
        q = hd.local(np.array(hair_parts(hd, bd, style, 0, 5, 0.0, None)[1].verts))
        front = q[:, 0] > 0.045
        assert hairline(q[front], 0.0).min() > -0.012, style


def test_upper_lid_covers_the_top_of_the_iris():
    """A white rim above the iris reads as a stare."""
    bd = body(PEOPLE["civilian_a"]["physique"])
    for seed in range(12):
        hd = Head(bd, seed)
        top = hd.lid(np.array([np.pi / 2]))[0, 2] - hd.eye[2]
        assert 0.0030 < top < 0.0058, seed


def test_textures_are_seamless_and_in_range():
    for name in TILES:
        t = tile(name, 64)
        assert t.shape == (64, 64, 3) and 0 <= t.min() and t.max() <= 1
        inner = np.abs(np.diff(t, axis=0)).max(), np.abs(np.diff(t, axis=1)).max()
        assert np.abs(t[0] - t[-1]).max() <= inner[0] * 1.5 + 0.02 and np.abs(t[:, 0] - t[:, -1]).max() <= inner[1] * 1.5 + 0.02, name
    assert 0.2 < strands(64)[..., 3].mean() < 0.95


def test_validation_catches_broken_faces(officer):
    a = generate(SPECS["civilian_a"], 1)
    head = next(p for p in a.parts if p.name == "head")
    del head.morphs["eyeBlinkLeft"]
    head.morphs["jawOpen"] = head.morphs["jawOpen"] * 20
    found = " ".join(check(SPECS["civilian_a"], a))
    assert "eyeBlinkLeft is missing" in found and "jawOpen of head moves" in found
