# SPDX-License-Identifier: Apache-2.0
"""Synthetic fixtures only. No test pretends to contain CARLA geometry."""
import json
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import numpy as np

from CityAssets import carla
from CityAssets import __main__ as cli


def glb_bytes(doc, binary):
    js = json.dumps(doc).encode()
    js += b" " * (-len(js) % 4)
    binary += b"\0" * (-len(binary) % 4)
    return (struct.pack("<4sII", b"glTF", 2, 28 + len(js) + len(binary))
            + struct.pack("<I4s", len(js), b"JSON") + js
            + struct.pack("<I4s", len(binary), b"BIN\0") + binary)


def fixture_geometry():
    # Simplified synthetic mesh with real binary positions, normals and triangles.
    body = np.array([[-2.5, 0, -1.105], [2.5, 0, 1.105], [0, 2.01, 0]], dtype="<f4")
    wheel = np.array([[-.2, -.3, 0], [.2, -.3, 0], [0, .3, 0]], dtype="<f4")
    normals = np.array([[0, 1, 0]] * 3, dtype="<f4")
    binary = body.tobytes() + wheel.tobytes() + normals.tobytes()
    nodes = [{"mesh": 0, "name": "body"}, {"name": "SOCKET_beacon"}, {"name": "SOCKET_driver"}]
    for name, x, z in zip(carla.WHEELS, (1.5, 1.5, -1.5, -1.5), (-.8, .8, -.8, .8)):
        nodes.extend([{"name": name, "mesh": 1, "translation": [x, .34, z]},
                      {"name": "SOCKET_" + name, "translation": [x, .34, z]}])
    return {
        "asset": {"version": "2.0"}, "buffers": [{"byteLength": len(binary)}],
        "bufferViews": [{"buffer": 0, "byteOffset": x * 36, "byteLength": 36} for x in range(3)],
        "accessors": [{"bufferView": x, "componentType": 5126, "count": 3, "type": "VEC3"} for x in range(3)],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 2}, "material": m} for m in (0, 1)]},
                   {"primitives": [{"attributes": {"POSITION": 1, "NORMAL": 2}, "material": 2}]}],
        "materials": [{"name": "M_glass"}, {"name": "M_beacon_blue"}, {"name": "M_rubber"}],
        "nodes": nodes, "scenes": [{"nodes": list(range(len(nodes)))}], "scene": 0,
    }, binary


class CarlaPackTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source = self.root / "mock_import"
        self.source.mkdir()
        data = glb_bytes(*fixture_geometry())
        for lod in range(3):
            (self.source / f"patrol_car_LOD{lod}.glb").write_bytes(data)
        entry = {"blueprint": carla.TARGETS["patrol_car"], "source_asset": "/Game/Carla/TestFixture",
                 "attribution": "Synthetic test fixture, not CARLA", "changes": "none (test only)",
                 "license_url": "https://creativecommons.org/licenses/by/4.0/", "license_evidence": "test only",
                 "dependencies_reviewed": True, "sha256": [carla.digest(data)] * 3}
        self.manifest = {"format": 1, "source_revision": "a" * 40, "assets": {"patrol_car": entry}}
        self.save_manifest()

    def save_manifest(self):
        (self.source / "manifest.json").write_text(json.dumps(self.manifest), encoding="utf-8")

    def test_no_pack_uses_originals(self):
        self.assertEqual(carla.load_pack(self.root / "absent"), {})

    def test_validate_and_install_all_lods_with_notice(self):
        entry = carla.load_pack(self.source)["patrol_car"]
        self.assertEqual([lod["triangles"] for lod in entry["lods"]], [6] * 3)
        carla.install("patrol_car", entry, self.root / "Exports", self.source)
        dest = self.root / "Exports/vehicle"
        self.assertEqual(json.loads((dest / "patrol_car.source.json").read_text()), entry)
        for i in range(3):
            name = f"patrol_car_LOD{i}.glb"
            self.assertEqual((dest / name).read_bytes(), (self.source / name).read_bytes())

    def test_reject_unapproved_license_or_source(self):
        for field, value in [
            ("blueprint", "vehicle.unrelated"), ("dependencies_reviewed", False),
            ("license_url", "https://www.fab.com/eula"), ("attribution", ""),
            ("source_asset", "/Game/Engine/Car"), ("sha256", ["a" * 64]),
        ]:
            with self.subTest(field=field):
                entry = self.manifest["assets"]["patrol_car"]
                original = entry[field]
                entry[field] = value
                self.save_manifest()
                with self.assertRaises(ValueError):
                    carla.load_pack(self.source)
                entry[field] = original

    def test_reject_tampered_file(self):
        (self.source / "patrol_car_LOD2.glb").write_bytes(b"corrupt")
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
            carla.load_pack(self.source)

    def test_reject_incompatible_geometry(self):
        for fault, reason in [
            ("remote", "embedded"), ("skin", "rigid"), ("missing_wheel", "missing independent mesh"),
            ("beacon", "emergency beacon"), ("offscale", "rotations and scales"),
            ("wrong_pivot", "wheel pivot"), ("missing_normal", "normals required"),
            ("invalid_index", "invalid glTF index"), ("missing_socket", "missing socket"),
        ]:
            with self.subTest(fault=fault):
                doc, binary = fixture_geometry()
                if fault == "remote":
                    doc["images"] = [{"uri": "https://example.com/tex.png"}]
                elif fault == "skin":
                    doc["skins"] = [{}]
                elif fault == "missing_wheel":
                    doc["nodes"][3]["name"] = "rim"
                elif fault == "beacon":
                    doc["materials"][1]["name"] = "red"
                elif fault == "offscale":
                    doc["nodes"][0]["scale"] = [100, 100, 100]
                elif fault == "wrong_pivot":
                    doc["nodes"][3]["translation"][0] = -1.5
                elif fault == "missing_normal":
                    del doc["meshes"][0]["primitives"][0]["attributes"]["NORMAL"]
                elif fault == "invalid_index":
                    doc["meshes"][0]["primitives"][0]["attributes"]["POSITION"] = -1
                elif fault == "missing_socket":
                    doc["nodes"][1]["name"] = "unused"
                data = glb_bytes(doc, binary)
                (self.source / "patrol_car_LOD0.glb").write_bytes(data)
                self.manifest["assets"]["patrol_car"]["sha256"][0] = carla.digest(data)
                self.save_manifest()
                with self.assertRaisesRegex(ValueError, reason):
                    carla.load_pack(self.source)

    def test_build_dispatches_to_importer(self):
        imported = carla.load_pack(self.source)
        real_install = carla.install
        def install(asset, entry, exports):
            real_install(asset, entry, exports, self.source)
        with patch.object(cli, "EXPORTS", self.root / "Exports"), patch.object(carla, "install", install):
            self.assertEqual(cli.build("patrol_car", imported), "patrol_car")
        self.assertTrue((self.root / "Exports/vehicle/patrol_car.source.json").exists())

    def test_no_imported_override_for_other_assets(self):
        from CityAssets.registry import specifications
        self.assertTrue(all(specifications()[i]["category"] == "vehicle" for i in carla.TARGETS))
        self.assertNotIn("response_officer", carla.TARGETS)
        self.assertNotIn("armoured_response", carla.TARGETS)


if __name__ == "__main__":
    unittest.main()
