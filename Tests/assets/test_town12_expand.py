# SPDX-License-Identifier: Apache-2.0
from pathlib import Path
import hashlib
import subprocess
import tempfile
import unittest

from Tools.assets.town12_audit import MAGIC
from Tools.assets.town12_expand import batches, expand


class ExpandTests(unittest.TestCase):
    def test_exact_filters(self):
        self.assertEqual(list(batches(["Static/B.uasset", "Static/A.uasset"])),
                         [["Static/A.uasset", "Static/B.uasset"]])
        with self.assertRaises(ValueError):
            list(batches(["Static/*"]))

    def test_recursive_git_blobs_and_budget(self):
        with tempfile.TemporaryDirectory() as t:
            repo, output, staging = Path(t)/"repo", Path(t)/"result.json", Path(t)/"stage"
            repo.mkdir()
            subprocess.run(["git", "init", "-q", str(repo)], check=True)
            files = {"Static/A.uasset": MAGIC + b"/Game/Carla/Static/B\0",
                     "Static/B.uasset": MAGIC + b"leaf"}
            for name, data in files.items():
                p = repo/name
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(data)
            subprocess.run(["git", "-C", str(repo), "add", "."], check=True)
            subprocess.run(["git", "-C", str(repo), "-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                            "commit", "-qm", "fixture"], check=True)
            rev = subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()
            first = "Static/A.uasset"
            report = {"upstream_revision": rev, "source_commit": "fixture", "integrity_pass": True,
                      "verified_manifest": {},
                      "dependency_survey": {"missing_candidates": [
                          {"path": first, "bytes": len(files[first]),
                           "sha256": hashlib.sha256(files[first]).hexdigest(), "lfs": False}]}}
            stopped = expand(report, repo, staging, 1, 3, output)
            self.assertEqual(stopped["verified_dependency_bytes"], 0)
            self.assertEqual(len(stopped["remaining_candidates"]), 1)
            result = expand(report, repo, staging, 1000, 3, output)
            self.assertEqual(len(result["waves"]), 2)
            self.assertEqual(set(result["acquired"]), set(files))
            self.assertEqual(result["verified_dependency_bytes"], sum(map(len, files.values())))
            self.assertEqual(result["remaining_candidates"], [])
            self.assertFalse(result["editor_dependency_closure"])
            self.assertFalse(result["runtime_ready"])


if __name__ == "__main__":
    unittest.main()
