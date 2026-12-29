import io
import unittest
import zipfile

from Tools.assets.carla_release_inventory import inventory


class RangeInventoryTests(unittest.TestCase):
    def test_inventory_does_not_extract_containers(self):
        b = io.BytesIO()
        with zipfile.ZipFile(b, "w") as z:
            z.writestr("Content/Paks/Town12.utoc", b"test")
            z.writestr("Content/Paks/Town12.ucas", b"data")
            z.writestr("Engine/Binaries/engine.exe", b"not extracted")
            z.writestr("Content/Town12.xodr", b"<OpenDRIVE/>")
        b.length = len(b.getvalue())
        b.received = 0
        b.budget = 65536
        b.seek(0)
        result = inventory(b)
        self.assertEqual(len(result["candidate_entries"]), 3)
        self.assertFalse(result["cooked_geometry_extracted"])
        self.assertEqual(len(result["town12_road_hashes"]), 0)
