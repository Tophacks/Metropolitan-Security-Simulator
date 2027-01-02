import hashlib
from pathlib import Path
import tempfile
import unittest

from Tools.assets.town12_stage import stage, relative_mount


class StageTests(unittest.TestCase):
    def test_mount_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as t:
            root = Path(t)
            a, b, c = root/"source", root/"dependencies", root/"Content"
            names = ["Maps/Town12/Town12.umap", "__ExternalActors__/Carla/Maps/Town12/A.uasset"]
            m = {}
            for n in names:
                path = a/n
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"test")
                m[n] = {"size": 4, "sha256": hashlib.sha256(b"test").hexdigest()}
            b.mkdir()
            src = {"integrity_pass": True, "source_commit": "test", "upstream_revision": "test", "verified_manifest": m}
            dep = {"source_commit": "test", "upstream_revision": "test", "acquired": {}, "remaining_candidates": []}
            self.assertEqual(stage(a,src,b,dep,c)["copied_bytes"], 8)
            self.assertEqual((c/"Carla"/names[0]).read_bytes(),b"test")
            self.assertEqual((c/names[1]).read_bytes(),b"test")
            self.assertEqual(stage(a,src,b,dep,c)["copied_bytes"], 0)
            (c/names[1]).write_bytes(b"other")
            with self.assertRaises(ValueError):
                stage(a,src,b,dep,c)
            self.assertEqual((c/names[1]).read_bytes(), b"other")
            with self.assertRaises(ValueError):
                relative_mount("../escape")
