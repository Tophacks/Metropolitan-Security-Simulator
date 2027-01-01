#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Packs scanned surfaces into the two small pictures that the viewer uses.

    python3 Tools/surfaces/pack.py <checkout of Frontline>

`surfaces.png` holds the finishes of vehicles, one square below the other: red and green are the normal (OpenGL), blue is how the roughness varies,
or how far rust has come. `ground.jpg` holds the ground close to the camera in colour. Every source is CC0 1.0 and is checked against its SHA-256
before it is used; THIRD_PARTY_NOTICES.md names them. That one data picture serves all vehicles, with corrosion taken from a surface's missing
metalness, follows Frontline's vehicle surface library (MIT); this script was written for Metropolitan.
"""
import hashlib
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

SIZE, OUT = 256, Path(__file__).resolve().parents[2] / "Tools/command_centre/static/surfaces"
COMMIT = "c75463b970bfa0bd80838715ea5080b1567bb784"
VEHICLE = ["Metal027", "Rubber004", "Fabric036", "Metal009", "DiamondPlate009", "Metal053B"]  # coating, rubber, fabric, metal, tread plate, rust
SHA = {}


def picture(path, mode="RGB", size=SIZE):
    SHA[path.name] = hashlib.sha256(path.read_bytes()).hexdigest()
    return np.asarray(Image.open(path).convert(mode).resize((size, size), Image.LANCZOS), float) / 255


def main(upstream):
    source = upstream / "assets/vehicles/sources"
    known = {f["file"].split("/")[-1]: f["sha256"] for a in json.loads((source / "sources.json").read_text())["assets"] if a["license"] == "CC0-1.0" for f in a["files"]}
    rows = []
    for name in VEHICLE:
        normal, rough = (picture(source / name / f"{name}_1K-JPG_{k}.jpg", m) for k, m in (("NormalGL", "RGB"), ("Roughness", "L")))
        if name == "Metal053B":
            third = 1 - picture(source / name / f"{name}_1K-JPG_Metalness.jpg", "L")
        else:
            third = np.clip(0.5 + (rough - rough.mean()) * min(4.0, 0.16 / max(1e-3, rough.std())), 0, 1)
        rows.append(np.dstack([normal[..., 0] - normal[..., 0].mean() + 0.5, normal[..., 1] - normal[..., 1].mean() + 0.5, third]))
    wrong = [f for f, h in SHA.items() if known.get(f) != h]
    if wrong:
        sys.exit(f"not the recorded CC0 files: {wrong}")
    OUT.mkdir(exist_ok=True)
    Image.fromarray((np.clip(np.vstack(rows), 0, 1) * 255 + 0.5).astype(np.uint8)).save(OUT / "surfaces.png", optimize=True)
    (OUT / "sources.json").write_text(json.dumps({"about": "Made by Tools/surfaces/pack.py. All sources: CC0 1.0, Lennart Demes / ambientCG, by way of github.com/Dynasty9/Frontline", "commit": COMMIT, "layers": VEHICLE, "sha256": SHA}, indent=1) + "\n")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
