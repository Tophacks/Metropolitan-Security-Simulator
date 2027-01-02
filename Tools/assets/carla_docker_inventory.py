# SPDX-License-Identifier: Apache-2.0
"""Inventory the exact public CARLA 1.0 cooked content layer by streaming it.

This is the official Docker distribution, not a bypass for a protected archive.
No runtime or engine installation; no raw package extraction or redistribution.
The complete public layer is streamed once and checked against its SHA-256.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
from pathlib import Path
import tarfile
import urllib.parse
import urllib.request

LAYER = "sha256:fe7029fbc9e0563489cc94d7db43ac6eb90e53bb86c324eadcd27f51bb483b37"
BYTES = 14_111_004_029
XODR = "f98c73781417021cd0e9821bad3fecd69a192b837ade0b9aed12be3cfe69d32e"


class HashReader(io.RawIOBase):
    def __init__(self, stream, limit):
        self.stream, self.limit, self.count = stream, limit, 0
        self.sha = hashlib.sha256()
        self.last = 0

    def readable(self):
        return True

    def read(self, size=-1):
        if size < 0:
            raise ValueError("unbounded reads refused")
        data = self.stream.read(min(size, self.limit - self.count + 1))
        self.count += len(data)
        if self.count > self.limit:
            raise ValueError("layer exceeded pinned compressed byte size")
        self.sha.update(data)
        if self.count - self.last >= 1_000_000_000:
            print(f"Verified stream progress: {self.count:,}/{self.limit:,} compressed bytes", flush=True)
            self.last = self.count
        return data


def scan(stream):
    entries, road_hashes = [], []
    count = 0
    with tarfile.open(fileobj=stream, mode="r|gz", bufsize=1024 * 1024) as archive:
        for member in archive:
            count += 1
            name = member.name
            if not member.isfile():
                continue
            if name.lower().endswith((".pak", ".utoc", ".ucas", ".xodr", ".assetregistry", ".bin")) or "Town12" in name:
                entries.append({"path": name, "bytes": member.size})
                if name.lower().endswith("/town12.xodr"):
                    with archive.extractfile(member) as f:
                        sha = hashlib.file_digest(f, "sha256").hexdigest()
                    road_hashes.append({"path": name, "sha256": sha, "matches_uploaded_source": sha == XODR})
    return {"files_and_directories": count, "candidate_entries": entries, "town12_road_hashes": road_hashes}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    params = urllib.parse.urlencode({"service": "registry.docker.io", "scope": "repository:carlasim/carla:pull"})
    with urllib.request.urlopen("https://auth.docker.io/token?" + params, timeout=45) as r:
        token = json.load(r)["token"]
    url = "https://registry-1.docker.io/v2/carlasim/carla/blobs/" + LAYER
    req = urllib.request.Request(url, headers={"Accept-Encoding": "identity"})
    req.add_unredirected_header("Authorization", "Bearer " + token)
    # Standard registry redirect to public CDN; urllib follows it. Do not log
    # the credentials or response headers.
    with urllib.request.urlopen(req, timeout=90) as r:
        if int(r.headers.get("Content-Length", BYTES)) != BYTES:
            raise ValueError("unexpected public layer length")
        reader = HashReader(r, BYTES)
        result = scan(reader)
        # tar ends before the compressed stream's final padding. Hash all bytes.
        while reader.read(1024 * 1024):
            pass
        digest = "sha256:" + reader.sha.hexdigest()
        if reader.count != BYTES or digest != LAYER:
            raise ValueError("incomplete or mismatched Docker layer")
    result.update({"layer": LAYER, "compressed_bytes": BYTES, "digest_verified": True,
                   "geometry_extracted": False, "runtime_integrated": False})
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2)[:16000])


if __name__ == "__main__":
    main()
