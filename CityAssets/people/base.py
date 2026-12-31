# SPDX-License-Identifier: Apache-2.0
"""The human form underneath everybody: a public-domain (CC0) base mesh with shape targets, fitted to this project's skeleton.

`Base/human.npz` holds the data and `Base/LICENSE.md` says where it comes from. A person is a mix of targets for age, sex, muscle, weight and facial traits. Its
parts are then moved bone by bone onto our skeleton, so that every animation, garment and piece of equipment keeps working. Clothes are not laid over
the mesh itself but over a signed distance field of it, which is what `Lattice` makes.
"""
from __future__ import annotations

from functools import lru_cache
from pathlib import Path

import numpy as np

from ..core.field import smooth

STEP = 20000.0  # stored units per metre
PEOPLES = ("african", "asian", "caucasian")


class Data:
    def __init__(self):
        z = np.load(Path(__file__).resolve().parents[1] / "Base" / "human.npz")
        self.z = {k: z[k] for k in z.files}
        turn = lambda a: np.stack((a[:, 2], a[:, 0], a[:, 1]), 1)  # X forward, Y left, Z up
        self.points = turn(self.z["points"].astype(float)) / STEP
        self.moves, start, names = turn(self.z["target_moves"].astype(float)) / STEP, self.z["target_start"], list(self.z["target_names"])
        self.targets = {str(n): slice(int(start[k]), int(start[k + 1])) for k, n in enumerate(names)}
        self.index = self.z["target_index"].astype(int)
        self.joints = {str(n): self.z["joint_points"][a:b].astype(int) for n, a, b in zip(self.z["joint_names"], self.z["joint_start"], self.z["joint_start"][1:])}
        self.bones = [str(b) for b in self.z["bone_names"]]
        w = np.zeros((len(self.points), len(self.bones)))
        np.put_along_axis(w, self.z["weight_bones"].astype(int), self.z["weight_values"] / 255.0, 1)
        self.weights = w / np.maximum(w.sum(1, keepdims=True), 1e-9)
        self.faces = self.z["body_faces"].astype(int)
        self.texture = self.z["texture"] / 65535.0
        self.average = self.mix({**{f"{p}-{s}-young": 1 / 6 for p in PEOPLES for s in ("male", "female")}, **{f"universal-{s}-young-averagemuscle-averageweight": 0.5 for s in ("male", "female")}})

    def mix(self, shares, start=None):
        """The base with a share of each target added; a trait `name` in -1..1 stands for the pair name-decr and name-incr."""
        v = (self.points if start is None else start).copy()
        for name, x in shares.items():
            if abs(x) < 1e-6:
                continue
            if name not in self.targets:
                name, x = f"{name}-{'incr' if x > 0 else 'decr'}", abs(x)
            s = self.targets[name]
            v[self.index[s]] += self.moves[s] * x
        return v

    def joint(self, v, name):
        return v[self.joints[name]].mean(0)


@lru_cache(maxsize=1)
def data():
    return Data()


def build(frame, old, muscle, weight, mixture):
    """Targets for a build. `frame` runs from female to male, `weight` from thin (0) over average (0.5) to heavy (1) and a little beyond."""
    out = {}
    three = lambda x: {"min": max(0.0, 1 - 2 * x) if x <= 0.5 else 0.0, "average": 1 - abs(2 * x - 1) if 0 <= x <= 1 else 1 - abs(2 * x - 1), "max": max(0.0, 2 * x - 1)}
    ms, ws = three(muscle), three(weight)
    for sex, a in (("male", frame), ("female", 1 - frame)):
        for age, b in (("old", old), ("young", 1 - old)):
            for p, c in zip(PEOPLES, mixture):
                out[f"{p}-{sex}-{age}"] = a * b * c
            for m, c in ms.items():
                for w, d in ws.items():
                    out[f"universal-{sex}-{age}-{m}muscle-{w}weight"] = a * b * c * d
    return out


def turning(a, b):
    """The smallest rotation that takes direction a to direction b."""
    a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
    v, c = np.cross(a, b), a @ b
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k / (1 + c)


#: where the head of the average base stands in the local axes of `Head`: origin at chin height below the middle of the skull, 227 mm tall
HEAD_ORIGIN, HEAD_SIZE = np.array((0.0475, 0.0, 0.6205)), 1.030


def head_space(v):
    """The points in the local axes of the head, without the differences in overall size and place that belong to the body."""
    d = data()
    skull = np.nonzero((d.weights[:, d.bones.index("head")] > 0.95) & (d.average[:, 2] > 0.70))[0]
    a, b = d.average[skull], v[skull]
    ca, cb = a.mean(0), b.mean(0)
    size = np.sqrt(((a - ca) ** 2).sum() / ((b - cb) ** 2).sum()) ** 0.8
    return ((v - cb) * size + ca - HEAD_ORIGIN) * HEAD_SIZE


def fit(v, skeleton, h, k, girth, head_to_world, heavy=0.8):
    """Moves the points onto our skeleton. `girth` widens limbs and trunk, `head_to_world` places the local head."""
    d, sk = data(), skeleton
    J = lambda n: d.joint(v, n)
    floor = v[d.faces.ravel(), 2].min()
    stature = v[d.faces.ravel(), 2].max() - floor
    s = h / stature * girth
    # Trunk: heights follow the joints, width follows the shoulders and the hips
    hip, shoulder, neck, waist = J("l-upper-leg"), J("l-shoulder"), J("neck"), (J("spine-3") + J("spine-4")) / 2
    H = {b: np.array(sk.head[b]) for b in sk.head}
    zs = np.array([hip[2] - 1.0, hip[2], waist[2], shoulder[2], neck[2], neck[2] + 1.0])
    up = h / stature
    zt = np.array([H["thigh_l"][2] - up, H["thigh_l"][2], H["thigh_l"][2] + (H["upperarm_l"][2] - H["thigh_l"][2]) * (waist[2] - hip[2]) / (shoulder[2] - hip[2]), H["upperarm_l"][2], H["neck_01"][2] + 0.010 * k, H["neck_01"][2] + 0.010 * k + up])
    xs, xt = np.array([hip[2], waist[2], shoulder[2], neck[2]]), np.array([hip[0], (hip[0] + shoulder[0]) / 2 + 0.004, shoulder[0] + 0.012, neck[0] + 0.024])
    wide = np.array([0.7 + 0.3 * H["thigh_l"][1] / (hip[1] * s), 1.0, H["upperarm_l"][1] / (shoulder[1] * s), H["upperarm_l"][1] / (shoulder[1] * s)])

    def trunk(p):
        return np.stack(((p[:, 0] - np.interp(p[:, 2], xs, xt)) * s, p[:, 1] * s * np.interp(p[:, 2], xs, wide), np.interp(p[:, 2], zs, zt)), 1)

    def bone(a, b, A, B, thick):
        """Takes the segment a-b to A-B, stretched along itself and scaled by `thick` across."""
        r, u = turning(b - a, B - A), (B - A) / np.linalg.norm(B - A)
        ratio = np.linalg.norm(B - A) / np.linalg.norm(b - a)
        m = (np.eye(3) * thick + np.outer(u, u) * (ratio - thick)) @ r
        return lambda p: (p - a) @ m.T + A

    out = np.zeros_like(v)
    w = {b: d.weights[:, i] for i, b in enumerate(d.bones)}
    total = np.zeros(len(v))

    def add(share, moved):
        nonlocal out
        out += share[:, None] * moved
        total[:] += share

    much = max(0.0, heavy - 0.8)
    slim = up * min(girth ** 0.4, 1.02) * (1 - 0.15 * much)  # forearms and wrists gain less than the rest
    skull = head_to_world(head_space(v))
    add(w["head"], skull)
    add(sum(w[b] for b in ("pelvis", "spine_01", "spine_02", "spine_03", "clavicle_l", "clavicle_r")), trunk(v))
    # The neck passes from the trunk to the head over its length.
    t = smooth(neck[2] - 0.012, J("head")[2] - 0.018, v[:, 2] + 0.35 * (neck[0] - v[:, 0]))[:, None]
    add(w["neck_01"], trunk(v) * (1 - t) + skull * t)
    for side in "lr":
        S, E, W, K = J(f"{side}-shoulder"), J(f"{side}-elbow"), J(f"{side}-hand"), J(f"{side}-hand-2")
        add(w[f"upperarm_{side}"], bone(S, E, H[f"upperarm_{side}"], H[f"lowerarm_{side}"], s * (0.95 - 0.06 * much))(v))
        add(w[f"lowerarm_{side}"], bone(E, W, H[f"lowerarm_{side}"], H[f"hand_{side}"], slim * 1.07)(v))
        reach = np.linalg.norm(K - W) * up
        B = H[f"hand_{side}"] + (np.array(sk.tail[f"hand_{side}"]) - H[f"hand_{side}"]) / np.linalg.norm(np.array(sk.tail[f"hand_{side}"]) - H[f"hand_{side}"]) * reach
        hand = bone(W, K, H[f"hand_{side}"], B, up)(v)
        add(sum(w[b] for b in d.bones if b.endswith("_" + side) and b.split("_")[0] in ("hand", "thumb", "index", "middle", "ring", "pinky")), hand)
        T, N, A = J(f"{side}-upper-leg"), J(f"{side}-knee"), J(f"{side}-ankle")
        add(w[f"thigh_{side}"], bone(T, N, H[f"thigh_{side}"], H[f"calf_{side}"], s)(v))
        add(w[f"calf_{side}"], bone(N, A, H[f"calf_{side}"], H[f"foot_{side}"], s)(v))
        add(w[f"foot_{side}"] + w[f"ball_{side}"], (v - A) * up + H[f"foot_{side}"])
    return np.where(total[:, None] > 0.5, out / np.maximum(total, 1e-9)[:, None], trunk(v)), skull


def volume(v, faces):
    a, b, c, d = (v[faces[:, i]] for i in range(4))
    return float((np.einsum("ij,ij->i", a, np.cross(b, c)) + np.einsum("ij,ij->i", a, np.cross(c, d))).sum() / 6)


class Lattice:
    """Signed distance to a closed mesh, sampled on a grid and read back by interpolation. Exact near the surface, a safe estimate further away."""

    def __init__(self, v, tris, low, high, step, reach=0.06):
        self.low, self.step = np.asarray(low, float), step
        n = self.n = np.ceil((np.asarray(high) - self.low) / step).astype(int) + 1
        g = [self.low[i] + step * np.arange(n[i]) for i in range(3)]
        t = v[tris]
        lo, hi = t.min(1), t.max(1)
        t = t[((hi > self.low - 0.03) & (lo < self.low + (n - 1) * step + 0.03)).all(1)]
        lo, hi = t.min(1), t.max(1)
        inside = self._parity(t, g)
        near = np.full((*n, 3), np.nan)
        best = np.full(n, 9.0)
        i0 = np.clip(np.floor((lo - self.low) / step).astype(int) - 1, 0, n - 1)
        i1 = np.clip(np.ceil((hi - self.low) / step).astype(int) + 1, 0, n - 1)
        size = i1 - i0 + 1
        # Triangles whose boxes have the same size are done together.
        key = size[:, 0] * 10000 + size[:, 1] * 100 + size[:, 2]
        flat_best, flat_near = best.reshape(-1), near.reshape(-1, 3)
        for one in np.unique(key):
            chosen = np.nonzero(key == one)[0]
            box = size[chosen[0]]
            o = np.stack(np.meshgrid(*(np.arange(x) for x in box), indexing="ij"), -1).reshape(-1, 3)
            for part in np.array_split(chosen, max(1, len(chosen) * len(o) // 400000)):
                cell = (i0[part][:, None] + o[None]).reshape(-1, 3)
                q = self.low + cell * step
                c = closest(q, np.repeat(t[part], len(o), 0))
                r = np.sqrt(((q - c) ** 2).sum(1))
                at = (cell[:, 0] * n[1] + cell[:, 1]) * n[2] + cell[:, 2]
                order = np.lexsort((np.arange(len(r)), np.round(r, 9), at))
                first = order[np.concatenate(([True], at[order][1:] != at[order][:-1]))]
                better = first[r[first] < flat_best[at[first]] - 1e-10]
                flat_best[at[better]] = r[better]
                flat_near[at[better]] = c[better]
        # Closest points are handed on from cell to cell.
        P = np.stack(np.meshgrid(*g, indexing="ij"), -1)
        far = 2 ** int(np.ceil(np.log2(max(1.0, reach / step))))
        for jump in [far // 2 ** i for i in range(int(np.log2(far)) + 1)] + [1, 1]:
            for axis in range(3):
                for way in (1, -1):
                    if jump >= n[axis]:
                        continue
                    a, b = [slice(None)] * 3, [slice(None)] * 3
                    a[axis], b[axis] = (slice(jump, None), slice(None, -jump)) if way == 1 else (slice(None, -jump), slice(jump, None))
                    a, b = tuple(a), tuple(b)
                    take = near[b]
                    r = np.sqrt(((P[a] - take) ** 2).sum(-1))
                    ok = r < best[a] - 1e-10  # false where there is nothing to hand on
                    best[a] = np.where(ok, r, best[a])
                    near[a] = np.where(ok[..., None], take, near[a])
        self.d = np.where(inside, -1, 1) * np.round(np.minimum(best, reach), 7)

    @staticmethod
    def _parity(t, g):
        """Which grid points are inside, from the crossings of lines along X."""
        gy, gz = g[1] + 1.37e-6, g[2] + 0.73e-6  # off the vertices
        n = (len(g[0]), len(gy), len(gz))
        flips = np.zeros(n, int)
        a, b, c = t[:, 0], t[:, 1], t[:, 2]
        lo, hi = t.min(1), t.max(1)
        j0, j1 = np.searchsorted(gy, lo[:, 1]), np.searchsorted(gy, hi[:, 1])
        k0, k1 = np.searchsorted(gz, lo[:, 2]), np.searchsorted(gz, hi[:, 2])
        rows = [(m, j, k) for m in np.nonzero((j1 > j0) & (k1 > k0))[0].tolist() for j in range(j0[m], j1[m]) for k in range(k0[m], k1[m])]
        if rows:
            m, j, k = np.array(rows).T
            y, z = gy[j], gz[k]
            e = lambda p, q: (q[m, 1] - p[m, 1]) * (z - p[m, 2]) - (q[m, 2] - p[m, 2]) * (y - p[m, 1])
            u, w, s = e(b, c), e(c, a), e(a, b)
            ok = ((u >= 0) & (w >= 0) & (s >= 0)) | ((u <= 0) & (w <= 0) & (s <= 0))
            total = np.where(np.abs(u + w + s) > 1e-18, u + w + s, 1)
            x = (u * a[m, 0] + w * b[m, 0] + s * c[m, 0]) / total
            i = np.searchsorted(g[0], x)
            ok &= i < n[0]
            np.add.at(flips, (i[ok], j[ok], k[ok]), 1)
        return np.cumsum(flips, 0) % 2 == 1

    def __call__(self, p):
        q = (np.asarray(p, float) - self.low) / self.step
        c = np.clip(q, 0, self.n - 1.000001)
        i = c.astype(int)
        f = c - i
        n1, n2 = self.n[1], self.n[2]
        flat = self.d.reshape(-1)
        at = (i[:, 0] * n1 + i[:, 1]) * n2 + i[:, 2]
        x0 = 1 - f[:, 0]
        out = 0.0
        for a, wa in ((0, x0), (n1 * n2, f[:, 0])):
            for b, wb in ((0, 1 - f[:, 1]), (n2, f[:, 1])):
                out = out + wa * wb * (flat[at + a + b] * (1 - f[:, 2]) + flat[at + a + b + 1] * f[:, 2])
        return out + np.sqrt(((q - c) ** 2).sum(1)) * self.step


def closest(p, t):
    """The point of each triangle that lies closest to each point (Ericson, Real-Time Collision Detection, 5.1.5)."""
    a, b, c = t[:, 0], t[:, 1], t[:, 2]
    dot = lambda x, y: np.einsum("ij,ij->i", x, y)
    ab, ac, ap, bp, cp = b - a, c - a, p - a, p - b, p - c
    d1, d2, d3, d4, d5, d6 = dot(ab, ap), dot(ac, ap), dot(ab, bp), dot(ac, bp), dot(ab, cp), dot(ac, cp)
    va, vb, vc = d3 * d6 - d5 * d4, d5 * d2 - d1 * d6, d1 * d4 - d3 * d2
    with np.errstate(divide="ignore", invalid="ignore"):
        k = 1 / (va + vb + vc)
        out = a + ab * (vb * k)[:, None] + ac * (vc * k)[:, None]
        w = (d4 - d3) / ((d4 - d3) + (d5 - d6))
        out = np.where(((va <= 0) & (d4 - d3 >= 0) & (d5 - d6 >= 0))[:, None], b + (c - b) * w[:, None], out)
        out = np.where(((vb <= 0) & (d2 >= 0) & (d6 <= 0))[:, None], a + ac * (d2 / (d2 - d6))[:, None], out)
        out = np.where(((d6 >= 0) & (d5 <= d6))[:, None], c, out)
        out = np.where(((vc <= 0) & (d1 >= 0) & (d3 <= 0))[:, None], a + ab * (d1 / (d1 - d3))[:, None], out)
        out = np.where(((d3 >= 0) & (d4 <= d3))[:, None], b, out)
        out = np.where(((d1 <= 0) & (d2 <= 0))[:, None], a, out)
    return np.where(np.isfinite(out), out, a)


def triangles(faces):
    return np.concatenate((faces[:, [0, 1, 2]], faces[:, [0, 2, 3]]))


@lru_cache(maxsize=1)
def ears():
    """Vertices of the ears, and for each the neighbours that a smooth skull would put it between."""
    d = data()
    ear = (d.z["mask_ears"] > 40) & (d.weights[:, d.bones.index("head")] > 0.5) & (d.average[:, 2] > 0.6)
    pairs = np.unique(np.concatenate([np.sort(d.faces[:, [i, (i + 1) % 4]], 1) for i in range(4)]), axis=0)
    grown = ear.copy()
    for _ in range(1):
        for a, b in ((0, 1), (1, 0)):
            grown[pairs[ear[pairs[:, a]], b]] = True
    pairs = pairs[grown[pairs].any(1)]
    return np.nonzero(grown)[0], pairs


def without_ears(v):
    """The skull with its ears laid flat, for hats and hair."""
    who, pairs = ears()
    v = v.copy()
    mask = np.zeros(len(v), bool)
    mask[who] = True
    both = np.concatenate((pairs, pairs[:, ::-1]))
    both = both[mask[both[:, 0]]]
    count = np.bincount(both[:, 0], minlength=len(v)).astype(float)
    for _ in range(400):
        total = np.stack([np.bincount(both[:, 0], v[both[:, 1], i], len(v)) for i in range(3)], 1)
        v[who] = total[who] / count[who][:, None]
    return v
