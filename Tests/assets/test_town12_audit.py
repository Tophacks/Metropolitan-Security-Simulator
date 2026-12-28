# SPDX-License-Identifier: Apache-2.0
from pathlib import Path
import hashlib
import subprocess
import tempfile
import unittest

from Tools.assets.town12_audit import ROOTS, MAGIC, audit, package_names, road_audit


class Town12AuditTests(unittest.TestCase):
    def test_ascii_and_wide(self):
        names = package_names(b"/Game/Carla/Static/Building.Mesh\0" +
                              "/Game/Carla/Textures/Wall".encode("utf-16le") + b"\0\0")
        self.assertEqual(names, {"/Game/Carla/Static/Building", "/Game/Carla/Textures/Wall"})

    def test_git_metadata_and_literal_dependency(self):
        with tempfile.TemporaryDirectory() as temp:
            repo, source = Path(temp) / "upstream", Path(temp) / "source"
            repo.mkdir()
            subprocess.run(["git", "init", "-q", str(repo)], check=True)
            files = {
                ROOTS[0] + "/Town12.umap": MAGIC + b"/Game/Carla/Static/Building\0"
                + b"/Game/__ExternalActors__/Carla/Maps/Town12/Town12/A\0",
                ROOTS[1] + "/A.uasset": MAGIC + b"actor",
                ROOTS[2] + "/B.uasset": MAGIC + b"object",
                "Static/Building.uasset": MAGIC + b"mesh",
                "Static/Building.ubulk": b"bulk",
            }
            for path, data in files.items():
                p = repo / path
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text("version https://git-lfs.github.com/spec/v1\n"
                             f"oid sha256:{hashlib.sha256(data).hexdigest()}\nsize {len(data)}\n")
                if path.startswith(ROOTS):
                    out = source / path
                    out.parent.mkdir(parents=True, exist_ok=True)
                    out.write_bytes(data)
            subprocess.run(["git", "-C", str(repo), "add", "."], check=True)
            subprocess.run(["git", "-C", str(repo), "-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                            "commit", "-qm", "fixture"], check=True)
            revision = subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()
            result = audit(source, repo, revision, "test")
            self.assertTrue(result["integrity_pass"])
            self.assertFalse(result["dependency_closure"])
            self.assertEqual(result["dependency_survey"]["resolved_literal_packages"], 2)
            self.assertEqual({x["path"] for x in result["dependency_survey"]["missing_candidates"]},
                             {"Static/Building.uasset", "Static/Building.ubulk"})
            self.assertEqual(result["dependency_survey"]["missing_candidate_bytes"], 12)
            p = source / (ROOTS[0] + "/Town12.umap")
            p.write_bytes(b"corrupted")
            bad = audit(source, repo, revision, "test")
            self.assertFalse(bad["integrity_pass"])
            self.assertEqual(len(bad["discrepancies"]), 1)

    def test_road_references(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "map.xodr"
            data = """<OpenDRIVE><header revMajor="1" revMinor="4"/>
            <road id="1" junction="-1" length="10"><link><successor elementId="2" elementType="junction"/></link>
            <planView><geometry x="1" y="2"><line/></geometry></planView>
            <lanes><laneSection><right><lane type="driving"/></right></laneSection></lanes></road>
            <junction id="2"><connection incomingRoad="1" connectingRoad="1"/></junction></OpenDRIVE>"""
            path.write_text(data)
            result = road_audit(path)
            self.assertTrue(result["topology_reference_check"])
            self.assertEqual(result["geometry_origin_bounds_m"], [1, 2, 1, 2])
            path.write_text(data.replace('connectingRoad="1"', 'connectingRoad="99"'))
            self.assertFalse(road_audit(path)["topology_reference_check"])


if __name__ == "__main__":
    unittest.main()
