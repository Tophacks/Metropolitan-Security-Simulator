# SPDX-License-Identifier: Apache-2.0
"""Packs the parts of the MakeHuman base that this project needs into `CityAssets/Base/human.npz`.

    python3 -m CityAssets.people.import_base PATH_TO/mpfb2/src/mpfb/data

Only released data files are read (the mesh, the shape targets, the joint positions, the vertex weights and the masks), all of which their authors placed in the
public domain (CC0). No program code of MakeHuman or MPFB is used. See CityAssets/Base/LICENSE.md. The result is committed; nothing here runs in a build.
"""
from __future__ import annotations

import gzip
import hashlib
import heapq
import json
import sys
from pathlib import Path

import numpy as np

OUT = Path(__file__).resolve().parents[1] / "Base" / "human.npz"
STEP = 2000.0  # units per decimetre: 0.05 mm
PEOPLES, SEXES, AGES = ("african", "asian", "caucasian"), ("male", "female"), ("young", "old")
MACRO = [f"macrodetails/{p}-{s}-{a}" for p in PEOPLES for s in SEXES for a in AGES] + [
    f"macrodetails/universal-{s}-{a}-{m}muscle-{w}weight" for s in SEXES for a in AGES for m in ("min", "average", "max") for w in ("min", "average", "max")]
PAIRS = ["head/head-fat", "head/head-scale-horiz", "head/head-scale-depth", "head/head-back-scale-depth", "nose/nose-hump", "nose/nose-scale-horiz", "nose/nose-scale-vert", "nose/nose-scale-depth", "nose/nose-width1",
         "nose/nose-width2", "nose/nose-width3", "nose/nose-point-width", "nose/nose-flaring", "nose/nose-volume", "nose/nose-greek", "mouth/mouth-scale-horiz", "mouth/mouth-lowerlip-volume", "mouth/mouth-upperlip-volume",
         "mouth/mouth-lowerlip-height", "mouth/mouth-upperlip-height", "mouth/mouth-cupidsbow", "mouth/mouth-philtrum-volume", "chin/chin-width", "chin/chin-height", "chin/chin-prominent", "chin/chin-bones", "chin/chin-prognathism",
         "chin/chin-cleft", "forehead/forehead-nubian", "forehead/forehead-scale-vert", "forehead/forehead-temple", "neck/neck-double"]
SIDED = ["cheek/{}-cheek-bones", "cheek/{}-cheek-volume", "cheek/{}-cheek-inner", "eyes/{}-eye-scale", "eyes/{}-eye-bag", "eyes/{}-eye-height2", "ears/{}-ear-scale", "ears/{}-ear-wing", "ears/{}-ear-lobe"]
OTHER = ["nose/nose-point-down", "nose/nose-point-up", "nose/nose-curve-concave", "nose/nose-curve-convex", "nose/nose-base-down", "nose/nose-base-up", "head/head-oval", "head/head-round", "head/head-square", "head/head-rectangular",
         "head/head-triangular", "head/head-invertedtriangular", "head/head-diamond", "chin/chin-triangle", "mouth/mouth-angles-down", "mouth/mouth-angles-up", "mouth/mouth-laugh-lines-in", "mouth/mouth-laugh-lines-out"]
OTHER_SIDED = [f"eyes/{{}}-eye-{n}" for n in ("trans-in", "trans-out", "corner1-up", "corner1-down", "corner2-up", "corner2-down", "push1-in", "push1-out", "eyefold-down", "eyefold-up", "epicanthus-in")] + ["cheek/{}-cheek-trans-down", "cheek/{}-cheek-trans-up"]
FACES = {  # expressions: the three published versions are averaged
    "eyeBlinkLeft": "eye-left-closure", "eyeBlinkRight": "eye-right-closure", "eyeWideLeft": "eye-left-opened-up", "eyeWideRight": "eye-right-opened-up", "eyeSquintLeft": "eye-left-slit", "eyeSquintRight": "eye-right-slit",
    "browDownLeft": "eyebrows-left-down", "browDownRight": "eyebrows-right-down", "browOuterUpLeft": "eyebrows-left-extern-up", "browOuterUpRight": "eyebrows-right-extern-up", "browInnerLeft": "eyebrows-left-inner-up",
    "browInnerRight": "eyebrows-right-inner-up", "noseSneerLeft": "nose-left-elevation", "noseSneerRight": "nose-right-elevation", "jawOpen": "mouth-open", "mouthSmile": "mouth-corner-puller", "mouthFrown": "mouth-depression",
    "mouthStretch": "mouth-retraction", "mouthPucker": "mouth-pursing", "mouthFunnel": "mouth-protusion", "mouthUpperUp": "mouth-elevation", "mouthLowerDown": "mouth-depression-retraction"}
JOINTS = ["neck", "head", "head-2", "pelvis", "spine-1", "spine-2", "spine-3", "spine-4"] + [f"{s}-{n}" for s in "lr" for n in ("clavicle", "shoulder", "elbow", "hand", "hand-2", "upper-leg", "knee", "ankle", "foot-1", "foot-2", "eye")]


def read_obj(path):
    v, t, groups, g = [], [], {}, None
    for line in open(path):
        if line.startswith("v "):
            v.append([float(x) for x in line.split()[1:4]])
        elif line.startswith("vt "):
            t.append([float(x) for x in line.split()[1:3]])
        elif line.startswith("g "):
            g = line[2:].strip()
        elif line.startswith("f "):
            groups.setdefault(g, []).append([tuple(int(i) - 1 for i in c.split("/")[:2]) for c in line.split()[1:]])
    return np.array(v), np.array(t), groups


def simplify(points, tris, corners, goal, keep, weight):
    """Collapse edges onto one of their ends, cheapest first (Garland and Heckbert), so that coarse levels use a subset of the vertices and every
    shape target still applies. `corners` holds the texture vertex of each corner; seams only shorten along themselves."""
    tris, corners = [list(t) for t in tris], [list(c) for c in corners]
    p = points
    around = [set() for _ in p]
    for k, t in enumerate(tris):
        for i in t:
            around[i].add(k)
    alive, live = np.ones(len(tris), bool), len(tris)
    q = np.zeros((len(p), 4, 4))
    for t in tris:
        n = np.cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]])
        a = np.linalg.norm(n)
        if a > 1e-14:
            plane = np.append(n / a, -(n / a) @ p[t[0]])
            for i in t:
                q[i] += np.outer(plane, plane) * a * weight[i]
    wedges = lambda i: {corners[k][tris[k].index(i)] for k in around[i]}
    ends = lambda i: {j for k in around[i] for j in tris[k] if j != i}
    share = lambda i, j: [k for k in around[i] if j in tris[k]]

    def cost(i, j):
        h = np.append(p[j], 1)
        return float(h @ (q[i] + q[j]) @ h) + 1e-7 * float(((p[i] - p[j]) ** 2).sum()) * weight[i]

    def allowed(i, j):
        if i in keep:
            return None
        both = share(i, j)
        border = any(len(share(i, x)) == 1 for x in ends(i))
        if border and len(both) != 1:
            return None
        if len(ends(i) & ends(j)) != len(both):
            return None
        move = {}
        for k in both:
            move[corners[k][tris[k].index(i)]] = corners[k][tris[k].index(j)]
        if set(move) != wedges(i):
            return None
        for k in around[i]:
            if j in tris[k]:
                continue
            a = [p[x] for x in tris[k]]
            b = [p[j] if x == i else p[x] for x in tris[k]]
            n0, n1 = np.cross(a[1] - a[0], a[2] - a[0]), np.cross(b[1] - b[0], b[2] - b[0])
            if n0 @ n1 <= 0.25 * np.linalg.norm(n0) * np.linalg.norm(n1):
                return None
        return move

    heap, stamp = [], np.zeros(len(p), int)
    push = lambda i, j: heapq.heappush(heap, (cost(i, j), i, j, stamp[i], stamp[j]))
    for i in range(len(p)):
        for j in ends(i):
            push(i, j)
    while live > goal and heap:
        _, i, j, a, b = heapq.heappop(heap)
        if stamp[i] != a or stamp[j] != b or not around[i]:
            continue
        move = allowed(i, j)
        if move is None:
            continue
        near = ends(i)
        for k in list(around[i]):
            if j in tris[k]:
                alive[k] = False
                live -= 1
                for x in tris[k]:
                    around[x].discard(k)
            else:
                at = tris[k].index(i)
                tris[k][at], corners[k][at] = j, move[corners[k][at]]
                around[j].add(k)
        around[i] = set()
        q[j] += q[i]
        stamp[i] += 1
        stamp[j] += 1
        for x in ends(j):
            stamp[x] += 0
            push(j, x), push(x, j)
        for x in near:
            for y in ends(x):
                push(x, y), push(y, x)
    kept = np.nonzero(alive)[0]
    return np.array([tris[k] for k in kept]), np.array([corners[k] for k in kept])


def main(source):
    source = Path(source)
    v, t, groups = read_obj(source / "3dobjs/base.obj")
    info = json.loads((source / "mesh_metadata/basemesh_vertex_groups.json").read_text())
    span = lambda name: [i for a in info[name] for i in (range(a[0], a[1] + 1) if isinstance(a, list) else [a])]
    joints = {n: span("joint-" + n) for n in JOINTS}
    parts = {"body": groups["body"], "eye_l": groups["helper-l-eye"], "eye_r": groups["helper-r-eye"], "tongue": groups["helper-tongue"], "upper_teeth": groups["helper-upper-teeth"], "lower_teeth": groups["helper-lower-teeth"]}
    used = sorted({c[0] for fs in parts.values() for f in fs for c in f} | {i for x in joints.values() for i in x})
    at = -np.ones(len(v), int)
    at[used] = np.arange(len(used))
    pack, digest = {}, hashlib.sha256()

    names, start, index, moves = [], [0], [], []

    def target(name, share=1.0):
        d = np.zeros_like(v)
        raw = gzip.decompress((source / f"targets/{name}.target.gz").read_bytes())
        digest.update(raw)
        for line in raw.decode().splitlines():
            if line.strip() and line[0] != "#":
                q = line.split()
                d[int(q[0])] = [float(x) for x in q[1:4]]
        return d[used] * share

    def put(name, d):
        d = np.round(d * STEP).astype(int)
        i = np.nonzero(np.abs(d).max(1) > 0)[0]
        names.append(name), index.append(i.astype("<u2")), moves.append(d[i].astype("<i2")), start.append(start[-1] + len(i))

    for n in MACRO + [f"{p}-{e}" for p in PAIRS for e in ("decr", "incr")] + OTHER:
        put(n.split("/")[1], target(n))
    for n in [f"{p}-{e}" for p in SIDED for e in ("decr", "incr")] + OTHER_SIDED:
        put(n.split("/")[1].replace("{}-", ""), target(n.format("l")) + target(n.format("r")))
    for n, f in FACES.items():
        put(n, sum(target(f"expression/units/{p}/{f}", 1 / 3) for p in PEOPLES))

    weights = json.loads((source / "rigs/standard/weights.game_engine.json").read_text())["weights"]
    bones = sorted(b for b in weights if weights[b])
    w = np.zeros((len(v), len(bones)))
    for k, b in enumerate(bones):
        for i, x in weights[b]:
            w[i, k] = x
    w = w[used]
    order = np.argsort(-w, axis=1, kind="stable")[:, :4]
    top = np.take_along_axis(w, order, 1)
    top = top / np.maximum(top.sum(1, keepdims=True), 1e-9)

    # The head and neck, at three levels of detail. Eyelids, lips, nose and the outline of the ears are worth more than the skull.
    average = v[used] + sum(target(f"macrodetails/{p}-{s}-young", 1 / 6) for p in PEOPLES for s in SEXES) + sum(target(f"macrodetails/universal-{s}-young-averagemuscle-averageweight", 0.5) for s in SEXES)
    head_w = w[:, [bones.index("head")]].sum(1) + w[:, [bones.index("neck_01")]].sum(1)
    chin = average[at[joints["neck"]], 1].mean() - 0.55
    face = [[(at[a], b) for a, b in f] for f in parts["body"]]
    top_faces = [f for f in face if min(average[a][1] for a, _ in f) > chin and max(abs(average[a][0]) for a, _ in f) < 1.45 and min(head_w[a] for a, _ in f) > 0.02]
    texture = np.array(t)
    socket = lambda f: texture[f[0][1]][0] < 0.2 and 0.5 < texture[f[0][1]][1] < 0.66  # behind the eyeballs, never seen
    top_faces = [f for f in top_faces if not socket(f)]
    inner = lambda f: texture[[b for _, b in f]].mean(0)[1] < 0.147 and texture[[b for _, b in f]].mean(0)[0] > 0.74
    kind = np.array([int(inner(f)) for f in top_faces])
    tri = lambda fs: ([[f[a][0] for a in c] for f in fs for c in ((0, 1, 2), (0, 2, 3))], [[f[a][1] for a in c] for f in fs for c in ((0, 1, 2), (0, 2, 3))])
    quads = np.array([[a for a, _ in f] for f in top_faces]), np.array([[b for _, b in f] for f in top_faces])
    pack.update(head_faces_0=quads[0].astype("<u2"), head_uv_0=quads[1].astype("<u2"), head_mouth=kind.astype("u1"))

    ball = {s: average[at[sorted({c[0] for f in parts[f"eye_{s}"] for c in f})]] for s in "lr"}
    centre = {s: ball[s].mean(0) for s in "lr"}
    near = np.minimum.reduce([np.linalg.norm(average - centre[s], axis=1) for s in "lr"])
    front = average[:, 2] > centre["l"][2] - 0.05
    lip = np.zeros(len(used))
    from PIL import Image
    masks = {}
    corner = {a: b for f in parts["body"] for a, b in ((at[c[0]], c[1]) for c in f)}
    for name in ("lips", "eyelids", "face", "ears"):
        raw = (source / f"textures/mpfb_{name}.jpg").read_bytes()
        digest.update(raw)
        im = np.array(Image.open(source / f"textures/mpfb_{name}.jpg").convert("L"), float) / 255
        value = np.zeros(len(used))
        for a, b in corner.items():
            x, y = texture[b]
            value[a] = im[min(2047, int((1 - y) * 2048)), min(2047, int(x * 2048))]
        masks[name] = value
    lip = masks["lips"]
    skin = [f for f, k in zip(top_faces, kind) if not k]
    # The edge of the eyelids: of the rings of vertices around the hole behind each eye, the one that leaves the smallest opening seen from the front.
    links = {}
    for f in skin:
        ids = [a for a, _ in f]
        for a, b in zip(ids, ids[1:] + ids[:1]):
            links.setdefault(a, set()).add(b), links.setdefault(b, set()).add(a)
    count = {}
    for f in skin:
        ids = [a for a, _ in f]
        for a, b in zip(ids, ids[1:] + ids[:1]):
            count[(min(a, b), max(a, b))] = count.get((min(a, b), max(a, b)), 0) + 1
    rim = {i for e, n in count.items() if n == 1 for i in e}
    for s in "lr":
        ring, seen, best = {i for i in rim if np.linalg.norm(average[i] - centre[s]) < 0.25}, set(), None
        for _ in range(12):
            c = average[sorted(ring)].mean(0)
            order_r = sorted(ring, key=lambda i: np.arctan2(average[i][1] - c[1], average[i][0] - c[0]))
            q = average[order_r]
            area = abs(np.sum(q[:, 0] * np.roll(q[:, 1], -1) - q[:, 1] * np.roll(q[:, 0], -1))) / 2
            if best is None or area < best[0]:
                best = (area, order_r)
            seen |= ring
            ring = {j for i in ring for j in links[i]} - seen
        pack[f"lid_{s}"] = np.array(best[1]).astype("<u2")
        print("lid", s, len(best[1]), average[best[1]].min(0), average[best[1]].max(0))
    detail = 1 + 9 * (near < 0.24) * front + 6 * (lip > 0.1) + 3 * (masks["face"] > 0.5)
    level = {}
    for lod, goal in ((1, 2300), (2, 900)):
        f, c = tri(skin)
        ids = sorted({i for x in f for i in x})
        to = {i: n for n, i in enumerate(ids)}
        g, h = simplify(average[ids] / 10, [[to[i] for i in x] for x in f], c, goal, set(), detail[ids] )
        ids = np.array(ids)
        pack.update({f"head_faces_{lod}": ids[g].astype("<u2"), f"head_uv_{lod}": h.astype("<u2")})
        level[lod] = len(g)

    pack.update(
        points=np.round(v[used] * STEP).astype("<i2"), texture=np.round(t * 65535).astype("<u2"),
        body_faces=np.array([[a for a, _ in f] for f in face]).astype("<u2"),
        **{k: np.array([[at[c[0]] for c in f] for f in fs]).astype("<u2") for k, fs in parts.items() if k != "body"},
        joint_names=np.array(JOINTS), joint_start=np.cumsum([0] + [len(joints[n]) for n in JOINTS]).astype("<u2"), joint_points=np.array([at[i] for n in JOINTS for i in joints[n]]).astype("<u2"),
        bone_names=np.array(bones), weight_bones=order.astype("u1"), weight_values=np.round(top * 255).astype("u1"),
        target_names=np.array(names), target_start=np.array(start).astype("<u4"), target_index=np.concatenate(index), target_moves=np.concatenate(moves),
        **{f"mask_{k}": np.round(x * 255).astype("u1") for k, x in masks.items()})
    OUT.parent.mkdir(exist_ok=True)
    np.savez_compressed(OUT, **pack)
    print(f"{OUT}: {OUT.stat().st_size / 1e6:.2f} MB, {len(used)} points, {len(names)} targets, head {len(quads[0])} quads, {level}; sources sha256 {digest.hexdigest()}")


if __name__ == "__main__":
    main(sys.argv[1])
