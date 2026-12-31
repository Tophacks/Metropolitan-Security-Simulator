# SPDX-License-Identifier: Apache-2.0
"""People: an anatomical body from height, weight, age and composition, a seeded face, and an outfit put together from interchangeable pieces."""
from __future__ import annotations

from ..core.materials import FINISHES
from ..core.mesh import Asset, Mesh
from ..people import insignia, limbs, skin
from ..people.anatomy import body
from ..people.hair import beard, hair_parts, head_scarf
from ..people.hands import hand_images, hands
from ..people.head import head_parts
from ..people.headgear import LINE, headgear
from ..people.mounts import mounts
from ..people.wardrobe import Outfit

FACE_PIXELS = (1024, 512, 256)
HAND_PIXELS = (512, 256)


def character(spec, lod):
    p, f, o = spec.get("physique", {}), spec.get("face", {}), spec.get("outfit", {})
    livery = dict(spec.get("livery", {}))
    bd = body(p)
    a = Asset(spec["id"], lod, [], livery=livery, skeleton=bd.skeleton)
    seed = f.get("seed", spec["id"])
    hd, heads = head_parts(bd, seed, lod, f.get("traits"))
    fit = Outfit(bd, hd, lod, hd.seed, o, spec.get("agency"))

    tone, hair = livery.setdefault("skin", "skin_1"), livery.setdefault("hair", "hair_dark")
    livery["scalp"] = hair + "_base" if hair + "_base" in FINISHES else hair
    livery.setdefault("nail", "nail_dark" if tone in ("skin_3", "skin_6") else "nail")

    # Clothes first: they decide how much skin has to be built.
    fit.top()
    fit.tuck(next(m for m in heads if m.name == "head"))
    fit.bottom()
    arms = Mesh("arms")
    gloves = "gloves" in fit.gear or "white_gloves" in fit.gear
    hands(arms, bd, lod, "glove" if gloves else "hand" if lod < 2 else "skin", None if gloves else "nail", 0.0016 if "white_gloves" in fit.gear else 0.0030 if gloves else 0.0,
          sleeve=fit.sleeve_end - 0.20 if fit.sleeve_end < 1.5 and not gloves else None)
    if fit.sleeve_end < 1.5 and gloves:
        limbs.bare_arms(arms, bd, lod, fit.sleeve_end - 0.20)
    if gloves:
        from ..people.cloth import Wear, limb_grid, wrap
        long = o.get("sleeves") == "short" or "gauntlets" in fit.gear
        w = Wear(bd, "arm", (0.012 if long else 0.0035) * bd.k, 0.2, hd.seed % 97)
        for s in "lr":
            wrap(arms, limb_grid([f"upperarm_{s}", f"lowerarm_{s}"], bd.skeleton, w, 1.72 if long else 1.88, 2.0, 4, (24, 14, 7)[lod], 0.10), "glove", fit.arm, 0.003)
    if o.get("bottom") == "shorts":
        limbs.bare_legs(arms, bd, lod, 0.36, 1.97)
    shoes = Mesh("shoes")
    limbs.footwear(shoes, bd, lod, o.get("shoes", "oxford"))
    a.parts = [fit.parts.pop("top"), arms, fit.parts.pop("bottom"), shoes] + heads

    style, hat = o.get("hair"), o.get("headwear")
    recede = f.get("recede", 0.0)
    if style == "scarf":
        a.parts.append(head_scarf(hd, bd, lod, hd.seed % 89))
        livery.setdefault("hair_cloth", "cloth_blue")
    elif style and style != "bald":
        a.parts += hair_parts(hd, bd, style, lod, hd.seed % 9973, recede, LINE[hat] if hat else None)
    if f.get("beard", 0) >= 1:
        b = beard(hd, lod, hd.seed % 9973, 0.004 + 0.010 * (f["beard"] - 1))
        if b.faces:
            a.parts.append(b)
    if hat:
        a.parts.append(headgear(hat, hd, lod, hd.seed % 97, spec.get("agency")))

    fit.vest()
    if "belt" in fit.gear or "dress_belt" in fit.gear:
        fit.belt()
    fit.chest()
    fit.back()
    if "bands" in fit.gear:
        fit.bands()
    if "pads" in fit.gear:
        fit.pads()
    if "gaiter" in fit.gear:
        fit.gaiter()
    a.parts += [m for m in fit.parts.values() if m.faces]

    eyes = f.get("eyes", "brown")
    a.images.update(skin.face_images(hd, FACE_PIXELS[lod], tone, hair if style != "scarf" else "hair_dark", min(1.0, f.get("beard", 0.0)), recede, f.get("makeup", False), style not in ("bald", None, "scarf")))
    if lod < 2 and not gloves:
        a.images.update(hand_images(bd, HAND_PIXELS[lod], tone, hd.seed % 9973))
    a.images["eye"] = lambda: skin.eye_image(eyes, hd.seed)
    if spec.get("agency"):
        ground = FINISHES[livery.get("vest" if o.get("vest") else "top", "cloth_navy")]["color"] if o.get("vest") != "hi_vis" else None
        a.images["insignia"] = lambda: insignia.atlas(spec["agency"], o.get("tape", ""), (512, 256, 64)[lod], ground)
    sk, h, k = bd.skeleton, bd.h, bd.k
    a.sockets.update(hand_r=sk.tail["hand_r"], hand_l=sk.tail["hand_l"], head=(0, 0, h), back=(-0.18 * k, 0, 0.70 * h))
    a.mounts = mounts(fit)
    a.facts = {"mass": bd.mass, "lean": bd.lean}
    return a


GENERATORS = {"character": character}
