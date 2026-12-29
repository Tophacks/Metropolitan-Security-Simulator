# SPDX-License-Identifier: Apache-2.0
"""Read-only Town12 source audit. No Unreal runtime, asset downloads or exports.

Exact Git LFS verification uses the pinned upstream Git metadata (not the LFS
payload). Literal references are an intentionally incomplete dependency survey.
Only an Asset Registry traversal in the matching editor can certify closure.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import hashlib
import json
import math
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

REVISION = "31dec7ae14dbe9bf3477670694aac349fa87e542"
ROOTS = ("Maps/Town12", "__ExternalActors__/Carla/Maps/Town12/Town12",
         "__ExternalObjects__/Carla/Maps/Town12/Town12")
NATIVE = {".uasset", ".umap"}
POINTER = re.compile(rb"version https://git-lfs.github.com/spec/v1\r?\n"
                     rb"oid sha256:([0-9a-f]{64})\r?\nsize ([0-9]+)\r?\n?")
PACKAGE = re.compile(rb"/(?:Game|Engine|Script|[A-Za-z0-9_]+Plugin)/[A-Za-z0-9_/\-]+")
WIDE = re.compile(rb"/\x00(?:[A-Za-z0-9_/\-]\x00){3,300}")
MAGIC = b"\xc1\x83\x2a\x9e"


def git(repo, *args):
    return subprocess.check_output(["git", "-C", str(repo), *args])


def tree(repo, rev, roots=()):
    result = {}
    for entry in git(repo, "ls-tree", "-r", "-z", rev, "--", *roots).split(b"\0"):
        if not entry:
            continue
        header, name = entry.split(b"\t", 1)
        mode, typ, oid = header.decode("ascii").split()
        if typ == "blob" and mode in ("100644", "100755"):
            result[name.decode("utf-8")] = oid
    return result


class BlobReader:
    def __init__(self, repo):
        self.proc = subprocess.Popen(["git", "-C", str(repo), "cat-file", "--batch"],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    def __enter__(self):
        return self
    def __exit__(self, *_):
        self.proc.stdin.close()
        self.proc.stdout.close()
        self.proc.wait()
    def read(self, oid):
        self.proc.stdin.write(oid.encode("ascii") + b"\n")
        self.proc.stdin.flush()
        header = self.proc.stdout.readline().split()
        if len(header) != 3 or header[1] != b"blob":
            raise ValueError("missing upstream blob " + oid)
        size = int(header[2])
        data = self.proc.stdout.read(size)
        if len(data) != size or self.proc.stdout.read(1) != b"\n":
            raise ValueError("truncated upstream blob " + oid)
        return data


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def upstream_meta(blob):
    match = POINTER.fullmatch(blob)
    if match:
        return int(match[2]), match[1].decode(), True
    return len(blob), hashlib.sha256(blob).hexdigest(), False


def package_names(data):
    paths = {m.decode("ascii") for m in PACKAGE.findall(data)}
    for word in WIDE.findall(data):
        candidate = word[::2]
        paths.update(m.decode("ascii") for m in PACKAGE.findall(candidate))
    return paths


def find_references(source, files, index):
    # CARLA is installed under /Game/Carla; external actors/objects are not
    # ordinary package names. Work from the actual upstream paths, not guesses.
    packages = defaultdict(list)
    for name in index:
        p = Path(name)
        if p.suffix.lower() in NATIVE:
            mount = "/Game/" if name.startswith(("__ExternalActors__/", "__ExternalObjects__/")) else "/Game/Carla/"
            key = mount + name[: -len(p.suffix)]
            packages[key.casefold()].append(name)
    present = set(files)
    refs, unresolved, external = Counter(), Counter(), Counter()
    invalid = []
    scanned = 0
    for name in sorted(files):
        if Path(name).suffix.lower() not in NATIVE:
            continue
        p = source / name
        if p.is_symlink() or not p.is_file():
            continue
        data = p.read_bytes()
        if not data.startswith(MAGIC):
            invalid.append(name)
            continue
        scanned += 1
        for ref in package_names(data):
            if not ref.casefold().startswith(("/game/carla/", "/game/__externalactors__/carla/",
                                              "/game/__externalobjects__/carla/")):
                external[ref] += 1
                continue
            matching = packages.get(ref.casefold(), [])
            if len(matching) == 1:
                refs[matching[0]] += 1
            else:
                unresolved[ref] += 1
    missing = sorted(set(refs) - present)
    return {
        "status": "literal_reference_candidates_only",
        "native_packages_scanned": scanned,
        "invalid_native_headers": invalid,
        "resolved_literal_packages": len(refs),
        "missing_candidate_counts": {n: refs[n] for n in missing},
        "unresolved_carla_literals": dict(sorted(unresolved.items())),
        "external_mount_literals": dict(sorted(external.items())),
    }


def audit(source, upstream, revision, source_commit):
    if git(upstream, "rev-parse", revision).decode().strip() != revision:
        raise ValueError("upstream revision not pinned to expected full SHA")
    index = tree(upstream, revision)
    expected = {n: oid for n, oid in index.items()
                if any(n.startswith(root + "/") for root in ROOTS)}
    if not expected or not all(any(n.startswith(r + "/") for n in expected) for r in ROOTS):
        raise ValueError("upstream index lacks selected roots")
    actual = {}
    for root in ROOTS:
        for p in (source / root).rglob("*"):
            if p.is_file() or p.is_symlink():
                actual[p.relative_to(source).as_posix()] = p
    groups = {}
    discrepancy = []
    verified = {}
    with BlobReader(upstream) as blobs:
        for name, oid in sorted(expected.items()):
            size, sha, lfs = upstream_meta(blobs.read(oid))
            group = next(root for root in ROOTS if name.startswith(root + "/"))
            counts = groups.setdefault(group, Counter())
            counts["expected_files"] += 1
            counts["expected_bytes"] += size
            counts["lfs_files"] += lfs
            p = actual.get(name)
            if p is None or p.is_symlink():
                discrepancy.append({"path": name, "reason": "missing_or_symlink"})
                continue
            counts["present_files"] += 1
            counts["present_bytes"] += p.stat().st_size
            # Content may have line endings transformed by Windows Git.
            # Do not silently count a normalized file as verified.
            if size != p.stat().st_size or sha != digest(p):
                discrepancy.append({"path": name, "reason": "size_or_sha256_mismatch",
                                    "expected_size": size, "actual_size": p.stat().st_size,
                                    "expected_sha256": sha})
                continue
            counts["verified_files"] += 1
            counts["verified_bytes"] += size
            verified[name] = {"size": size, "sha256": sha, "lfs": lfs}
        unexpected = sorted(set(actual) - set(expected))
        refs = find_references(source, actual, index)
        missing = []
        for name, hits in refs.pop("missing_candidate_counts").items():
            # Include exported bulk/sidecar payloads alongside a package if present.
            stem = name.rsplit(".", 1)[0]
            candidates = [name] + [stem + ext for ext in (".uexp", ".ubulk", ".uptnl", ".m.ubulk")
                                   if stem + ext in index and stem + ext not in actual]
            for candidate in candidates:
                size, sha, lfs = upstream_meta(blobs.read(index[candidate]))
                missing.append({"path": candidate, "bytes": size, "sha256": sha,
                                "lfs": lfs, "literal_hits": hits, "package": name})
        missing = list({m["path"]: m for m in missing}.values())
        refs["missing_candidates"] = sorted(missing, key=lambda x: x["path"])
        refs["missing_candidate_bytes"] = sum(m["bytes"] for m in missing)
    return {
        "schema": 1, "upstream_revision": revision, "source_commit": source_commit,
        "roots": groups, "upstream_tracked_blobs": len(index),
        "integrity_pass": not discrepancy and not unexpected and not refs["invalid_native_headers"],
        "discrepancies": discrepancy, "unexpected_files": unexpected,
        "verified_manifest": verified, "dependency_survey": refs,
        "dependency_closure": False, "runtime_ready": False,
        "license_review": "pending per-dependency review",
    }


def road_audit(path):
    # Read one root child at a time. Keep identifiers and reference positions,
    # not the entire 70 MB XML DOM. Reference origins are not mesh bounds.
    roads, junctions = {}, {}
    geom, lanes, signals = Counter(), Counter(), Counter()
    endpoints, junction_refs = [], []
    lengths = []
    minx = miny = math.inf
    maxx = maxy = -math.inf
    origin_count = 0
    header = {}
    root = None
    depth = 0
    for event, node in ET.iterparse(path, events=("start", "end")):
        if event == "start":
            depth += 1
            if depth == 1:
                root = node
            continue
        if depth == 2:
            if node.tag == "header":
                header = node.attrib.copy()
            elif node.tag == "road":
                rid = node.attrib["id"]
                if rid in roads:
                    raise ValueError("duplicate road " + rid)
                road_length = float(node.attrib["length"])
                if not math.isfinite(road_length) or road_length < 0:
                    raise ValueError("invalid road length " + rid)
                lengths.append(road_length)
                roads[rid] = node.attrib.get("junction", "-1")
                for link in node.findall("./link/*"):
                    if link.tag in ("predecessor", "successor"):
                        endpoints.append((rid, link.attrib.get("elementType"), link.attrib.get("elementId")))
                for geometry in node.findall("./planView/geometry"):
                    x, y = float(geometry.attrib["x"]), float(geometry.attrib["y"])
                    if not math.isfinite(x) or not math.isfinite(y):
                        raise ValueError("non-finite geometry")
                    minx, miny, maxx, maxy = min(minx, x), min(miny, y), max(maxx, x), max(maxy, y)
                    origin_count += 1
                    geom.update(c.tag for c in geometry)
                lanes.update(l.attrib.get("type", "unknown") for l in node.findall("./lanes/laneSection/*/lane"))
                signals.update(s.tag for s in node.findall("./signals/*"))
            elif node.tag == "junction":
                jid = node.attrib["id"]
                if jid in junctions:
                    raise ValueError("duplicate junction " + jid)
                junctions[jid] = len(node.findall("connection"))
                for conn in node.findall("connection"):
                    for field in ("incomingRoad", "connectingRoad", "linkedRoad"):
                        if field in conn.attrib:
                            junction_refs.append((jid, conn.attrib[field]))
            root.remove(node)
            node.clear()
        depth -= 1
    bad = [(rid, kind, target) for rid, kind, target in endpoints
           if (kind == "road" and target not in roads) or (kind == "junction" and target not in junctions)
           or kind not in ("road", "junction")]
    bad_junctions = [(jid, rid) for jid, rid in junction_refs if rid not in roads]
    orphan_roads = [rid for rid, jid in roads.items() if jid != "-1" and jid not in junctions]
    return {
        "sha256": digest(path), "bytes": path.stat().st_size, "header": header,
        "road_count": len(roads), "junction_count": len(junctions),
        "summed_reference_length_m": math.fsum(lengths),
        "geometry_origins": origin_count, "geometry_types": dict(geom),
        "geometry_origin_bounds_m": [minx, miny, maxx, maxy] if origin_count else None,
        "lane_records_by_type": dict(lanes), "signal_records_by_type": dict(signals),
        "junction_connections": sum(junctions.values()), "road_link_records": len(endpoints),
        "dangling_road_links": bad, "dangling_junction_road_refs": bad_junctions,
        "roads_with_missing_junction": orphan_roads,
        "topology_reference_check": bool(roads and junctions and origin_count) and not (bad or bad_junctions or orphan_roads),
        "note": "Reference-level validation only; no lane routing, mesh alignment or runtime road import.",
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--source", type=Path, required=True)
    p.add_argument("--upstream", type=Path)
    p.add_argument("--revision", default=REVISION)
    p.add_argument("--source-commit", default="unrecorded")
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--road-only", action="store_true")
    args = p.parse_args()
    result = {"road_audit": road_audit(args.source / "Maps/Town12/OpenDrive/Town12.xodr")}
    if not args.road_only:
        if not args.upstream:
            p.error("--upstream required for package audit")
        result.update(audit(args.source, args.upstream, args.revision, args.source_commit))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2, sort_keys=True, allow_nan=False) + "\n")
    print(json.dumps({k: v for k, v in result["road_audit"].items() if not k.startswith("dangling")}, indent=2))
    if not args.road_only:
        print(json.dumps({"roots": result["roots"], "integrity_pass": result["integrity_pass"],
                          "discrepancies": len(result["discrepancies"]),
                          "missing_candidates": len(result["dependency_survey"]["missing_candidates"]),
                          "missing_candidate_bytes": result["dependency_survey"]["missing_candidate_bytes"],
                          "dependency_closure": False}, indent=2))
        if not result["integrity_pass"]:
            return 1
    return 0 if result["road_audit"]["topology_reference_check"] else 1


if __name__ == "__main__":
    sys.exit(main())
