# SPDX-License-Identifier: Apache-2.0
"""Where issued equipment sits on a dressed person. Every position is measured on the clothes, so it fits each body and garment."""
from __future__ import annotations

import math

import numpy as np

from ..core.field import cast
from ..core.skeleton import grounded, palm
from ..generators.reference import torso_at
from .wardrobe import TOPS

REFERENCE = dict(h=1.75, girth=1.0, sh=1.0, hip=1.0, belly=0.0)
SKULL = 0.132 * REFERENCE["h"]  # height of the head that helmets are shaped on


def mounts(fit):
    """name -> (bone, position, axes, scale). Items have X forward and Z up; the axes turn them into the place where they are worn or held."""
    bd, sk, hd = fit.bd, fit.sk, fit.hd
    h, k = bd.h, bd.k
    same = np.eye(3)
    turned = np.diag((-1.0, -1.0, 1.0))
    down = np.array([(0, 0, 1), (0, 1, 0), (-1, 0, 0)], float)  # X points to the ground, Z to the front
    c, s = math.cos(math.radians(32)), math.sin(math.radians(32))
    slung = np.c_[(0, s, -c), (-1, 0, 0), (0, c, s)]  # flat against the body, pointing down to the left
    size = (k, k, k)
    hips = fit.wear if TOPS[fit.kind]["lo"] < 0.55 else fit.hips  # a long top covers the belt line
    around = lambda deg, out, f=0.578: tuple(fit.ray(hips, deg, f) + out * np.array((math.cos(math.radians(deg)), math.sin(math.radians(deg)), 0)))
    front, back = (lambda f: float(fit.ray(fit.wear, 0, f)[0])), (lambda f: -float(fit.ray(fit.wear, 180, f)[0]))
    cf, cb = front(0.72), back(0.72)
    cw = float(fit.ray(bd.trunk, 90, 0.72)[1]) + TOPS[fit.kind]["ease"] * k  # past the arm
    rw, rf, rb = torso_at(REFERENCE, 0.72)
    chest = ((cf + cb) / (rf + rb + 0.020), cw / (rw + 0.010), k)
    out = {
        "hip_r": ("pelvis", around(-92, 0.040), down, size), "hip_l": ("pelvis", around(92, 0.045), down, size),
        "belt_l": ("pelvis", around(118, 0.045), down, size), "belt_l2": ("pelvis", around(70, 0.045), down, size),
        "belt_r": ("pelvis", around(-66, 0.045), same, size), "belt_back": ("pelvis", around(180, 0.030), same, size),
        "back_low": ("spine_01", (-back(0.675) - 0.105, 0, 0.675 * h), turned, size),
        "chest": ("spine_02", ((cf - cb) / 2 - (rf - rb) / 2 * chest[0], 0, 0.72 * h), same, chest),
        "chest_front": ("spine_02", (cf + 0.085, -0.05 * k, 0.70 * h), slung, size),
        "back": ("spine_02", (-cb - 0.075, -0.06 * k, 0.765 * h), slung, size),
        "pack": ("spine_02", (-cb - 0.125, 0, 0.815 * h), turned, size), "back_flat": ("spine_02", (-cb + 0.040, 0, 0.76 * h), turned, size),
        "sternum": ("spine_03", (front(0.752) + 0.040, 0, 0.752 * h), same, size),
        "shoulder_l": ("spine_03", (float(fit.ray(fit.wear, 45, 0.768)[0]) + 0.040, 0.105 * k, 0.768 * h), same, size),
        "chest_r": ("spine_02", (front(0.668) + 0.075, 0, 0.668 * h), down, size),
        "ground": ("root", (0.7, 0.8, 0), same, (1, 1, 1)),
    }
    # Helmets, goggles and respirators: the reference skull is 0.70 of its height wide and 0.83 deep, two thirds of the way up.
    level = np.array([(0.0, 0.0, 0.150)] * 3)
    ahead, behind, side = cast(hd.field, level, np.array([(1.0, 0, 0), (-1.0, 0, 0), (0, 1.0, 0)]), 0.15, samples=30) * hd.scale
    tall = float(hd.scale * 0.2275)
    deep = float(ahead + behind) / (0.840 * SKULL)
    out["head"] = ("head", tuple(hd.world((0, 0, 0.1138)) + ((ahead - behind) / 2 + 0.035 * SKULL * deep, 0, 0)), same, (deep, (float(side) + 0.008 * hd.scale) / (0.350 * SKULL), tall / SKULL))
    for side in "rl":
        at, frame = palm(sk, side)
        out[f"hand_{side}"] = (f"hand_{side}", at, frame, size)
        out[f"grip_{side}"] = (f"hand_{side}", at, np.c_[(1, 0, 0), np.cross(-frame[:, 0], (1, 0, 0)), -frame[:, 0]], size)
        # The shield stands upright while its bearer holds the shield stance.
        a, e = np.array(sk.head[f"lowerarm_{side}"]), np.array(sk.head[f"hand_{side}"])
        out[f"forearm_{side}"] = (f"lowerarm_{side}", a + (e - a) * 0.6, sk.matrices(grounded(sk, "shield", 0.0))[f"lowerarm_{side}"][:3, :3].T, size)
    return out
