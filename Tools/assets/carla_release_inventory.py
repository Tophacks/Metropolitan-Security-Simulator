# SPDX-License-Identifier: Apache-2.0
"""Read an official CARLA release ZIP central directory using bounded ranges.

No full download, no extraction of engine binaries, no circumvention of
encrypted assets. Inventory tells us whether exact Town12 cooked data can
be isolated without installing UE. Only public release URL is permitted.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import urllib.request
import zipfile

URL = "https://downloads.carlasim.com/Windows/CARLA_1.0.zip"
EXPECTED_XODR = "f98c73781417021cd0e9821bad3fecd69a192b837ade0b9aed12be3cfe69d32e"


class RangeFile(io.RawIOBase):
    def __init__(self, url=URL, budget=64 * 1024 * 1024):
        super().__init__()
        self.url, self.budget, self.received, self.pos = url, budget, 0, 0
        req = urllib.request.Request(url, headers={"Range": "bytes=0-0", "Accept-Encoding": "identity"})
        with urllib.request.urlopen(req, timeout=60) as r:
            match = re.fullmatch(r"bytes 0-0/(\d+)", r.headers.get("Content-Range", ""))
            if r.status != 206 or not match:
                raise RuntimeError("Server did not honor range request; refusing full download")
            self.length = int(match[1])
            self.etag = r.headers.get("ETag")
            if len(r.read(2)) != 1:
                raise RuntimeError("invalid range response")
        self.received = 1

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.pos

    def seek(self, offset, whence=io.SEEK_SET):
        pos = offset + {io.SEEK_SET: 0, io.SEEK_CUR: self.pos, io.SEEK_END: self.length}[whence]
        if pos < 0:
            raise ValueError("negative seek")
        self.pos = pos
        return pos

    def read(self, n=-1):
        n = self.length - self.pos if n < 0 else min(n, self.length - self.pos)
        if n <= 0:
            return b""
        if self.received + n > self.budget:
            raise RuntimeError("Range metadata budget exceeded")
        end = self.pos + n - 1
        headers = {"Range": f"bytes={self.pos}-{end}", "Accept-Encoding": "identity"}
        if self.etag:
            headers["If-Match"] = self.etag
        with urllib.request.urlopen(urllib.request.Request(self.url, headers=headers), timeout=60) as r:
            if r.status != 206 or r.headers.get("Content-Range") != f"bytes {self.pos}-{end}/{self.length}":
                raise RuntimeError("Invalid range response; refusing full download")
            data = r.read(n + 1)
        if len(data) != n:
            raise RuntimeError("Short or oversized range response")
        self.received += n
        self.pos += n
        return data


def inventory(reader):
    with zipfile.ZipFile(reader) as z:
        files = z.infolist()
        relevant = []
        for f in files:
            name = f.filename
            if name.lower().endswith((".pak", ".utoc", ".ucas", ".xodr", ".assetregistry", ".bin")) or "Town12" in name:
                relevant.append({"path": name, "compressed_bytes": f.compress_size, "bytes": f.file_size,
                                 "compression": f.compress_type, "encrypted": bool(f.flag_bits & 1),
                                 "offset": f.header_offset})
        roads = []
        for f in files:
            if f.filename.lower().endswith("/town12.xodr") and not f.flag_bits & 1:
                # Only read if comfortably within the remaining network budget.
                if f.compress_size + 65536 > reader.budget - reader.received:
                    continue
                with z.open(f) as content:
                    sha = hashlib.file_digest(content, "sha256").hexdigest()
                roads.append({"path": f.filename, "sha256": sha, "matches_source": sha == EXPECTED_XODR})
        return {"source": URL, "archive_bytes": reader.length, "entry_count": len(files),
                "candidate_entries": relevant, "town12_road_hashes": roads, "network_bytes": reader.received,
                "cooked_geometry_extracted": False}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    r = inventory(RangeFile())
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(json.dumps(r, indent=2) + "\n")
    print(json.dumps(r, indent=2)[:14000])


if __name__ == "__main__":
    main()
