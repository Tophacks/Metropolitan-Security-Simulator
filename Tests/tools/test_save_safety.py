# SPDX-License-Identifier: Apache-2.0
"""Failures in the desktop save path must never destroy an existing city."""
import concurrent.futures
import http.client
import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tools/command_centre"))
import server as centre  # noqa: E402


def world(now=0):
    return json.dumps({"save_version": 10, "scenario": {"name": "test"}, "now": now,
                       "events": [], "vehicles": [], "people": []}, separators=(",", ":")) + "\n"


class SaveSafety(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.file = self.folder / "checkpoint.save.json"
        self.original = world(42).encode("utf-8")
        self.file.write_bytes(self.original)

    def save_via_handler(self, raw, name="checkpoint"):
        handler = object.__new__(centre.Handler)
        handler.city = type("FakeCity", (), {"operations": False, "ask": lambda *args, **kwargs: raw})()
        with patch.object(centre.Handler, "saves", self.folder):
            return handler.act("/api/save", {"name": name})

    def test_incomplete_core_reply_does_not_touch_existing_save(self):
        for raw in ("", "{", '{"error":"the simulation has stopped"}\n', "null\n",
                    world()[:-1], '{"save_version":10}\n'):
            with self.subTest(raw=raw):
                self.assertIn("error", self.save_via_handler(raw))
                self.assertEqual(self.file.read_bytes(), self.original)
                self.assertEqual(list(self.folder.glob("*.partial")), [])

    def test_bad_reply_does_not_create_a_new_save(self):
        self.assertIn("error", self.save_via_handler("", "new"))
        self.assertFalse((self.folder / "new.save.json").exists())

    def test_complete_reply_replaces_save_without_reserializing(self):
        raw = world(81)
        self.assertEqual(self.save_via_handler(raw), {"ok": True})
        self.assertEqual(self.file.read_bytes(), raw.encode("utf-8"))
        self.assertEqual(list(self.folder.glob("*.partial")), [])

    def test_failed_replace_leaves_prior_save_and_reports_failure(self):
        with patch.object(Path, "replace", side_effect=PermissionError("locked")):
            self.assertIn("error", self.save_via_handler(world(81)))
        self.assertEqual(self.file.read_bytes(), self.original)
        self.assertEqual(list(self.folder.glob("*.partial")), [])

    def test_concurrent_saves_use_distinct_temporary_files(self):
        replies = [world(i) for i in range(8)]
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            results = list(pool.map(lambda raw: centre.store_save(self.file, raw), replies))
        self.assertIn(self.file.read_bytes(), [raw.encode("utf-8") for raw in replies])
        # A Windows file lock may legitimately reject an individual replace.
        # It must be reported as a failure, not corrupt a successful save.
        self.assertIn({"ok": True}, results)
        self.assertTrue(all(x == {"ok": True} or "error" in x for x in results))
        self.assertEqual(list(self.folder.glob("*.partial")), [])

    def test_invalid_http_lengths_return_json_error(self):
        server = centre.ThreadingHTTPServer(("127.0.0.1", 0), centre.Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            for length in ("not-a-number", "-1", "65537"):
                with self.subTest(length=length):
                    con = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=5)
                    try:
                        con.request("POST", "/api/save", headers={"Content-Type": "application/json",
                                                                  "Content-Length": length})
                        response = con.getresponse()
                        self.assertEqual(response.status, 400)
                        self.assertIn("error", json.loads(response.read()))
                    finally:
                        con.close()
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=5)


if __name__ == "__main__":
    unittest.main()
