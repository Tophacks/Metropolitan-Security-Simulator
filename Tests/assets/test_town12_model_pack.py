import json
from pathlib import Path
import struct
import tempfile
import unittest

from Tools.assets.model_pack import inspect_glb, check_models


def triangle(path, external=False):
    doc = {"asset": {"version": "2.0"}, "buffers": [{"byteLength": 36}], "bufferViews": [
        {"buffer": 0, "byteLength": 36}], "accessors": [
        {"bufferView": 0, "componentType": 5126, "type": "VEC3", "count": 3}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
        "nodes": [{"mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0}
    if external:
        doc["images"] = [{"uri": "missing.png"}]
    payload = json.dumps(doc).encode()
    payload += b" " * (-len(payload) % 4)
    binary = struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 1, 0)
    path.write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(payload) + len(binary)) +
                     struct.pack("<I4s", len(payload), b"JSON") + payload +
                     struct.pack("<I4s", len(binary), b"BIN\0") + binary)


class ModelTests(unittest.TestCase):
    def test_geometry_and_completeness(self):
        with tempfile.TemporaryDirectory() as t:
            root = Path(t)
            (root / "building").mkdir()
            path = root / "building/test_LOD0.glb"
            triangle(path)
            self.assertEqual(inspect_glb(path)["triangles"], 1)
            registry = [{"id": "test", "category": "building", "lods": [{}, {}]}]
            self.assertFalse(check_models(registry, root)["passed"])
            triangle(root / "building/test_LOD1.glb")
            self.assertTrue(check_models(registry, root)["passed"])
            triangle(path, external=True)
            self.assertFalse(check_models(registry, root)["passed"])
