# SPDX-License-Identifier: Apache-2.0
"""Turns CARLA's police car into the game's patrol car.

    dotnet Town12Export.dll vehicle   <paks> <usmap> export/ <blueprint> <skeletal mesh>
    dotnet Town12Export.dll meshes    <paks> <usmap> export/ meshes.txt
    dotnet Town12Export.dll materials <paks> <usmap> export/ materials.txt 2048
    python Tools/town12/build_vehicle.py export/ CityAssets/Imported/CARLA/ <folder with node_modules/meshoptimizer>

CARLA's licence covers the model, not the names of the makers of real cars and tyres, so their lettering and badges are painted over.
Three levels of detail, each simplified up to a distance error. Units are metres; the axes become x forward, y up, z right.
"""
import hashlib
import io
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

LEVELS = ((0.0025, 1024), (0.012, 512), (0.05, 256))  # tolerated error in metres, texture size
RELEASE = "carlasim/carla:1.0@sha256:fe7029fbc9e0563489cc94d7db43ac6eb90e53bb86c324eadcd27f51bb483b37"
WHEELS = {"Wheel_Front_Left": "wheel_fl", "Wheel_Front_Right": "wheel_fr", "Wheel_Rear_Left": "wheel_rl", "Wheel_Rear_Right": "wheel_rr"}
# Rectangles in the 2048 pixel textures that carry names and badges of manufacturers, and the colour around them.
BADGES = {
    "T_DodgeChargerCop_Bodywork_d": [((862, 1160, 1050, 1380), (0, 0, 0, 0)), ((1740, 975, 1930, 1190), (0, 0, 0, 0)),
                                     ((215, 688, 362, 730), (0, 0, 0, 0)), ((255, 1062, 402, 1112), (0, 0, 0, 0))],
    "T_DodgeChargerCop_Details02_d": [((365, 190, 465, 345), (28, 28, 28, 255))],
    "T_DodgeCharger_Details01_d": [((0, 0, 62, 1519), (17, 16, 19, 255)), ((430, 1248, 748, 1284), (0, 0, 0, 255)),
                                   ((1175, 1945, 1475, 2020), (35, 35, 35, 255))],
    "T_DodgeCharger_Details01_n": [((0, 0, 62, 1519), (128, 128, 255, 255)), ((430, 1248, 748, 1284), (128, 128, 255, 255)),
                                   ((1175, 1945, 1475, 2020), (128, 128, 255, 255))],
}
# Raised lettering on the boot, as boxes in Unreal's axes: loose parts that lie wholly inside are left out.
LETTERS = (((-2.7, -0.52, 0.82), (-2.3, -0.30, 0.845)), ((-2.7, -0.29, 0.97), (-2.3, 0.29, 0.995)))
SIMPLIFY = """
import { readFileSync, writeFileSync } from 'node:fs'; import { pathToFileURL } from 'node:url';
const { MeshoptSimplifier: m } = await import(pathToFileURL(process.argv[2])); await m.ready;
for (const j of JSON.parse(readFileSync(process.argv[3], 'utf8'))) {
  const b = readFileSync(j.file), f = new Float32Array(b.buffer.slice(b.byteOffset, b.byteOffset + j.vertices * 32));
  const t = new Uint32Array(b.buffer.slice(b.byteOffset + j.vertices * 32, b.byteOffset + j.vertices * 32 + j.indices * 4));
  const p = new Float32Array(j.vertices * 3), n = new Float32Array(j.vertices * 3);
  for (let i = 0; i < j.vertices; ++i) for (let k = 0; k < 3; ++k) p[i * 3 + k] = f[i * 8 + k], n[i * 3 + k] = f[i * 8 + 3 + k];
  j.errors.forEach((e, l) => writeFileSync(j.file + '.' + l, m.simplifyWithAttributes(t, p, 3, n, 3, Array(3).fill(e * j.smooth), null, 0, e, ['ErrorAbsolute', 'Prune'])[0]));
}
"""


def short(path):
    return (path or "none").split(".")[-1]


def without_letters(position, triangles):
    _, same = np.unique(np.round(position, 4), axis=0, return_inverse=True)
    corners = same.ravel()[triangles]
    drop = np.zeros(len(triangles), bool)
    for low, high in LETTERS:
        p = position[triangles]
        inside = np.all((p >= low) & (p <= high), axis=(1, 2))
        while True:  # whatever touches something outside belongs to the car
            outside = np.zeros(corners.max() + 1, bool)
            outside[corners[~inside]] = True
            kept = inside & ~outside[corners].any(axis=1)
            if (kept == inside).all():
                break
            inside = kept
        drop |= inside
    return drop


def main():
    source, target, modules = map(Path, sys.argv[1:4])
    vehicle = json.loads((source / "vehicle.json").read_text())
    index = json.loads((source / "meshes.json").read_text())["meshes"]
    materials = json.loads((source / "materials.json").read_text())
    images = {short(k): v["file"] for k, v in materials["images"].items()}
    bones = vehicle["bones"]
    origin = np.array([b["at"][:3] for b in bones])  # every bone hangs directly on the first one, without a rotation

    pieces = {}  # (node, material) -> list of vertex arrays and triangle arrays

    def add(node, material, vertices, triangles, offset):
        used, triangles = np.unique(triangles, return_inverse=True)
        v = vertices[used].copy()
        v[:, :3] += offset
        v = v[:, [0, 2, 1, 3, 5, 4, 6, 7]]
        t = triangles.reshape(-1, 3)
        # The triangle has to face the way its normals do.
        a, b, c = (v[t[:, i]] for i in range(3))
        facing = np.einsum("ij,ij->i", np.cross(b[:, :3] - a[:, :3], c[:, :3] - a[:, :3]), a[:, 3:6] + b[:, 3:6] + c[:, 3:6])
        if np.count_nonzero(facing < 0) > len(t) / 2:
            t = t[:, ::-1]
        pieces.setdefault((node, material), []).append((v, t))

    lod = vehicle["lods"][0]
    raw = (source / "body.bin").read_bytes()
    row = np.dtype([("v", "<f4", 8), ("bone", "<i4")])
    body = np.frombuffer(raw, row, lod["vertices"], lod["at"])
    triangles = np.frombuffer(raw, "<u4", lod["indices"], lod["at"] + body.nbytes).reshape(-1, 3)
    letters = without_letters(body["v"][:, :3], triangles)
    for material, first, count in lod["sections"]:
        t = triangles[first // 3:first // 3 + count][~letters[first // 3:first // 3 + count]]
        for bone in np.unique(body["bone"][t[:, 0]]):
            node = WHEELS.get(bones[bone]["Name"], "body")
            add(node, short(vehicle["materials"][material]), body["v"], t[body["bone"][t[:, 0]] == bone], -origin[bone] if node != "body" else 0)

    binary = (source / "meshes.bin").read_bytes()
    for name, mesh in index.items():
        level, n = mesh["lods"][0], mesh["lods"][0]["vertices"]
        door = next((b for b in range(len(bones)) if short(name).endswith("Cop_" + bones[b]["Name"])), 0)
        v = np.hstack([np.frombuffer(binary, "<f4", n * k, level[key]).reshape(n, k) for key, k in (("position", 3), ("normal", 3), ("uv", 2))])
        t = np.frombuffer(binary, "<u4", level["indices"], level["index"]).reshape(-1, 3)
        for material, first, count in level["sections"]:
            what = short(mesh["materials"][material])
            if what == "WorldGridMaterial":  # a forgotten default of the engine; its three neighbours are glass
                what = "MI_DodgeCharger_Glass_Int"
            if "Glass" in short(name) and "Sirens" not in what and "Red" not in what and "Blue" not in what and "_Ext1" not in name:
                continue  # panes are modelled as four surfaces; one is enough
            if what == "MI_DodgeChargerCop_Emissive":  # what shines when a lamp is on
                part = t[first // 3:first // 3 + count]
                rear = v[part][:, :, 0].mean(1) < 0
                add("body", "tail", v, part[rear], origin[door])
                add("body", "head", v, part[~rear], origin[door])
                continue
            add("body", what, v, t[first // 3:first // 3 + count], origin[door])

    # ---- simplify
    with tempfile.TemporaryDirectory() as folder:
        jobs = []
        for i, (key, parts) in enumerate(pieces.items()):
            base, vs, ts = 0, [], []
            for v, t in parts:
                vs.append(v), ts.append(t + base)
                base += len(v)
            v, t = np.vstack(vs).astype("<f4"), np.vstack(ts).astype("<u4")
            pieces[key] = v
            file = Path(folder) / f"{i}.bin"
            file.write_bytes(v.tobytes() + t.tobytes())
            jobs.append({"file": str(file), "vertices": len(v), "indices": t.size, "errors": [e for e, _ in LEVELS],
                         "smooth": 3 if key[1].endswith("Bodywork") else 0.3})  # dents show in the reflections of the paint
        (Path(folder) / "run.mjs").write_text(SIMPLIFY)
        (Path(folder) / "jobs.json").write_text(json.dumps(jobs))
        subprocess.run(["node", folder + "/run.mjs", str((modules / "node_modules/meshoptimizer/meshopt_simplifier.js").resolve()), folder + "/jobs.json"], check=True)
        simple = [[np.frombuffer(Path(j["file"] + f".{l}").read_bytes(), "<u4") for j in jobs] for l in range(len(LEVELS))]

    # ---- textures and materials
    def texture(name, size, flip=False):
        im = Image.open(source / "textures" / images[name]).convert("RGBA")
        for box, colour in BADGES.get(name, []):
            im.paste(colour, box)
        if name.endswith("_n"):  # two channels are stored, and green points down in Unreal
            a = np.asarray(im, float) / 127.5 - 1
            a[..., 1] *= -1
            a[..., 2] = np.sqrt(np.clip(1 - a[..., 0] ** 2 - a[..., 1] ** 2, 0, 1))
            im = Image.fromarray(np.uint8(np.round((a[..., :3] + 1) * 127.5)))
        elif name.endswith("Bodywork_d"):  # stickers on black paint
            paint = Image.new("RGBA", im.size, (9, 9, 11, 255))
            im = Image.alpha_composite(paint, im)
        out = io.BytesIO()
        im.convert("RGB").resize((size, size), Image.LANCZOS).save(out, "JPEG", quality=88, subsampling=0)
        return out.getvalue()

    simple_material = lambda name, colour, metal, rough, **more: (name, {"baseColorFactor": colour, "metallicFactor": metal, "roughnessFactor": rough}, {}, more)
    beacon = {"KHR_materials_emissive_strength": {"emissiveStrength": 2}}
    table = {
        "MI_DodgeChargerCop_Bodywork": ("M_livery", {"metallicFactor": 0, "roughnessFactor": 0.32}, {"base": "T_DodgeChargerCop_Bodywork_d"},
                                        {"extensions": {"KHR_materials_clearcoat": {"clearcoatFactor": 0.7}}}),
        "MI_DodgeChargerCop_Details01": ("M_details", {}, {"base": "T_DodgeCharger_Details01_d", "orm": "T_DodgeCharger_Details01_ormh", "normal": "T_DodgeCharger_Details01_n"}, {}),
        "MI_DodgeChargerCop_Details02": ("M_parts", {}, {"base": "T_DodgeChargerCop_Details02_d", "orm": "T_DodgeChargerCop_Details02_orm", "normal": "T_DodgeChargerCop_Details02_n"}, {}),
        "MI_DodgeCharger_Glass_Ext": simple_material("M_glass", [0.018, 0.026, 0.032, 0.72], 0, 0.06, alphaMode="BLEND"),
        "MI_DodgeChargerCop_Glass_Sirens": simple_material("M_cover", [0.4, 0.42, 0.45, 0.25], 0, 0.1, alphaMode="BLEND"),
        "MI_DodgeChargerCop_Glass_Blue": simple_material("M_beacon_blue", [0.01, 0.06, 0.75, 1], 0, 0.15, emissiveFactor=[0.02, 0.15, 1], extensions=beacon),
        "MI_DodgeChargerCop_Glass_Red": simple_material("M_beacon_red", [0.75, 0.01, 0.01, 1], 0, 0.15, emissiveFactor=[1, 0.03, 0.02], extensions=beacon),
        "head": simple_material("M_headlamp", [0.85, 0.88, 0.9, 1], 0, 0.12, emissiveFactor=[0.6, 0.58, 0.54]),
        "tail": simple_material("M_taillamp", [0.45, 0.008, 0.008, 1], 0, 0.2, emissiveFactor=[0.35, 0.01, 0.007]),
        "MI_DodgeChargerCop_Emissive_Sirens": simple_material("M_lamp", [0.8, 0.82, 0.85, 1], 0, 0.3),
    }

    target.mkdir(parents=True, exist_ok=True)
    checksums = []
    for l, (error, size) in enumerate(LEVELS):
        blob, views, accessors, meshes, looks, pictures = bytearray(), [], [], {}, [], {}

        def view(data, kind=None):
            blob.extend(b"\0" * (-len(blob) % 4))
            views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data), **({"target": kind} if kind else {})})
            blob.extend(data)
            return len(views) - 1

        def picture(name):
            if name not in pictures:
                pictures[name] = (len(pictures), view(texture(name, size)))
            return {"index": pictures[name][0]}

        order = {}
        count = 0
        for (key, v), t in zip(pieces.items(), simple[l]):
            node, material = key
            if not t.size:
                continue
            if material not in order:
                name, pbr, maps, more = table[material]
                look = {"name": name, "pbrMetallicRoughness": dict(pbr), **more}
                if l and more.get("alphaMode"):  # seen from afar, windows are just dark
                    look.pop("alphaMode")
                    pbr = look["pbrMetallicRoughness"]
                    pbr["baseColorFactor"] = pbr["baseColorFactor"][:3] + [1]
                if "base" in maps:
                    look["pbrMetallicRoughness"]["baseColorTexture"] = picture(maps["base"])
                if "orm" in maps:
                    look["pbrMetallicRoughness"]["metallicRoughnessTexture"] = picture(maps["orm"])
                if "normal" in maps and l < 2:
                    look["normalTexture"] = picture(maps["normal"])
                order[material] = len(looks)
                looks.append(look)
            used, t = np.unique(t, return_inverse=True)
            v = v[used]
            normal = v[:, 3:6] / np.maximum(np.linalg.norm(v[:, 3:6], axis=1, keepdims=True), 1e-6)
            attributes = {}
            for what, data, kind in (("POSITION", v[:, :3], "VEC3"), ("NORMAL", normal, "VEC3"), ("TEXCOORD_0", v[:, 6:8], "VEC2")):
                data = data.astype("<f4")
                accessors.append({"bufferView": view(data.tobytes(), 34962), "componentType": 5126, "count": len(data), "type": kind,
                                  **({"min": data.min(0).tolist(), "max": data.max(0).tolist()} if what == "POSITION" else {})})
                attributes[what] = len(accessors) - 1
            wide = len(v) > 65535
            accessors.append({"bufferView": view(t.astype("<u4" if wide else "<u2").tobytes(), 34963), "componentType": 5125 if wide else 5123,
                              "count": int(t.size), "type": "SCALAR"})
            meshes.setdefault(node, []).append({"attributes": attributes, "indices": len(accessors) - 1, "material": order[material]})
            count += t.size // 3

        names = sorted(meshes)
        nodes = [{"name": "patrol_car", "children": []}]
        at = {WHEELS[b["Name"]]: [float(b["at"][0]), float(b["at"][2]), float(b["at"][1])] for b in bones if b["Name"] in WHEELS}
        for name in names:
            nodes.append({"name": name, "mesh": names.index(name), **({"translation": at[name]} if name in at else {})})
        for name, place in {**at, "beacon": [-0.04, 1.62, 0.0], "driver": [0.12, 0.52, -0.38]}.items():
            nodes.append({"name": "SOCKET_" + name, "translation": place})
        nodes[0]["children"] = list(range(1, len(nodes)))
        doc = {"asset": {"version": "2.0", "generator": "Tools/town12/build_vehicle.py", "copyright": "CARLA team, CC BY 4.0, modified"},
               "scene": 0, "scenes": [{"nodes": [0]}], "nodes": nodes, "meshes": [{"name": n, "primitives": meshes[n]} for n in names],
               "materials": looks, "accessors": accessors, "bufferViews": views, "samplers": [{"wrapS": 10497, "wrapT": 10497, "magFilter": 9729, "minFilter": 9987}],
               "textures": [{"source": i, "sampler": 0} for i in range(len(pictures))],
               "images": [{"bufferView": v, "mimeType": "image/jpeg", "name": n} for n, (_, v) in pictures.items()],
               "extensionsUsed": ["KHR_materials_clearcoat", "KHR_materials_emissive_strength"]}
        blob.extend(b"\0" * (-len(blob) % 4))
        doc["buffers"] = [{"byteLength": len(blob)}]
        text = json.dumps(doc, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        data = (struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(blob)) + struct.pack("<I4s", len(text), b"JSON") + text
                + struct.pack("<I4s", len(blob), b"BIN\0") + bytes(blob))
        (target / f"patrol_car_LOD{l}.glb").write_bytes(data)
        checksums.append(hashlib.sha256(data).hexdigest())
        print(f"level {l}: {count:,} triangles, {len(data) / 1048576:.2f} MiB")

    (target / "manifest.json").write_text(json.dumps({"format": 1, "source_revision": RELEASE, "assets": {"patrol_car": {
        "blueprint": "vehicle.dodgecop.charger",
        "source_asset": vehicle["body"],
        "license_url": "https://creativecommons.org/licenses/by/4.0/",
        "license_evidence": "CARLA states that its own assets are distributed under CC BY (https://github.com/carla-simulator/carla#licenses). Every mesh and "
                            "texture used lies below /Game/Carla/Static; nothing of the Unreal Engine's own content is included.",
        "attribution": "CARLA (https://carla.org), Computer Vision Center (CVC) at the Universitat Autonoma de Barcelona, and contributors",
        "changes": "Converted to glTF, simplified into three levels of detail, textures scaled down, glass reduced to one surface, lamps given plain colours, "
                   "names and badges of the car and tyre makers painted over or left out.",
        "dependencies_reviewed": True, "sha256": checksums}}}, indent=2) + "\n")


if __name__ == "__main__":
    main()
