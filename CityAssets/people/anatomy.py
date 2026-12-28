# SPDX-License-Identifier: Apache-2.0
"""The body under the clothes: proportions, soft tissue and skin weights.

Lengths follow the stature fractions published by Drillis and Contini (1966). Girth comes from body composition: fat is placed where people
carry it, and lean tissue is then scaled until the volume of the whole body matches the requested weight.
"""
from __future__ import annotations

import math
from functools import lru_cache

import numpy as np

from ..core.field import Tube, cast, cone, ellipsoid, smin, smooth
from ..core.skeleton import REST_ARM, Skeleton

DENSITY = 1000.0  # kg per cubic metre, lungs partly filled
DEFAULTS = {"height": 1.75, "weight": 74.0, "age": 35, "fat": 0.20, "frame": 0.8, "shoulders": 1.0, "hips": 1.0}

#: height fraction, half width, front depth, back depth at 1.75 m for an average adult frame
TORSO = [
    (0.455, 0.120, 0.070, 0.080), (0.485, 0.158, 0.090, 0.098), (0.520, 0.170, 0.100, 0.106), (0.555, 0.164, 0.104, 0.098), (0.590, 0.149, 0.103, 0.084), (0.625, 0.141, 0.103, 0.080),
    (0.665, 0.147, 0.109, 0.090), (0.705, 0.156, 0.112, 0.104), (0.745, 0.163, 0.106, 0.112), (0.780, 0.160, 0.090, 0.110), (0.805, 0.140, 0.071, 0.100), (0.825, 0.098, 0.057, 0.074), (0.840, 0.066, 0.050, 0.062), (0.86, 0.054, 0.050, 0.056),
]
#: fraction of the segment, front, back, outer and inner radius
UPPER_ARM = [(-0.05, .036, .040, .026, .040), (0.10, .043, .047, .038, .044), (0.30, .046, .049, .042, .042), (0.55, .047, .044, .040, .040), (0.80, .040, .038, .038, .037), (1.0, .039, .038, .036, .035)]
FOREARM = [(0.0, .040, .038, .036, .035), (0.12, .045, .040, .036, .035), (0.28, .045, .040, .035, .034), (0.55, .036, .034, .029, .028), (0.82, .029, .028, .021, .021), (1.0, .029, .027, .020, .020)]
THIGH = [(-0.05, .080, .086, .080, .074), (0.10, .086, .088, .080, .078), (0.35, .083, .079, .070, .072), (0.65, .069, .064, .058, .059), (0.88, .058, .053, .053, .055), (1.0, .056, .051, .053, .054)]
CALF = [(0.0, .055, .050, .052, .053), (0.10, .049, .056, .051, .052), (0.28, .043, .069, .053, .053), (0.45, .040, .064, .048, .046), (0.70, .036, .045, .036, .036), (0.88, .034, .036, .031, .032), (1.0, .036, .040, .032, .034)]


class Body:
    def __init__(self, params):
        self.p = {**DEFAULTS, **params}
        self.h = self.p["height"]
        self.k = self.h / 1.75
        frame = self.p["frame"]
        # Broader shoulders and a narrower pelvis toward frame 1.
        self.sh = self.p["shoulders"] * (0.915 + 0.105 * frame)
        self.hip = self.p["hips"] * (1.085 - 0.095 * frame)
        self.skeleton = Skeleton.human(self.h, self.sh, self.hip)
        self.fat = self.p["fat"]
        self.old = float(smooth(35, 80, self.p["age"]))
        self.lean = self._solve()
        self._shape(self.lean)
        self.skeleton.clearance = self._clearance()

    # --- form -------------------------------------------------------------------------------------------------------------------------
    def _shape(self, lean):
        k, frame, sk = self.k, self.p["frame"], self.skeleton
        extra = self.fat - (0.27 - 0.10 * frame)  # beyond an ordinary amount for this frame
        soft = np.clip(extra, -0.12, 0.35)
        # Soft tissue gathers at the belly toward frame 1 and at hips and thighs toward frame 0.
        belly, seat, limb = (0.12 + 0.10 * frame) * soft, (0.17 - 0.09 * frame) * soft, (0.055 - 0.02 * frame) * soft
        g = lean * k

        def torso(row):
            f, w, a, b = row
            wide = np.interp(f, [0.47, 0.56, 0.63, 0.72, 0.80, 0.86], [self.hip, self.hip, 0.93 + 0.07 * frame, self.sh, self.sh, 0.92 + 0.08 * frame])
            mid, low = math.exp(-(((f - 0.61) / 0.065) ** 2)), math.exp(-(((f - 0.52) / 0.05) ** 2))
            chest = math.exp(-(((f - 0.72) / 0.05) ** 2))
            waist = 1 - 0.055 * (1 - frame) * math.exp(-(((f - 0.625) / 0.03) ** 2))
            top = smooth(0.80, 0.86, f)
            gg = g * (1 - top) + top * k * lean ** 0.5
            return (f, w * wide * waist * gg + k * (0.75 * belly * mid + 0.8 * seat * low + 0.3 * belly * chest), a * gg + k * (1.3 * belly * mid + 0.3 * seat * low + 0.45 * belly * chest), b * gg + k * (0.35 * belly * mid + 0.7 * seat * low + 0.25 * belly * chest), 0)

        rows = [torso(r) for r in TORSO]
        # The neck leans forward, and the upper back rounds with age.
        self.torso = Tube((0, 0, 0), (0, 0, self.h), [(f, a, b, w, w) for f, w, a, b, _ in rows])
        limbs = lambda table, s: [(t, *(r * g * s + limb * k for r in rr)) for t, *rr in table]
        arm_scale = 0.88 + 0.13 * frame - 0.06 * self.old
        self.arm_upper = Tube(sk.head["upperarm_l"], sk.tail["upperarm_l"], limbs(UPPER_ARM, arm_scale))
        self.arm_lower = Tube(sk.head["lowerarm_l"], sk.tail["lowerarm_l"], [(t, *(r * k * (lean ** 0.7) * (0.90 + 0.11 * frame) + limb * k * max(0, 1 - t) for r in rr)) for t, *rr in FOREARM])
        leg_scale = 1.01 - 0.02 * frame - 0.04 * self.old
        self.thigh = Tube(sk.head["thigh_l"], sk.tail["thigh_l"], [(t, *(r * g * leg_scale + (limb + 0.4 * seat * (1 - max(0, t))) * k for r in rr)) for t, *rr in THIGH])
        self.calf = Tube(sk.head["calf_l"], sk.tail["calf_l"], [(t, *(r * k * (lean ** 0.7) * leg_scale + limb * k * (1 - t) for r in rr)) for t, *rr in CALF])
        s = np.array(sk.head["upperarm_l"])
        d = np.array(sk.tail["upperarm_l"]) - s
        self.solids = [
            (lambda p: cone(p, s + d * 0.10, s + d * 0.42, 0.045 * g * arm_scale, 0.039 * g * arm_scale), 0.03),                                     # deltoid
            (lambda p: cone(p, (-0.022 * k, 0.028 * k, 0.852 * self.h), (-0.020 * k, s[1] * 0.92, 0.804 * self.h), 0.032 * g, 0.031 * g), 0.05),      # trapezius
            (lambda p: ellipsoid(p, (0.066 * k, 0.075 * k * self.sh, 0.735 * self.h), np.array((0.046, 0.080, 0.056)) * g), 0.05),                 # pectoral
            (lambda p: ellipsoid(p, (-0.054 * k, 0.108 * k * self.sh, 0.715 * self.h), np.array((0.058, 0.052, 0.130)) * g), 0.06),                # latissimus
            (lambda p: ellipsoid(p, (-0.056 * k, 0.074 * k * self.hip, 0.512 * self.h), np.array((0.074, 0.080, 0.086)) * g + seat * k), 0.05),    # gluteus
        ]
        bust = max(0.0, 0.62 - frame) / 0.62
        if bust > 0:
            r = np.array((0.052, 0.058, 0.058)) * k * bust ** 0.35 * (1 + 0.8 * max(0, extra))
            self.solids.append((lambda p: ellipsoid(p, (0.082 * k, 0.072 * k, (0.716 - 0.010 * self.old) * self.h), r), 0.035))

    def trunk(self, p):
        """Torso, neck and shoulder girdle, without the free limbs."""
        q = np.stack((p[:, 0], np.abs(p[:, 1]), p[:, 2]), 1)
        d = self.torso(q)
        for solid, blend in self.solids[1:]:
            d = smin(d, solid(q), blend * self.k)
        return d

    def arm(self, p):
        q = np.stack((p[:, 0], np.abs(p[:, 1]), p[:, 2]), 1)
        d = smin(self.arm_upper(q), self.arm_lower(q), 0.006 * self.k)
        return smin(d, self.solids[0][0](q), 0.025 * self.k)

    def leg(self, p):
        fill = 0.030 * self.k * np.exp(-(((p[:, 2] / self.h - 0.470) / 0.026) ** 2))  # the thighs merge where they meet
        q = np.stack((p[:, 0], np.sqrt(p[:, 1] ** 2 + fill ** 2), p[:, 2]), 1)
        return smin(self.thigh(q), self.calf(q), 0.006 * self.k)

    def everything(self, p):
        return smin(smin(self.trunk(p), self.arm(p), 0.035 * self.k), self.leg(p), 0.030 * self.k)

    # --- weight -----------------------------------------------------------------------------------------------------------------------
    def volume(self):
        """Cubic metres, integrated on a lattice; head, hands and feet use typical shares of body volume."""
        s = 0.018 * self.k
        x, y, z = np.arange(-0.24, 0.30, s), np.arange(s / 2, 0.80 * self.k, s), np.arange(0.045 * self.h, 0.868 * self.h, s)
        p = np.stack(np.meshgrid(x, y, z, indexing="ij"), -1).reshape(-1, 3)
        reach = np.abs(p[:, 1]) < 0.30 * self.k
        p = p[reach | (p[:, 2] > 0.45 * self.h)]
        inside = np.clip(0.5 - self.everything(p) / s, 0, 1).sum() * s ** 3 * 2
        return float(inside) + (0.0046 + 2 * 0.00042 + 2 * 0.00095) * self.k ** 2.6

    def _solve(self):
        target = self.p["weight"] / DENSITY
        lo, hi = 0.70, 1.45
        for _ in range(11):
            mid = (lo + hi) / 2
            self._shape(mid)
            if self.volume() < target:
                lo = mid
            else:
                hi = mid
        return (lo + hi) / 2

    def _clearance(self):
        """Degrees by which the arms must hang further out so that the hands pass the hips."""
        z = np.linspace(0.45, 0.56, 8) * self.h
        o, d = np.stack((0 * z, 0 * z, z), 1), np.broadcast_to((0.0, 1.0, 0.0), (len(z), 3))
        wide = max(cast(self.trunk, o, d, 0.40).max(), cast(lambda p: self.leg(np.maximum(p, (-9, 0.01, -9))), o + d * 0.09 * self.k, d, 0.30).max() + 0.09 * self.k)
        a, b = np.array(self.skeleton.head["upperarm_l"]), np.array(self.skeleton.tail["hand_l"])
        reach = float(np.linalg.norm(b - a))
        need = math.degrees(math.asin(np.clip((wide + 0.052 * self.k - a[1]) / reach, -0.5, 0.5)))
        return float(np.clip(need - (90 - 52 - REST_ARM), 0, 16))

    @property
    def mass(self):
        return self.volume() * DENSITY

    # --- skinning ---------------------------------------------------------------------------------------------------------------------
    def weights(self, p, region=None):
        """Bone weights from position alone, so that layers of clothing at the same place always move together.

        `region` is 'arm', 'leg', 'trousers' or None for the trunk. Returns one tuple of (bone, weight) per point, four influences at most.
        """
        p = np.asarray(p, float)
        n, h, k, sk = len(p), self.h, self.k, self.skeleton
        out = {}
        f = p[:, 2] / h
        spine = [("pelvis", 0.548), ("spine_01", 0.605), ("spine_02", 0.668), ("spine_03", 0.742), ("neck_01", 0.846), ("head", 0.885)]
        prev = np.ones(n)
        for (a, fa), (b, fb) in zip(spine, spine[1:]):
            t = smooth(fa, fb, f)
            out[a] = prev - t if a == "pelvis" else out[a] - t
            out[b] = t.copy()
        for side, sign in (("l", 1.0), ("r", -1.0)):
            on = p[:, 1] * sign > 0
            s, e, w = (np.array(sk.head[f"{b}_{side}"]) for b in ("upperarm", "lowerarm", "hand"))
            u = (e - s) / np.linalg.norm(e - s)
            q = p - s
            along = q @ u
            off = np.sqrt(np.maximum((q ** 2).sum(1) - along ** 2, 0))
            free = smooth(-0.030 * k, 0.105 * k, along)
            if region != "arm":
                free = free * smooth(0.135 * k, 0.070 * k, off) * on
            free = np.where(on, free, 0.0)
            girdle = np.where(on, smooth(0.045 * k, 0.150 * k, p[:, 1] * sign) * smooth(0.70, 0.80, f) * 0.7, 0) * (1 - free)
            if region == "arm":
                girdle = np.where(on, np.maximum(girdle, (1 - free) * smooth(-0.10 * k, 0.0, along) * 0.8), 0)
            v = (w - e) / np.linalg.norm(w - e)
            bend = smooth(-0.045 * k, 0.045 * k, ((p - e) @ (u + v)) / np.linalg.norm(u + v)) if region == "arm" else 0.0
            turn = smooth(-0.022 * k, 0.022 * k, (p - w) @ v) if region == "arm" else 0.0
            for name in list(out):
                if not name.startswith(("clavicle", "upperarm", "lowerarm", "hand")):
                    out[name] = out[name] * (1 - free - girdle)
            out[f"clavicle_{side}"], out[f"upperarm_{side}"] = girdle, free * (1 - bend)
            out[f"lowerarm_{side}"], out[f"hand_{side}"] = free * bend * (1 - turn), free * bend * turn
        if region != "arm":
            hipz, kneez, anklez = (sk.head[f"{b}_l"][2] for b in ("thigh", "calf", "foot"))
            down = smooth(hipz + 0.035 * k, hipz - 0.110 * k, p[:, 2] + 0.25 * np.maximum(0, -p[:, 0]))
            if region is None:
                down = down * 0.8
            soft = 0.045 * k if region is None else 0.0002 * k + 0.036 * k * smooth(0.450, 0.50, f)  # below the seat a point belongs to one leg only
            left = smooth(-soft, soft, p[:, 1]) if region != "leg" else (p[:, 1] > 0).astype(float)
            knee = smooth(kneez + 0.055 * k, kneez - 0.055 * k, p[:, 2])
            ankle = smooth(anklez + 0.030 * k, anklez - 0.030 * k, p[:, 2]) if region else 0.0
            for name in list(out):
                out[name] = out[name] * (1 - down)
            for side, share in (("l", left), ("r", 1 - left)):
                out[f"thigh_{side}"], out[f"calf_{side}"], out[f"foot_{side}"] = down * share * (1 - knee), down * share * knee * (1 - ankle), down * share * knee * ankle
        return pack(out, n)


def pack(table, n):
    """Keep the four strongest influences per point and normalise them."""
    names = list(table)
    w = np.stack([np.broadcast_to(table[b], n) for b in names], 1)
    # Equal shares keep the order of the table; without rounding, the last digit would decide, and that depends on the processor.
    order = np.argsort(-np.round(w, 9), axis=1, kind="stable")[:, :4]
    top = np.take_along_axis(w, order, 1)
    top = np.where(top < 0.004, 0, top)
    top = top / top.sum(1, keepdims=True)
    return [tuple((names[i], float(x)) for i, x in zip(o, t) if x > 0) for o, t in zip(order.tolist(), top.tolist())]


@lru_cache(maxsize=64)
def _cached(key):
    return Body(dict(key))


def body(params):
    return _cached(tuple(sorted({**DEFAULTS, **params}.items())))
