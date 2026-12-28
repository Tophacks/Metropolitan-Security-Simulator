# SPDX-License-Identifier: Apache-2.0
"""Independent checks for geometry-only temporary GLBs; publish counts, not meshes."""
import hashlib
import json
import math
from pathlib import Path
import struct
import sys


def inspect(path):
    b = path.read_bytes()
    magic, version, length, js_length, js_type = struct.unpack_from('<5I', b)
    if (magic, version, length, js_type) != (0x46546c67, 2, len(b), 0x4e4f534a):
        raise ValueError('invalid GLB header')
    model = json.loads(b[20:20+js_length])
    start = 20+js_length
    n, kind = struct.unpack_from('<2I', b, start)
    payload = b[start+8:]
    if kind != 0x004e4942 or n != len(payload) or model['buffers'][0]['byteLength'] != n:
        raise ValueError('invalid binary chunk')
    a, i = model['accessors']
    pos, idx = model['bufferViews']
    if (a['componentType'], a['type'], i['componentType'], i['type']) != (5126,'VEC3',5125,'SCALAR'):
        raise ValueError('unexpected accessor format')
    if a['count'] < 3 or i['count'] < 3 or i['count']%3 or pos['byteOffset'] != 0 or pos['byteLength'] != a['count']*12 or idx['byteOffset'] != pos['byteLength'] or idx['byteLength'] != i['count']*4 or idx['byteOffset']+idx['byteLength'] != n:
        raise ValueError('invalid buffer ranges')
    coords = list(struct.iter_unpack('<3f', payload[:idx['byteOffset']]))
    if not all(math.isfinite(v) for p in coords for v in p):
        raise ValueError('nonfinite vertices')
    if not all(v[0]<a['count'] for v in struct.iter_unpack('<I',payload[idx['byteOffset']:])):
        raise ValueError('index out of bounds')
    # A valid envelope alone is insufficient: demand nonzero triangle area.
    nondegenerate=0
    for u,v,w in struct.iter_unpack('<3I',payload[idx['byteOffset']:]):
        x,y,z=coords[u],coords[v],coords[w]
        p=[y[k]-x[k] for k in range(3)];q=[z[k]-x[k] for k in range(3)]
        if sum((p[k]*q[(k+1)%3]-p[(k+1)%3]*q[k])**2 for k in range(3))>1e-18:
            nondegenerate+=1
    if not nondegenerate:
        raise ValueError('no nondegenerate triangles')
    return {'file':path.name,'bytes':len(b),'sha256':hashlib.sha256(b).hexdigest(),
            'vertices':a['count'],'triangles':i['count']//3,'nondegenerate_triangles':nondegenerate}

if __name__=='__main__':
    root,out=map(Path,sys.argv[1:])
    results=[];failures=[]
    for f in sorted(root.glob('*.glb')):
        try: results.append(inspect(f))
        except Exception as e: failures.append({'file':f.name,'error':str(e)})
    report={'validated':len(results),'failures':failures,'samples':results,'world_integrated':False}
    out.parent.mkdir(parents=True,exist_ok=True)
    out.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
    sys.exit(0 if results and not failures else 2)
