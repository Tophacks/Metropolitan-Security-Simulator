# SPDX-License-Identifier: Apache-2.0
"""First half of the Town12 asset pack: materials and textures.

    python Tools/town12/build_textures.py export/ CityAssets/Town12/

Reads scan.json and raw/ as written by Tools/assets/Town12Export and reduces every CARLA material to what the 3D view draws: a colour
texture, a normal texture, light from windows at night, roughness, metalness and transparency. Writes textures/*.webp to the pack and
export/materials_pack.json for build_pack.mjs, which does the geometry. Needs numpy and pillow.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

#: Surfaces of the ground tiles: texture of which material, metres per repeat, tint, roughness.
GROUND = {
    "MI_Road_Asphalt_A": ("MI_Road_Asphalt_B_LaneMarkingYellow", 4, (.62, .62, .64), .93),
    "MI_Road_Rural_A": ("MI_Road_Rural_A", 5, (.8, .78, .75), .95),
    "MI_largeM_curb01": ("Concrete1_Curb", 2, (.72, .72, .7), .9),
    "MI_largeM_gutter01": ("Concrete1_Gutter", 2, (.5, .5, .5), .9),
    "MI_Sidewalk_Residential": (None, 2, (1.15, 1.13, 1.08), .92), "MI_Sidewalk_Residential_Grass": (None, 2, None, .95),
    "MI_Sidewalk_Skyscrapper": (None, 1.6, (1.5, 1.5, 1.5), .85), "MI_Sidewalk_Apartment": (None, 3, (.95, .95, .95), .9),
    "MI_Sidewalk_Community": (None, 3, (1.4, 1.4, 1.4), .9), "MI_Sidewalk_28": ("Concrete1_Sidewalk", 3, (.9, .88, .85), .9),
    "MI_LargeLandscape_Interurban": (None, 9, (.72, .74, .66), 1), "MI_LargeLandscape_Highway": (None, 9, (.72, .74, .66), 1),
    "MI_LargeLandscape_Grass": (None, 9, (.75, .78, .7), 1), "MI_LargeLandscape_Rural": ("MI_LargeLandscape_Grass", 9, (.8, .76, .6), 1),
    "MI_LargeLandscape_Mountain": (None, 24, (1.5, 1.5, 1.4), 1), "MI_Grass_Cutted_Yard": (None, 4, (1.3, 1.3, 1.2), 1),
    "MI_Grass_Park": (None, 6, (.8, .8, .75), 1), "Concrete1_Bridge": ("Concrete1_Prop", 4, (.8, .8, .8), .9),
    "MI_SafetyWallHighWay01": ("Concrete1_Prop", 3, (.75, .75, .74), .9)}
#: Materials drawn as one colour: colour, roughness, metalness.
PLAIN = {"MI_GuardRail": ((.55, .57, .58), .45, .8), "MI_GuardRailPost": ((.42, .43, .44), .5, .7),
         "MI_BaseBridgeRailling": ((.35, .36, .37), .5, .6), "MI_Water_Lake": ((.03, .09, .11), .08, 0), "MI_Water_Font": ((.06, .15, .18), .08, 0),
         "MI_FountainWater": ((.35, .5, .55), .1, 0), "WorldGridMaterial": ((.5, .5, .5), .9, 0)}
#: The posters in these textures belong to museums, concerts and brands, which CARLA cannot license. They become plain cloth and board.
NOT_OURS = {"MI_Banner01": (.10, .22, .42), "MI_Banner03": (.45, .10, .12), "T_AddAdd_02_Opt": (.75, .75, .72), "T_Add_05_Opt": (.20, .32, .30)}
SIZE = {"building": 1024, "other": 512}


def main():
    export, pack = Path(sys.argv[1]), Path(sys.argv[2])
    scan = json.loads((export / "scan.json").read_text(encoding="utf-8"))
    index = json.loads((export / "raw/meshes.json").read_text(encoding="utf-8"))["meshes"]
    data = json.loads((export / "raw/materials.json").read_text(encoding="utf-8"))
    materials, images = data["materials"], data["images"]
    short = {k.split(".")[-1]: k for k in materials}
    used = set()
    for cell in scan["cells"]:
        for p in cell["placed"]:
            over = p["overrides"] or []
            for a, _, _ in index[p["mesh"]]["lods"][0]["sections"]:
                own = over[a] if a < len(over) and over[a] and "PersistentLevel" not in over[a] else index[p["mesh"]]["materials"][a]
                used.add(own)
    (pack / "textures").mkdir(parents=True, exist_ok=True)
    for old in (pack / "textures").glob("*.webp"):
        old.unlink()
    written = {}

    def texture(path, size, role, tint=None):
        """Writes a texture once for every use and returns its file name."""
        if not path or path not in images or not path.startswith("/Game/Carla/"):
            return None
        key = (path, role, tint)
        if key in written:
            return written[key]
        picture = Image.open(export / "raw/textures" / images[path]["file"])
        alpha = picture.convert("RGBA").getchannel("A") if "A" in picture.getbands() else None
        if role == "mask":
            a = np.asarray(alpha, np.float32)
            rgb = np.asarray(picture.convert("RGB"), np.float32)
            # Colour bleeds into the transparent part, or leaves get dark rims.
            weight = (a > 100)[..., None].astype(np.float32)
            mean = (rgb * weight).sum((0, 1)) / max(1, weight.sum())
            picture = Image.fromarray(np.dstack([np.where(weight > 0, rgb, mean), a]).astype(np.uint8), "RGBA")
        else:
            rgb = picture.convert("RGB")
            if tint:  # CARLA dyes only what the fourth channel marks: doors, frames, awnings
                linear = (np.asarray(rgb, np.float32) / 255) ** 2.2
                share = np.asarray(alpha, np.float32)[..., None] / 255 if alpha else 1.0
                rgb = Image.fromarray(np.uint8(np.clip(linear * (1 - share + share * np.array(tint, np.float32)), 0, 1) ** (1 / 2.2) * 255 + .5))
            picture = rgb
        scale = min(1, size / max(picture.size))
        picture = picture.resize([max(4, round(v * scale)) for v in picture.size], Image.LANCZOS)
        name = path.split(".")[-1].lower() + {"mask": "_a", "normal": "", "light": "", "colour": ""}[role] + ("_" + "".join(f"{int(min(1, v) * 255):02x}" for v in tint) if tint else "") + ".webp"
        picture.save(pack / "textures" / name, quality={"normal": 82, "light": 60}.get(role, 80), method=4)
        written[key] = name
        return name

    out, unlicensed = [], sorted(k for k in used if k and not k.startswith("/Game/Carla/") and not k.startswith("/Engine/"))
    if unlicensed:
        raise SystemExit(f"materials from outside CARLA's own content: {unlicensed}")
    for path in sorted(used, key=lambda k: k.split(".")[-1]):
        name = path.split(".")[-1]
        m = materials.get(path, {"textures": {}, "Scalars": {}, "colours": {}, "blend": "BLEND_Opaque", "chain": [path]})
        t, scalars = m["textures"], m["Scalars"]
        master = m["chain"][-1].split(".")[-1]
        row = {"name": name, "source": path, "colour": [1, 1, 1], "rough": .85, "metal": 0}
        colour = t.get("BaseColor") or t.get("BaseColorTexture") or t.get("Base Color") or t.get("PM_Diffuse")
        if name in NOT_OURS:
            row |= {"colour": list(NOT_OURS[name]), "rough": .95, "double": True, "changed": "third-party poster replaced by one colour"}
        elif name in PLAIN:
            c, rough, metal = PLAIN[name]
            row |= {"colour": list(c), "rough": rough, "metal": metal}
        elif "LaneMarking" in name:
            row |= {"colour": [.78, .60, .14] if "Yellow" in name else [.82, .82, .80], "rough": .8, "line": True}
        elif name in GROUND:
            of, metres, tint, rough = GROUND[name]
            g = materials[short[of]]["textures"] if of else t
            row |= {"map": texture(g.get("PM_Diffuse"), 1024, "colour"), "normal": texture(g.get("PM_Normals"), 512, "normal"), "world": metres,
                    "colour": list(tint or (1, 1, 1)), "rough": rough}
        elif "Glass" in name or name == "MI_BusStopWindows":
            lamp = "StreetLight" in name
            row |= {"colour": [.9, .88, .8] if lamp else [.10, .13, .16], "rough": .12, "metal": 0 if lamp else .55, "lamp": lamp}
            if name == "MI_BusStopWindows":
                row |= {"opacity": .25, "colour": [.6, .7, .72]}
        elif "Interior" in name or "FakeIntrior" in name:
            row |= {"colour": [.16, .17, .18], "rough": .15, "metal": .3, "window": True}
        else:
            building = any(k in path for k in ("/Building/", "/Houses/"))
            size = SIZE["building" if building else "other"]
            # Masked masters also draw solid things: only a texture with real holes needs an alpha test.
            masked = m["blend"] in ("BLEND_Masked", "BLEND_Translucent")
            if masked and colour in images:
                picture = Image.open(export / "raw/textures" / images[colour]["file"])
                masked = "A" in picture.getbands() and float((np.asarray(picture.getchannel("A")) < 100).mean()) > .02
            normal = t.get("Normal") or t.get("PM_Normals")
            tint = next((m["colours"][k] for k in ("Color", "Base Color Tint", "MainMaterialColor") if k in m["colours"]), None)
            if not tint or not m.get("Switches", {}).get("Change Color", True) or min(tint[:3]) < 0 or min(tint[:3]) > .97 or master == "M_VegetationMaster":
                tint = None
            dye = tuple(round(v, 3) for v in tint[:3]) if tint and colour in images and not masked else None
            row |= {"map": texture(colour, size, "mask" if masked else "colour", dye),
                    "normal": None if not normal or "flat" in normal.lower() else texture(normal, 512, "normal")}
            if tint and not dye:
                row["colour"] = [round(min(1.5, v), 3) for v in tint[:3]]
            if master == "M_VegetationMaster":
                row["colour"] = [round(min(1.6, m["colours"].get("Albedo Controls", [1])[0]), 3)] * 3
            repeat = [scalars.get("Scale X", 1) or 1, scalars.get("Scale Y", 1) or 1]
            if repeat != [1, 1]:
                row["repeat"] = repeat
            if masked:
                row |= {"alpha": .4, "double": True}
            light = t.get("Emissive")
            if building and dye is not None or building and colour in images and not masked:
                own = Image.open(pack / "textures" / row["map"]).resize((64, 64))
                linear = (np.asarray(own, np.float32) / 255) ** 2.2
                row["mean"] = [round(float(v), 3) for v in linear.reshape(-1, 3).mean(0)]
            if building and light and "flat" not in light.lower():
                row["light"] = texture(light, 512, "light")
            if master == "M_VegetationMaster":
                row["rough"] = 1
        out.append({k: v for k, v in row.items() if v is not None})
    (export / "materials_pack.json").write_text(json.dumps(out, indent=1), encoding="utf-8")
    total = sum(p.stat().st_size for p in (pack / "textures").glob("*.webp"))
    print(f"{len(out)} materials, {len(written)} textures, {total / 1e6:.1f} MB")
    for r in out:
        if not {"map", "world", "line", "window", "lamp"} & set(r) and r["name"] not in PLAIN and r["name"] not in NOT_OURS and "Glass" not in r["name"]:
            print("  no texture:", r["name"])


if __name__ == "__main__":
    main()
