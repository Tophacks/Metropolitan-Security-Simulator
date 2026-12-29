# SPDX-License-Identifier: Apache-2.0
"""Verify complete GLB model packs without loading meshes or requiring Blender.

Structural check, not a replacement for visual, animation or collision tests.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def inspect_glb(path):
    size = path.stat().st_size
    with path.open("rb") as f:
        require(f.read(4) == b"glTF" and struct.unpack("<II", f.read(8)) == (2, size), "bad GLB header")
        n, tag = struct.unpack("<I4s", f.read(8))
        require(tag == b"JSON" and n % 4 == 0 and n + 28 <= size, "bad JSON chunk")
        doc = json.loads(f.read(n))
        binary_length, tag = struct.unpack("<I4s", f.read(8))
        require(tag == b"BIN\0" and 28 + n + binary_length == size, "bad BIN chunk")
    buffers = doc.get("buffers", [])
    require(doc.get("asset", {}).get("version") == "2.0" and len(buffers) == 1
            and "uri" not in buffers[0] and 0 <= binary_length - buffers[0]["byteLength"] <= 3,
            "buffers not embedded")
    views = doc.get("bufferViews", [])
    for v in views:
        require(v.get("buffer") == 0 and 0 <= v.get("byteOffset", 0)
                and 0 < v["byteLength"] <= buffers[0]["byteLength"] - v.get("byteOffset", 0),
                "bad buffer view")
    for image in doc.get("images", []):
        require("uri" not in image and 0 <= image.get("bufferView", -1) < len(views),
                "external or missing image")
    require(not set(doc.get("extensionsRequired", [])) &
            {"KHR_draco_mesh_compression", "EXT_meshopt_compression", "KHR_texture_basisu"},
            "runtime decoder not installed")
    accessors = doc.get("accessors", [])
    vertices = triangles = primitives = 0
    for mesh in doc.get("meshes", []):
        for p in mesh.get("primitives", []):
            require(p.get("mode", 4) == 4, "non-triangle primitive")
            pi = p.get("attributes", {}).get("POSITION", -1)
            require(0 <= pi < len(accessors), "no position accessor")
            a = accessors[pi]
            require(a.get("type") == "VEC3" and a.get("componentType") == 5126
                    and not a.get("sparse") and 0 <= a.get("bufferView", -1) < len(views), "bad position accessor")
            v = views[a["bufferView"]]
            count, offset, stride = a["count"], a.get("byteOffset", 0), v.get("byteStride", 12)
            require(count >= 3 and offset >= 0 and stride >= 12 and
                    offset + (count - 1) * stride + 12 <= v["byteLength"], "positions outside buffer")
            vertices += count
            if "indices" in p:
                ii = p["indices"]
                require(0 <= ii < len(accessors), "invalid index accessor")
                i = accessors[ii]
                require(i.get("type") == "SCALAR" and i.get("componentType") in (5121, 5123, 5125)
                        and 0 <= i.get("bufferView", -1) < len(views) and not i.get("sparse"), "bad indices")
                iv = views[i["bufferView"]]
                component_size = {5121: 1, 5123: 2, 5125: 4}[i["componentType"]]
                icount, ioffset = i["count"], i.get("byteOffset", 0)
                require(icount >= 3 and icount % 3 == 0 and ioffset >= 0 and
                        ioffset + icount * component_size <= iv["byteLength"], "indices outside buffer")
                triangles += icount // 3
            else:
                require(count % 3 == 0, "unindexed triangle count")
                triangles += count // 3
            primitives += 1
    require(vertices > 0 and triangles > 0 and doc.get("nodes") and doc.get("scenes"), "empty model")
    with path.open("rb") as f:
        sha = hashlib.file_digest(f, "sha256").hexdigest()
    return {"bytes": size, "sha256": sha, "meshes": len(doc["meshes"]), "primitives": primitives,
            "vertices": vertices, "triangles": triangles, "images": len(doc.get("images", [])),
            "skins": len(doc.get("skins", [])), "animations": len(doc.get("animations", []))}


def check_models(registry, root):
    entries, failed = [], []
    for spec in registry:
        for lod in range(len(spec["lods"])):
            filename = f'{spec["category"]}/{spec["id"]}_LOD{lod}.glb'
            try:
                result = inspect_glb(root / filename)
                if spec.get("bones", 0):
                    require(result["skins"] > 0, "rigged model missing skin")
                    if lod in (0, 2):
                        require(result["animations"] > 0, "rigged model missing animation")
                entries.append({"file": filename, **result})
            except (OSError, ValueError, KeyError, TypeError, struct.error) as e:
                failed.append({"file": filename, "error": str(e)})
    count = sum(len(s["lods"]) for s in registry)
    return {"expected": count, "verified": len(entries), "bytes": sum(e["bytes"] for e in entries),
            "files": entries, "failures": failed, "passed": count > 0 and not failed}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--registry", type=Path, default=Path("CityAssets/registry.json"))
    p.add_argument("--root", type=Path, default=Path("CityAssets/Exports"))
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    r = check_models(json.loads(a.registry.read_text()), a.root)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(json.dumps(r, indent=2) + "\n")
    print(json.dumps({k: v for k, v in r.items() if k != "files"}, indent=2)[:8000])
    return 0 if r["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
