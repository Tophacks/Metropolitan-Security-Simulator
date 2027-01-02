# SPDX-License-Identifier: Apache-2.0
"""Independently verify temporary GLBs and linked placement records.
No output assets are uploaded by the public workflow.
"""
import json
import math
from pathlib import Path
import sys
import struct

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from model_pack import inspect_glb

def material_channels(path):
    b = path.read_bytes()
    n = struct.unpack_from("<I",b,12)[0]
    doc = json.loads(b[20:20+n])
    payload = memoryview(b)[28+n:]
    images=doc.get("images",[])
    for image in images:
        view=doc["bufferViews"][image["bufferView"]]
        start=view.get("byteOffset",0)
        data=payload[start:start+view["byteLength"]]
        if image.get("mimeType")=="image/png" and bytes(data[:8])==b"\x89PNG\r\n\x1a\n": continue
        if image.get("mimeType")=="image/jpeg" and bytes(data[:2])==b"\xff\xd8": continue
        raise ValueError("unrecognized embedded image")
    base=0
    used={p["material"] for m in doc.get("meshes",[]) for p in m.get("primitives",[]) if "material" in p}
    for i in used:
        mat=doc["materials"][i]
        ref=mat.get("pbrMetallicRoughness",{}).get("baseColorTexture")
        if ref is not None:
            texture=doc["textures"][ref["index"]]
            image=images[texture["source"]]
            if image is not None: base+=1
    return base

def validate(report, root):
    errors, meshes, base_color = [], {}, {}
    for item in report["meshes"]:
        if not item["exported"]:
            continue
        try:
            path = (root / item["glb"]).resolve()
            if not path.is_relative_to(root.resolve()):
                raise ValueError("outside export root")
            if item["id"] in meshes:
                raise ValueError("duplicate mesh id")
            metrics = inspect_glb(path)
            base_color[item["id"]] = material_channels(path)
            meshes[item["id"]] = metrics
        except Exception as e:
            errors.append(f'{item["id"]}: {e}')
    cells = {c["path"] for c in report["cells"] if c["parsed"]}
    components, valid = set(), []
    for row in report.get("placements", []):
        try:
            identity = (row["cell"], row["component"])
            p,q,s = (row[k] for k in ("position","rotation","scale"))
            if (row["mesh"] not in meshes or row["cell"] not in cells or identity in components
                or (len(p),len(q),len(s)) != (3,4,3)
                or not all(math.isfinite(x) for x in p+q+s)
                or abs(sum(x*x for x in q)-1) > .021
                or any(abs(x)<1e-6 for x in s)):
                raise ValueError("invalid reference or transform")
            components.add(identity)
            valid.append(row)
        except Exception as e:
            errors.append(f'{row.get("component")}: {e}')
    textured = sum(m["images"]>0 for m in meshes.values())
    nonzero = sum(any(abs(x)>0.1 for x in r["position"]) for r in valid)
    return {"validated_meshes":len(meshes), "textured_meshes":textured,
            "base_color_textured_meshes":sum(x>0 for x in base_color.values()),
            "material_sample_passed":any(x>0 for x in base_color.values()),
            "linked_placements":len(valid),"non_origin_placements":nonzero,
            "skipped":report.get("omitted",{}),"errors":errors,"world_integrated":False,
            "world_partition_offset_verified":False,"full_scene":False,
            "passed":bool(meshes and valid and nonzero and not errors)}

if __name__=="__main__":
    source,root,out=map(Path,sys.argv[1:4])
    r=validate(json.loads(source.read_text()), root)
    out.write_text(json.dumps(r,indent=2)+"\n")
    print(json.dumps(r,indent=2))
    sys.exit(0 if r["passed"] and ("--require-material" not in sys.argv or r["material_sample_passed"]) else 2)
