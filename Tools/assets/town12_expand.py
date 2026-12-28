# SPDX-License-Identifier: Apache-2.0
"""Bounded, temporary LFS acquisition of literal Town12 dependency candidates.

This downloads from pinned upstream, never writes to the game or asset branch,
and exports metadata only. Candidate closure is not an editor dependency closure.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import sys

if __package__:
    from .town12_audit import BlobReader, digest, find_references, git, tree, upstream_meta
else:
    from town12_audit import BlobReader, digest, find_references, git, tree, upstream_meta


def batches(paths):
    # Git LFS filters are gitignore-style patterns, not shell patterns.
    # Reject ambiguous input rather than inadvertently retrieving a whole tree.
    batch = []
    length = 0
    for path in sorted(paths):
        if any(c in path for c in ",*?[]\\\r\n") or path.startswith(("/", "!")):
            raise ValueError("ambiguous LFS include pattern: " + path)
        if length + len(path.encode("utf-8")) + 1 > 30000:
            yield batch
            batch, length = [], 0
        batch.append(path)
        length += len(path.encode("utf-8")) + 1
    if batch:
        yield batch


def expand(report, upstream, staging, limit, waves, output):
    if not report["integrity_pass"]:
        raise ValueError("refusing dependency fetch until selected source roots verify")
    rev = report["upstream_revision"]
    if git(upstream, "rev-parse", rev).decode().strip() != rev:
        raise ValueError("upstream revision mismatch")
    index = tree(upstream, rev)
    known = set(report["verified_manifest"])
    frontier = report["dependency_survey"]["missing_candidates"]
    result = {"upstream_revision": rev, "source_commit": report["source_commit"],
              "acquisition_byte_budget": limit, "waves": [], "acquired": {},
              "unresolved_carla_literals": {}, "external_mount_literals": {},
              "editor_dependency_closure": False, "runtime_ready": False,
              "license_review": "pending", "error": None}
    pending = {m["path"]: m for m in frontier}
    total = 0
    staging.mkdir(parents=True, exist_ok=True)
    lfs_storage = upstream.resolve() / ".git/lfs"
    # Set storage for this temporary repository explicitly, not the user's
    # repo or global Git configuration.
    subprocess.run(["git", "-C", str(upstream), "config", "--local", "lfs.storage", str(lfs_storage)], check=True)

    def write():
        result["remaining_candidates"] = sorted(pending.values(), key=lambda m: m["path"])
        result["remaining_candidate_bytes"] = sum(m["bytes"] for m in pending.values())
        result["verified_dependency_bytes"] = total
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")

    try:
        with BlobReader(upstream) as blobs:
            for wave in range(waves):
                if not pending:
                    break
                # Do not partially select a wave on the basis of filename
                # ordering; retain an explicit complete outstanding manifest.
                demand = sum(m["bytes"] for m in pending.values())
                if demand > limit - total:
                    result["stopped"] = "next wave exceeds temporary acquisition budget"
                    break
                chosen = dict(pending)
                for name, item in chosen.items():
                    if name not in index or upstream_meta(blobs.read(index[name])) != (item["bytes"], item["sha256"], item["lfs"]):
                        raise ValueError("candidate no longer matches pinned metadata: " + name)
                print(f"Wave {wave + 1}: {len(chosen)} candidates, {demand:,} bytes", flush=True)
                for batch in batches(n for n, m in chosen.items() if m["lfs"]):
                    subprocess.run(["git", "-C", str(upstream), "-c", "lfs.concurrenttransfers=4",
                                    "lfs", "fetch", "--include=" + ",".join(batch), "--exclude=", "origin", rev],
                                   check=True)
                for name, item in chosen.items():
                    dest = staging / name
                    if not dest.resolve().is_relative_to(staging.resolve()):
                        raise ValueError("unexpected candidate path: " + name)
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    if item["lfs"]:
                        sha = item["sha256"]
                        cached = lfs_storage / "objects" / sha[:2] / sha[2:4] / sha
                        if cached.stat().st_size != item["bytes"] or digest(cached) != sha:
                            raise ValueError("LFS hash mismatch: " + name)
                        # Hard-link within the job instead of creating a second
                        # asset copy. Neither cache nor staging is published.
                        dest.hardlink_to(cached)
                    else:
                        dest.write_bytes(blobs.read(index[name]))
                        if dest.stat().st_size != item["bytes"] or digest(dest) != item["sha256"]:
                            raise ValueError("Git blob mismatch: " + name)
                    result["acquired"][name] = item
                    total += item["bytes"]
                known.update(chosen)
                survey = find_references(staging, chosen, index)
                if survey["invalid_native_headers"]:
                    raise ValueError("invalid native dependency headers: " + str(survey["invalid_native_headers"][:5]))
                for key in ("unresolved_carla_literals", "external_mount_literals"):
                    for name, hits in survey[key].items():
                        result[key][name] = result[key].get(name, 0) + hits
                pending = {}
                for name, hits in survey["missing_candidate_counts"].items():
                    stem = name.rsplit(".", 1)[0]
                    for candidate in [name, *(stem + ext for ext in (".uexp", ".ubulk", ".uptnl", ".m.ubulk"))]:
                        if candidate in index and candidate not in known:
                            size, sha, lfs = upstream_meta(blobs.read(index[candidate]))
                            pending[candidate] = {"path": candidate, "bytes": size, "sha256": sha,
                                                  "lfs": lfs, "literal_hits": hits, "package": name}
                result["waves"].append({"wave": wave + 1, "verified_files": len(chosen),
                                        "verified_bytes": demand, "new_candidates": len(pending),
                                        "new_candidate_bytes": sum(m["bytes"] for m in pending.values())})
                print(json.dumps(result["waves"][-1]), flush=True)
                write()
            result.setdefault("stopped", "wave limit reached" if pending else "no more resolved literal candidates")
    except Exception as exc:
        result["error"] = str(exc)
        result["stopped"] = "download or verification error"
        raise
    finally:
        write()
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--report", type=Path, required=True)
    p.add_argument("--upstream", type=Path, required=True)
    p.add_argument("--staging", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--budget-bytes", type=int, default=2_000_000_000)
    p.add_argument("--waves", type=int, default=3)
    args = p.parse_args()
    if args.budget_bytes <= 0 or args.waves <= 0:
        p.error("positive byte and wave limits required")
    result = expand(json.loads(args.report.read_text()), args.upstream, args.staging,
                    args.budget_bytes, args.waves, args.output)
    print(json.dumps({k: result[k] for k in ("waves", "verified_dependency_bytes",
                                             "remaining_candidate_bytes", "stopped")}, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
