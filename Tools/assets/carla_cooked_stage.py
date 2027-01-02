# SPDX-License-Identifier: Apache-2.0
"""Stage only pinned official CARLA cooked containers for local diagnostic use.

The raw containers are temporary CI files, never uploaded or checked in. The
whole compressed stream is hashed before publishing the stage. Encrypted
containers are not opened by this tool and no access controls are bypassed.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import tarfile
import tempfile
import urllib.parse
import urllib.request

from carla_docker_inventory import BYTES, LAYER, HashReader

PREFIX = "workspace/CarlaUnreal/Content/Paks/"
EXPECTED = {
    "global.ucas": 3_327_552,
    "global.utoc": 806,
    "pakchunk0-Linux.pak": 233_360_882,
    "pakchunk0-Linux.ucas": 13_185_251_088,
    "pakchunk0-Linux.utoc": 7_055_705,
}


def stage(stream, out: Path, expected=EXPECTED):
    """Select exact regular archive members; no generic extractall or link handling."""
    found = {}
    with tarfile.open(fileobj=stream, mode="r|gz", bufsize=1024 * 1024) as archive:
        for member in archive:
            if not member.name.startswith(PREFIX):
                continue
            name = member.name[len(PREFIX):]
            if name not in expected:
                continue
            if not member.isfile() or member.size != expected[name] or name in found:
                raise ValueError(f"unexpected container member: {name}")
            sha = hashlib.sha256()
            count = 0
            with archive.extractfile(member) as source, (out / name).open("xb") as target:
                while chunk := source.read(1024 * 1024):
                    target.write(chunk)
                    sha.update(chunk)
                    count += len(chunk)
            if count != member.size:
                raise ValueError(f"truncated container: {name}")
            found[name] = {"bytes": count, "sha256": sha.hexdigest()}
            print(f"Staged {name}: {count:,} bytes", flush=True)
    if set(found) != set(expected):
        raise ValueError(f"missing containers: {sorted(set(expected) - set(found))}")
    return found


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", required=True, type=Path)
    p.add_argument("--report", required=True, type=Path)
    a = p.parse_args()
    a.output.parent.mkdir(parents=True, exist_ok=True)
    if a.output.exists():
        raise ValueError("output directory must not exist")
    need = sum(EXPECTED.values()) + 1_000_000_000
    free = shutil.disk_usage(a.output.parent).free
    if free < need:
        raise ValueError(f"insufficient free space: {free:,}; need {need:,}")
    q = urllib.parse.urlencode({"service":"registry.docker.io", "scope":"repository:carlasim/carla:pull"})
    with urllib.request.urlopen("https://auth.docker.io/token?"+q, timeout=45) as response:
        token = json.load(response)["token"]
    req = urllib.request.Request("https://registry-1.docker.io/v2/carlasim/carla/blobs/"+LAYER,
                                 headers={"Accept-Encoding":"identity"})
    req.add_unredirected_header("Authorization", "Bearer "+token)
    with tempfile.TemporaryDirectory(dir=a.output.parent, prefix="carla-stage-") as temp:
        dest = Path(temp)/"containers"
        dest.mkdir()
        with urllib.request.urlopen(req, timeout=90) as response:
            if int(response.headers.get("Content-Length", BYTES)) != BYTES:
                raise ValueError("unexpected official layer size")
            reader = HashReader(response, BYTES)
            files = stage(reader, dest)
            while reader.read(1024 * 1024):
                pass
            if reader.count != BYTES or "sha256:"+reader.sha.hexdigest() != LAYER:
                raise ValueError("official layer digest mismatch")
        dest.rename(a.output)
    report = {"layer":LAYER, "digest_verified":True, "compressed_bytes":BYTES,
              "staged":files, "staged_bytes":sum(f["bytes"] for f in files.values()),
              "geometry_extracted":False, "raw_files_published":False}
    a.report.parent.mkdir(parents=True, exist_ok=True)
    a.report.write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))

if __name__ == "__main__":
    main()
