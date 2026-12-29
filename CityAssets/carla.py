# SPDX-License-Identifier: Apache-2.0
"""Verify and install selected, author-reviewed CARLA vehicle GLBs.

No CARLA runtime, Unreal files, or automatic licence assumptions.
The canonical procedural registry continues to describe the original fallback.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent
PACK = ROOT / "Imported" / "CARLA"
SOURCE = "https://bitbucket.org/carla-simulator/carla-content"
# Verified against the CARLA UE5 vehicle catalogue (see Documentation/CARLA_ASSETS.md).
TARGETS = {
    "patrol_car": "vehicle.dodgecop.charger",
    "sedan": "vehicle.dodge.charger",
    "patrol_suv": "vehicle.nissan.patrol",
    "ambulance": "vehicle.ambulance.ford",
    "fire_engine": "vehicle.firetruck.actors",
    "delivery_van": "vehicle.sprinter.mercedes",
    "city_bus": "vehicle.fuso.mitsubishi",
}
EMERGENCY = {"patrol_car", "patrol_suv", "ambulance", "fire_engine"}
WHEELS = ("wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr")
LICENSES = {
    f"https://creativecommons.org/licenses/by/{version}/" for version in ("3.0", "4.0")
}
# No compression decoders or remote textures are configured in the observer.
EXTENSIONS = {
    "KHR_materials_clearcoat", "KHR_materials_emissive_strength", "KHR_materials_specular",
    "KHR_materials_ior", "KHR_materials_transmission", "KHR_materials_unlit",
    "KHR_materials_sheen", "KHR_texture_transform",
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def glb(data, spec, lod=0):
    """Inspect actual binary geometry, materials, pivots and embedded data.

    The first importer intentionally supports rigid, normalized vehicle meshes only.
    Reject rather than silently break rigged characters or the simulated collision shape.
    """
    require(len(data) >= 28 and struct.unpack_from("<4sII", data) == (b"glTF", 2, len(data)),
            "invalid GLB 2 header")
    size, kind = struct.unpack_from("<I4s", data, 12)
    require(kind == b"JSON" and size % 4 == 0 and 28 + size <= len(data), "invalid GLB JSON chunk")
    doc = json.loads(data[20:20 + size])
    length, kind = struct.unpack_from("<I4s", data, 20 + size)
    require(kind == b"BIN\0" and 28 + size + length == len(data), "invalid GLB BIN chunk")
    binary = memoryview(data)[28 + size:]
    buffers = doc.get("buffers", [])
    require(len(buffers) == 1 and "uri" not in buffers[0]
            and 0 <= length - buffers[0]["byteLength"] <= 3, "buffer must be embedded")
    buffer_length = buffers[0]["byteLength"]
    require(doc.get("asset", {}).get("version") == "2.0", "glTF 2 required")
    require(set(doc.get("extensionsUsed", [])) <= EXTENSIONS
            and set(doc.get("extensionsRequired", [])) <= EXTENSIONS, "unsupported GLB extension")
    require(not doc.get("skins") and not doc.get("animations"), "rigged or animated vehicles must be baked to rigid parts")
    views = doc["bufferViews"]
    for view in views:
        require(view.get("buffer") == 0 and view.get("byteOffset", 0) >= 0
                and 0 < view["byteLength"] <= buffer_length - view.get("byteOffset", 0),
                "invalid buffer view")
    for image in doc.get("images", []):
        require("uri" not in image and 0 <= image.get("bufferView", -1) < len(views)
                and image.get("mimeType") in ("image/png", "image/jpeg"), "textures must be embedded PNG/JPEG")

    def at(array, index):
        require(isinstance(index, int) and 0 <= index < len(array), "invalid glTF index")
        return array[index]

    def positions(index):
        a = at(doc["accessors"], index)
        require(a["componentType"] == 5126 and a["type"] == "VEC3" and not a.get("sparse"),
                "float VEC3 positions required")
        v = at(views, a["bufferView"])
        start = a.get("byteOffset", 0)
        stride = v.get("byteStride", 12)
        count = a["count"]
        require(count > 0 and start >= 0 and stride >= 12 and start + stride * (count - 1) + 12 <= v["byteLength"],
                "invalid position accessor")
        p = np.ndarray((count, 3), dtype="<f4", buffer=binary,
                       offset=v.get("byteOffset", 0) + start, strides=(stride, 4))
        require(np.isfinite(p).all(), "non-finite vertex")
        return p

    nodes = doc["nodes"]
    materials = doc["materials"]
    names, pivots, used_materials = {}, {}, set()
    lo, hi = np.full(3, np.inf), np.full(3, -np.inf)
    triangles = 0
    visited = set()

    def walk(index, parent, wheel_parent=False):
        nonlocal triangles, lo, hi
        require(0 <= index < len(nodes) and index not in visited, "invalid or shared node hierarchy")
        visited.add(index)
        node = nodes[index]
        name = node.get("name", "")
        require("matrix" not in node and node.get("rotation", [0, 0, 0, 1]) == [0, 0, 0, 1]
                and node.get("scale", [1, 1, 1]) == [1, 1, 1], "apply node rotations and scales before export")
        offset = parent + np.array(node.get("translation", [0, 0, 0]), dtype=float)
        require(offset.shape == (3,) and np.isfinite(offset).all(), "invalid node translation")
        is_wheel = name in WHEELS
        if name in (*WHEELS, "body") or name.startswith("SOCKET_"):
            require(name not in names, f"duplicate node {name}")
            names[name] = node
            pivots[name] = offset
        require(not name.startswith("wheel_") or (is_wheel and not wheel_parent), "unexpected/nested wheel node")
        if "mesh" in node:
            require("skin" not in node, "skinned geometry")
            for primitive in at(doc["meshes"], node["mesh"])["primitives"]:
                require(primitive.get("mode", 4) == 4 and not primitive.get("targets"), "rigid triangles required")
                p = positions(primitive["attributes"]["POSITION"])
                # The observer flattens far meshes using normals.
                require("NORMAL" in primitive["attributes"]
                        and len(positions(primitive["attributes"]["NORMAL"])) == len(p),
                        "matching vertex normals required")
                if "indices" in primitive:
                    a = at(doc["accessors"], primitive["indices"])
                    require(a["type"] == "SCALAR" and a["componentType"] in (5121, 5123, 5125)
                            and not a.get("sparse"), "invalid triangle indices")
                    view = at(views, a["bufferView"])
                    width = {5121: 1, 5123: 2, 5125: 4}[a["componentType"]]
                    start = a.get("byteOffset", 0)
                    count = a["count"]
                    require(start >= 0 and count > 0 and start + count * width <= view["byteLength"],
                            "invalid index range")
                    indices = np.frombuffer(binary, dtype=f"<u{width}", count=count,
                                            offset=view.get("byteOffset", 0) + start)
                    require(indices.max() < len(p), "triangle index out of bounds")
                else:
                    count = len(p)
                require(count > 0 and count % 3 == 0, "invalid triangle count")
                triangles += count // 3
                lo = np.minimum(lo, p.min(axis=0) + offset)
                hi = np.maximum(hi, p.max(axis=0) + offset)
                material = primitive.get("material", -1)
                require(0 <= material < len(materials), "named material required")
                used_materials.add(materials[material].get("name", ""))
        for child in node.get("children", []):
            walk(child, offset, wheel_parent or is_wheel)

    for i in at(doc["scenes"], doc.get("scene", 0))["nodes"]:
        walk(i, np.zeros(3))
    require(len(visited) == len(nodes), "unreferenced nodes")
    for name in (*WHEELS, "body"):
        require(name in names and "mesh" in names[name], f"missing independent mesh {name}")
    for socket in spec["sockets"]:
        require("SOCKET_" + socket in names, f"missing socket {socket}")
    for wheel in WHEELS:
        p = pivots[wheel]
        require(np.linalg.norm(p - pivots["SOCKET_" + wheel]) < 0.025
                and p[0] * (1 if wheel[6] == "f" else -1) > 0
                and p[2] * (-1 if wheel[-1] == "l" else 1) > 0
                and p[1] > 0, f"incorrect wheel pivot {wheel}")
    require(triangles > 0 and np.isfinite(hi - lo).all(), "no visible geometry")
    # GLB is Y-up: compare length, width, height to the original Z-up contract.
    dims = (hi - lo)[[0, 2, 1]]
    expected = np.array(spec["size_m"])
    room = np.maximum(0.20, expected * 0.15) if lod == 0 else np.full(3, 0.12 * expected.max() + 0.25)
    low = room + [0, 0, 0.15 if lod == 0 else 0]  # the height of an original includes its aerial, which others may lack
    require(np.all((dims - expected <= room) & (expected - dims <= low)),
            f"visual dimensions {dims.round(2).tolist()} do not fit original {expected.tolist()}")
    require(abs(lo[1]) < 0.12 and abs(lo[0] + hi[0]) < 0.4 and abs(lo[2] + hi[2]) < 0.4,
            "vehicle must be centred horizontally and grounded")
    require(any("glass" in m for m in used_materials), "missing glass material for damage")
    if spec["id"] in EMERGENCY:
        require(any("beacon_red" in m or "beacon_blue" in m for m in used_materials),
                "missing emergency beacon material")
    if spec["id"] == "sedan":
        require(any(re.search(r"M_(silver|teal|wine)", m) for m in used_materials),
                "missing civilian paint material")
    return {"triangles": triangles, "size_m": dims.round(3).tolist()}


def load_pack(pack=PACK):
    """Returns an empty mapping if not installed; a present but invalid pack is an error."""
    pack = Path(pack)
    if not pack.exists():
        return {}
    manifest = json.loads((pack / "manifest.json").read_text(encoding="utf-8"))
    require(manifest["format"] == 1, "unknown CARLA manifest format")
    revision = manifest["source_revision"]
    release = re.fullmatch(r"(carlasim/carla):([0-9.]+)@sha256:[0-9a-f]{64}", revision)  # a layer of an official release
    require(release or re.fullmatch(r"[0-9a-f]{40}", revision), "pin the exact CARLA content commit or release")
    origin = f"https://hub.docker.com/r/{release[1]}" if release else SOURCE + "/src/" + revision + "/"
    assets = manifest["assets"]
    require(isinstance(assets, dict) and assets, "no imported CARLA assets")
    registry = {a["id"]: a for a in json.loads((ROOT / "registry.json").read_text())}
    found = {}
    for asset, entry in assets.items():
        require(asset in TARGETS and entry["blueprint"] == TARGETS[asset], f"not an approved source mapping: {asset}")
        require(entry["source_asset"].startswith("/Game/Carla/"), f"{asset}: missing CARLA package path")
        require(entry["license_url"] in LICENSES and entry["dependencies_reviewed"] is True
                and all(isinstance(entry[k], str) and entry[k].strip() and not entry[k].startswith("<")
                        for k in ("attribution", "changes", "license_evidence")),
                f"{asset}: asset/dependency licence review and attribution required")
        require(len(entry["sha256"]) == 3 and all(re.fullmatch(r"[0-9a-f]{64}", h) for h in entry["sha256"]), f"{asset}: all three LOD hashes required")
        stats = []
        for lod, checksum in enumerate(entry["sha256"]):
            path = pack / f"{asset}_LOD{lod}.glb"
            require(not path.is_symlink(), f"{path}: symlinks not accepted")
            data = path.read_bytes()
            require(digest(data) == checksum, f"{path}: SHA-256 mismatch")
            try:
                stats.append(glb(data, registry[asset], lod))
            except (ValueError, KeyError, IndexError, TypeError, struct.error) as exc:
                raise ValueError(f"{path}: {exc}") from exc
        for lod in stats[1:]:
            require(np.max(np.abs(np.array(lod["size_m"]) - stats[0]["size_m"]))
                    <= 0.12 * max(stats[0]["size_m"]) + 0.25, f"{asset}: LOD silhouette changed")
        require(stats[0]["triangles"] >= stats[1]["triangles"] >= stats[2]["triangles"],
                f"{asset}: LODs must become simpler")
        found[asset] = {**entry, "source": origin, "source_revision": revision,
                        "lods": stats}
    return found


def install(asset, entry, exports, pack=PACK):
    """Use verified imported visual files at the ordinary renderer paths."""
    dest = Path(exports) / "vehicle"
    dest.mkdir(parents=True, exist_ok=True)
    files = {}
    for lod, sha in enumerate(entry["sha256"]):
        name = f"{asset}_LOD{lod}.glb"
        data = (Path(pack) / name).read_bytes()
        require(digest(data) == sha, f"{name}: source changed after validation")
        files[name] = data
    for name, data in files.items():
        temp = dest / (name + ".tmp")
        temp.write_bytes(data)
        temp.replace(dest / name)
    (dest / f"{asset}.source.json").write_text(json.dumps(entry, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("check", "list"))
    parser.add_argument("--pack", type=Path, default=PACK)
    args = parser.parse_args()
    if args.command == "list":
        for asset, blueprint in TARGETS.items():
            print(f"{asset:15} {blueprint}")
        return 0
    try:
        assets = load_pack(args.pack)
    except (OSError, ValueError, KeyError, IndexError, TypeError, struct.error) as exc:
        parser.exit(1, f"CARLA pack rejected: {exc}\n")
    print(f"{len(assets)} validated CARLA vehicle imports; {len(TARGETS) - len(assets)} retain original models")
    for asset, entry in assets.items():
        print(asset, [lod["triangles"] for lod in entry["lods"]])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
