# SPDX-License-Identifier: Apache-2.0
"""Independently verify temporary GLBs and linked placement records.
No output assets are uploaded by the public workflow.
"""
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from model_pack import inspect_glb

def validate(report, root):
    errors, meshes = [], {}
    for item in report["meshes"]:
        if not item["exported"]:
            continue
        try:
            path = (root / item["glb"]).resolve()
            if not path.is_relative_to(root.resolve()):
                raise ValueError("outside export root")
            if item["id"] in meshes:
                raise ValueError("duplicate mesh id")
            meshes[item["id"]] = inspect_glb(path)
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
            "linked_placements":len(valid),"non_origin_placements":nonzero,
            "skipped":report.get("omitted",{}),"errors":errors,"world_integrated":False,
            "world_partition_offset_verified":False,"full_scene":False,
            "passed":bool(meshes and valid and nonzero and not errors)}

if __name__=="__main__":
    source,root,out=map(Path,sys.argv[1:])
    r=validate(json.loads(source.read_text()), root)
    out.write_text(json.dumps(r,indent=2)+"\n")
    print(json.dumps(r,indent=2))
    sys.exit(0 if r["passed"] else 2)
