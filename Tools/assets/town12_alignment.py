# SPDX-License-Identifier: Apache-2.0
"""Measure real lane-to-road-surface alignment for a bounded converted sample.

The geometry report must refer to the files produced by the same scene probe.
This check never creates substitute roads, and a successful sample does not
certify the entire map. Paths outside the export root are rejected.
"""
from __future__ import annotations
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import struct

from model_pack import inspect_glb

CELL = 20.0
MAX_TRIANGLES = 1_000_000
MAX_GRID_REFS = 5_000_000
SOURCE_HASH = "f98c73781417021cd0e9821bad3fecd69a192b837ade0b9aed12be3cfe69d32e"


def vec_add(a,b): return tuple(x+y for x,y in zip(a,b))
def cross(a,b): return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])


def transform(p, data):
    if "matrix" in data:
        m=data["matrix"]
        if len(m)!=16 or not all(math.isfinite(i) for i in m) or any(abs(m[i]) > 1e-8 for i in (3,7,11)) or abs(m[15]-1)>1e-8:
            raise ValueError("invalid affine matrix")
        return tuple(m[i]*p[0]+m[i+4]*p[1]+m[i+8]*p[2]+m[i+12] for i in range(3))
    t=data.get("translation",data.get("position",[0,0,0]))
    s=data.get("scale",[1,1,1]); q=data.get("rotation",[0,0,0,1])
    if len(t)!=3 or len(s)!=3 or len(q)!=4 or not all(math.isfinite(x) for x in [*t,*s,*q]) or abs(sum(x*x for x in q)-1)>.021:
        raise ValueError("invalid TRS")
    v=tuple(p[i]*s[i] for i in range(3))
    u=tuple(2*x for x in cross(q[:3],v))
    return vec_add(t,vec_add(v,vec_add(tuple(q[3]*x for x in u),cross(q[:3],u))))


def mesh_triangles(path):
    inspect_glb(path)
    b=path.read_bytes()
    n=struct.unpack_from("<I",b,12)[0]
    doc=json.loads(b[20:20+n]); payload=memoryview(b)[28+n:]
    def read_accessor(index, typ):
        a=doc["accessors"][index]; v=doc["bufferViews"][a["bufferView"]]
        if a["type"]!=typ or a.get("sparse"): raise ValueError("unsupported accessor")
        fmt, size={5121:("B",1),5123:("H",2),5125:("I",4),5126:("f",4)}[a["componentType"]]
        dims=3 if typ=="VEC3" else 1
        stride=v.get("byteStride",size*dims)
        offset=v.get("byteOffset",0)+a.get("byteOffset",0)
        if stride<size*dims or offset+(a["count"]-1)*stride+size*dims>v.get("byteOffset",0)+v["byteLength"]:
            raise ValueError("out of view")
        return [struct.unpack_from("<"+fmt*dims,payload,offset+i*stride) for i in range(a["count"])]
    def walk(index, parents, seen):
        if index in seen or len(seen)>128: raise ValueError("node cycle")
        node=doc["nodes"][index]
        if "skin" in node: raise ValueError("skinned road mesh")
        chain=[node,*parents]
        if "mesh" in node:
            for primitive in doc["meshes"][node["mesh"]]["primitives"]:
                vertices=read_accessor(primitive["attributes"]["POSITION"],"VEC3")
                def point(v):
                    for x in chain: v=transform(v,x)
                    return v
                vertices=[point(v) for v in vertices]
                indices=[x[0] for x in read_accessor(primitive["indices"],"SCALAR")] if "indices" in primitive else range(len(vertices))
                for i in range(0,len(indices),3):
                    yield tuple(vertices[indices[i+j]] for j in range(3))
        for child in node.get("children",[]): yield from walk(child,chain,seen|{index})
    for index in doc["scenes"][doc.get("scene",0)]["nodes"]:
        yield from walk(index,[],set())


def height_at(x,z,tri):
    a,b,c=tri
    d=(b[2]-c[2])*(a[0]-c[0])+(c[0]-b[0])*(a[2]-c[2])
    if abs(d)<1e-10:return None
    u=((b[2]-c[2])*(x-c[0])+(c[0]-b[0])*(z-c[2]))/d
    v=((c[2]-a[2])*(x-c[0])+(a[0]-c[0])*(z-c[2]))/d
    w=1-u-v
    return u*a[1]+v*b[1]+w*c[1] if min(u,v,w)>=-1e-7 else None


def align(scene, root, graph, tolerance=.5, minimum=20):
    if graph.get("source_sha256")!=SOURCE_HASH or not graph.get("summary",{}).get("passed") or graph.get("frame",{}).get("axes")!="CARLA x-forward, y-right, z-up, yaw degrees":
        raise ValueError("unverified Town12 lane coordinates")
    roads={m["id"]:m for m in scene["meshes"] if m.get("exported") and "/static/road/town12/" in m["source"].replace("\\","/").lower()}
    # Do not infer road type from a name such as 'roadside lamp'.
    cache={}; grid=defaultdict(list); n=refs=0; bounds=[]
    for placement in scene["placements"]:
        m=roads.get(placement["mesh"])
        if m is None: continue
        if m["id"] not in cache:
            path=(root/m["glb"]).resolve()
            if not path.is_relative_to(root.resolve()):raise ValueError("unsafe road mesh path")
            triangles=[]
            for tri in mesh_triangles(path):
                if len(triangles)>=MAX_TRIANGLES: raise ValueError("road mesh exceeds triangle budget")
                triangles.append(tri)
            cache[m["id"]]=triangles
        footprint=[math.inf,math.inf,-math.inf,-math.inf]
        for tri in cache[m["id"]]:
            t=tuple(transform(v,placement) for v in tri)
            if not all(math.isfinite(x) for v in t for x in v):raise ValueError("nonfinite world vertex")
            lo=min(v[0] for v in t),min(v[2] for v in t)
            hi=max(v[0] for v in t),max(v[2] for v in t)
            footprint=[min(footprint[0],lo[0]),min(footprint[1],lo[1]),max(footprint[2],hi[0]),max(footprint[3],hi[1])]
            a,b=(math.floor(v/CELL) for v in lo)
            c,d=(math.floor(v/CELL) for v in hi)
            n+=1; refs+=(c-a+1)*(d-b+1)
            if n>MAX_TRIANGLES or refs>MAX_GRID_REFS:raise ValueError("alignment budget exceeded")
            for i in range(a,c+1):
                for j in range(b,d+1):grid[i,j].append(t)
        bounds.append(footprint)
    hits=[]; candidate=0; lane_ids=set()
    for lane in graph["lanes"]:
        for _,x,z,y,*_rest in lane["geometry"]:
            if not any(a<=x<=c and b<=z<=d for a,b,c,d in bounds):continue
            candidate+=1
            hs=[h for t in grid.get((math.floor(x/CELL),math.floor(z/CELL)),()) if (h:=height_at(x,z,t)) is not None]
            if hs:
                hits.append(min(abs(y-h) for h in hs))
                lane_ids.add(tuple(lane["id"]))
    within=sum(x<=tolerance for x in hits)
    # Bounding rectangles include neighbouring roads: report misses separately,
    # and only accept known projected triangle hits for elevation agreement.
    return {"sample_only":True,"world_integrated":False,"road_meshes":len(cache),
            "road_placements":len(bounds),"triangles":n,"candidate_lane_samples":candidate,
            "surface_hits":len(hits),"lane_ids":len(lane_ids),"within_tolerance":within,
            "tolerance_m":tolerance,"max_residual_m":max(hits,default=None),
            "passed":len(hits)>=minimum and len(lane_ids)>=2 and within>=.95*len(hits)}

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("scene",type=Path);p.add_argument("root",type=Path);p.add_argument("lanes",type=Path);p.add_argument("output",type=Path)
    a=p.parse_args()
    result=align(json.loads(a.scene.read_text()),a.root,json.loads(a.lanes.read_text()))
    a.output.write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result,indent=2))
    raise SystemExit(0 if result["passed"] else 2)
