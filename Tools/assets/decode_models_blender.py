# SPDX-License-Identifier: Apache-2.0
"""Decode actual exported models with an independent Blender runtime.

Run: blender -b --factory-startup -t 2 --python-exit-code 1 \
     --python Tools/assets/decode_models_blender.py -- --output report.json
"""
import argparse
import json
from pathlib import Path
import sys
import time

import bpy


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--root", type=Path, default=Path("CityAssets/Exports"))
    p.add_argument("--registry", type=Path, default=Path("CityAssets/registry.json"))
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--representative", action="store_true", help="largest LOD0 asset of each category")
    args = p.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    registry = json.loads(args.registry.read_text())
    specs = registry if not args.representative else [
        max((r for r in registry if r["category"] == cat), key=lambda r: r["lods"][0]["triangles"])
        for cat in sorted({r["category"] for r in registry})]
    results, failures = [], []
    for spec in specs:
        for lod in range(len(spec["lods"])):
            file = args.root / spec["category"] / f'{spec["id"]}_LOD{lod}.glb'
            try:
                bpy.ops.wm.read_factory_settings(use_empty=True)
                start = time.monotonic()
                result = bpy.ops.import_scene.gltf(filepath=str(file.resolve()))
                meshes = [o for o in bpy.data.objects if o.type == "MESH"]
                triangles = sum(sum(len(face.vertices) - 2 for face in o.data.polygons) for o in meshes)
                arms = [o for o in bpy.data.objects if o.type == "ARMATURE"]
                info = {"file": str(file), "triangles": triangles, "meshes": len(meshes),
                        "armatures": len(arms), "actions": len(bpy.data.actions), "elapsed_s": time.monotonic() - start}
                if "FINISHED" not in result or not meshes or triangles <= 0:
                    raise ValueError("decoder loaded no triangle geometry")
                if spec.get("bones", 0) and (not arms or (lod in (0, 2) and not bpy.data.actions)):
                    raise ValueError("decoder loaded incomplete character rig or animation")
                results.append(info)
                print("DECODE_OK", info, flush=True)
            except Exception as e:
                failures.append({"file": str(file), "error": str(e)})
                print("DECODE_FAILED", file, str(e), flush=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    report = {"blender": bpy.app.version_string, "expected": sum(len(s["lods"]) for s in specs),
              "verified": len(results), "files": results, "failures": failures, "passed": not failures and bool(results)}
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    if not report["passed"]:
        raise RuntimeError("Model decoder validation failed")


if __name__ == "__main__":
    main()
