# SPDX-License-Identifier: Apache-2.0
"""Export real Town12 driving-lane geometry and directed transitions offline.

Uses the official CARLA 1.0 Python Map parser, not its simulator or Unreal.
Output is a portable, metre-scale interchange graph; it is not yet a game map.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import hashlib
import json
import math
from pathlib import Path
import xml.etree.ElementTree as ET


def lane_key(w):
    return (int(w.road_id), int(w.section_id), int(w.lane_id))


def point(w):
    p, r = w.transform.location, w.transform.rotation
    values = [float(w.s), float(p.x), float(p.y), float(p.z),
              float(r.yaw), float(r.pitch), float(w.lane_width)]
    if not all(math.isfinite(v) for v in values) or values[-1] <= 0:
        raise ValueError(f"invalid lane geometry: {lane_key(w)}")
    return values


def sections(path):
    root = ET.parse(path).getroot()
    if root.tag != "OpenDRIVE":
        raise ValueError("not OpenDRIVE")
    for road in root.findall("road"):
        road_id, length = int(road.attrib["id"]), float(road.attrib["length"])
        ls = road.findall("./lanes/laneSection")
        for si, section in enumerate(ls):
            lo = float(section.attrib["s"])
            hi = float(ls[si + 1].attrib["s"]) if si + 1 < len(ls) else length
            if not hi > lo:
                raise ValueError(f"invalid lane section {road_id}/{si}")
            for lane in section.findall("*/lane"):
                yield (road_id, si, int(lane.attrib["id"])), lo, hi, int(road.attrib.get("junction", -1)), lane.attrib["type"]


def export_graph(path, map_api, spacing=3.0):
    if not math.isfinite(spacing) or spacing <= 0 or spacing > 10:
        raise ValueError("sample spacing must be between 0 and 10 m")
    topology = defaultdict(set)
    entry = {}
    for a, b in map_api.get_topology():
        ka, kb = lane_key(a), lane_key(b)
        if ka in entry and abs(float(a.s) - entry[ka]) > 0.01:
            raise ValueError(f"ambiguous topology entry {ka}")
        entry[ka] = float(a.s)
        if ka != kb:
            topology[ka].add(kb)
    records = {}
    failures = []
    section_list = list(sections(path))
    lane_types = {key: kind for key, _, _, _, kind in section_list}
    non_driving = []
    for key, lo, hi, junction, kind in section_list:
        if kind != "driving":
            continue
        # CARLA's XODR query uses single-precision s and excludes the exact
        # road endpoint. Stay slightly inside each section, including tiny
        # sections, to avoid misidentifying an adjacent section.
        eps = min((hi - lo) * 0.1, max(0.001, hi * 1e-6))
        start, end = lo + eps, hi - eps
        n = max(1, math.ceil((end - start) / spacing))
        samples = []
        for i in range(n + 1):
            s = start + (end - start) * i / n
            w = map_api.get_waypoint_xodr(key[0], key[2], s)
            if w is None or lane_key(w) != key:
                failures.append({"lane": key, "s": s, "reason": "missing_or_wrong_section"})
                break
            try:
                samples.append(point(w))
            except ValueError as e:
                failures.append({"lane": key, "s": s, "reason": str(e)})
                break
        if len(samples) != n + 1:
            continue
        # Topology entry gives the direction, independently of lane-id sign.
        # Terminal sections can be absent from topology; use CARLA's own
        # tangent (yaw in its x-forward/y-right coordinate frame) instead.
        if key in entry:
            forward = abs(entry[key] - lo) <= abs(entry[key] - hi)
        else:
            a, b = samples[0], samples[1]
            angle = math.radians(a[4])
            forward = (b[1] - a[1]) * math.cos(angle) + (b[2] - a[2]) * math.sin(angle) >= 0
        if not forward:
            samples.reverse()
        successors = []
        for target in sorted(topology[key]):
            target_type = lane_types.get(target)
            if target_type is not None and target_type != "driving":
                # Preserve verified type boundaries. A real missing driving
                # lane still fails the graph audit below.
                non_driving.append({"lane": list(key), "successor": list(target), "target_type": target_type})
            else:
                successors.append(list(target))
        records[key] = {
            "id": list(key), "junction": junction, "s_bounds": [lo, hi],
            "geometry": samples, "successors": successors,
        }
    dangling = [{"lane": list(k), "successor": list(v)} for k, r in records.items()
                for v in map(tuple, r["successors"]) if v not in records]
    unexpected = sorted(set(entry) - set(records))
    coords = [p for r in records.values() for p in r["geometry"]]
    bounds = [[min(p[i] for p in coords) for i in (1, 2, 3)],
              [max(p[i] for p in coords) for i in (1, 2, 3)]] if coords else None
    # Directed graph reachability diagnostics, not a claim of traffic AI integration.
    edges = sum(len(r["successors"]) for r in records.values())
    return {
        "schema": 1, "source": "CARLA Town12 OpenDRIVE", "source_sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        "frame": {"units": "metres", "axes": "CARLA x-forward, y-right, z-up, yaw degrees",
                  "geometry_fields": ["s", "x", "y", "z", "yaw", "pitch", "lane_width"]},
        "spacing_m": spacing, "lanes": [records[k] for k in sorted(records)],
        "summary": {"driving_lane_sections": len(records), "road_ids": len({k[0] for k in records}),
                    "sample_count": len(coords), "directed_connections": edges,
                    "terminal_sections": sum(not r["successors"] for r in records.values()),
                    "bounds_m": bounds, "sample_failures": failures, "dangling_successors": dangling,
                    "unrepresented_topology_entries": unexpected, "non_driving_boundaries": non_driving,
                    "passed": bool(coords and edges) and not (failures or dangling or unexpected)},
        "runtime_integrated": False,
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--xodr", required=True, type=Path)
    p.add_argument("--output", required=True, type=Path)
    p.add_argument("--spacing", type=float, default=3)
    a = p.parse_args()
    import carla
    m = carla.Map("Town12", a.xodr.read_text(encoding="utf-8"))
    result = export_graph(a.xodr, m, a.spacing)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(json.dumps(result, separators=(",", ":"), allow_nan=False) + "\n")
    print(json.dumps(result["summary"], indent=2)[:8000])
    return 0 if result["summary"]["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
