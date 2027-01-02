# SPDX-License-Identifier: Apache-2.0
"""Stage verified selected Town12 sources into a separate editor Content tree.

No remote uploads; never replace different existing assets. This prepares the
editor's mount layout, not a complete dependency closure or a runtime pack.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import tempfile


def hash_path(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def relative_mount(name):
    path = PurePosixPath(name)
    if path.is_absolute() or not path.parts or ".." in path.parts or "\\" in name or ":" in name:
        raise ValueError(f"unsafe source relative path: {name}")
    if path.parts[0] in ("__ExternalActors__", "__ExternalObjects__"):
        return Path(*path.parts)
    return Path("Carla", *path.parts)


def stage(source, source_report, deps, dep_report, target):
    if not source_report["integrity_pass"] or dep_report.get("error"):
        raise ValueError("input audit failed")
    for key in ("upstream_revision", "source_commit"):
        if source_report[key] != dep_report[key]:
            raise ValueError(f"source and dependency audit mismatch: {key}")
    source, deps, target = source.resolve(), deps.resolve(), target.resolve()
    if target.is_relative_to(source) or target.is_relative_to(deps) or source.is_relative_to(target) or deps.is_relative_to(target):
        raise ValueError("staging directory must be distinct from input roots")
    plans, destinations = [], set()
    for root, manifest in ((source, source_report["verified_manifest"]), (deps, dep_report["acquired"])):
        for name, meta in sorted(manifest.items()):
            relative = relative_mount(name)
            old = (root / name).resolve()
            new = (target / relative).resolve()
            if not old.is_relative_to(root) or not new.is_relative_to(target):
                raise ValueError(f"unsafe resolved path {name}")
            if new in destinations:
                raise ValueError(f"duplicate staged path {relative}")
            destinations.add(new)
            expected_size = meta.get("size", meta.get("bytes"))
            if old.stat().st_size != expected_size or hash_path(old) != meta["sha256"]:
                raise ValueError(f"source bytes changed: {name}")
            exists = new.exists()
            if exists and (not new.is_file() or new.stat().st_size != expected_size or hash_path(new) != meta["sha256"]):
                raise ValueError(f"refusing to overwrite nonmatching installed package: {relative}")
            plans.append((old, new, expected_size, exists, meta["sha256"]))
    # Preflight all rights-neutral file identities and collisions before writing.
    need = sum(size for _, _, size, exists, _ in plans if not exists)
    target.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(target).free < need:
        raise ValueError(f"insufficient free space: need {need} bytes")
    for old, new, size, exists, expected_hash in plans:
        if exists:
            continue
        new.parent.mkdir(parents=True, exist_ok=True)
        # Copy to a sibling temporary file, verify it, then publish with an
        # exclusive hard link. This leaves no damaged half-written package and
        # cannot overwrite another process's existing destination file.
        temp = None
        try:
            with tempfile.NamedTemporaryFile(dir=new.parent, prefix=".town12-", delete=False) as f:
                temp = Path(f.name)
                with old.open("rb") as source_file:
                    shutil.copyfileobj(source_file, f, 1024 * 1024)
            if temp.stat().st_size != size or hash_path(temp) != expected_hash:
                raise ValueError(f"copy verification failed: {new}")
            os.link(temp, new)
        finally:
            if temp is not None:
                temp.unlink(missing_ok=True)
    return {"source_commit": source_report["source_commit"], "upstream_revision": source_report["upstream_revision"],
            "packages_and_sidecars": len(plans), "bytes": sum(size for _, _, size, _, _ in plans),
            "copied_bytes": need, "remaining_literal_candidates": len(dep_report["remaining_candidates"]),
            "editor_registry_closure": False, "license_review_pending": True, "runtime_integrated": False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--source-report", type=Path, required=True)
    parser.add_argument("--dependencies", type=Path, required=True)
    parser.add_argument("--dependency-report", type=Path, required=True)
    parser.add_argument("--content", type=Path, required=True)
    args = parser.parse_args()
    result = stage(args.source, json.loads(args.source_report.read_text()), args.dependencies,
                   json.loads(args.dependency_report.read_text()), args.content)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
