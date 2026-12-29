# SPDX-License-Identifier: Apache-2.0
"""Turn an OpenDRIVE road network into the road part of a city map that the simulation loads (Documentation/MAPS.md).

Every road outside a junction becomes one edge with its true course: a polyline along the line between the two directions of
travel, with the elevation, the middle of the kerbside driving lane and the kerb of either side at every point. Junctions become
nodes; a junction whose parts do not connect, such as the two carriageways of an expressway, becomes one node for each part.
Coordinates: metres, x forward, y to the right, z up (CARLA's frame), which is also the plan of the simulation.
"""
from __future__ import annotations

import bisect
import collections
import math
import xml.etree.ElementTree as ET

STEP = 2.0
TOLERANCE = 0.1
KMH = 1 / 3.6


class Poly:
    """Piecewise cubic a + b*d + c*d^2 + d*d^3, as OpenDRIVE uses for elevation, lane offsets and widths."""

    def __init__(self, rows):
        self.rows = sorted(rows)
        self.at = [r[0] for r in self.rows]

    def __call__(self, s):
        if not self.rows:
            return 0.0
        s0, a, b, c, d = self.rows[max(0, bisect.bisect_right(self.at, s + 1e-9) - 1)]
        t = s - s0
        return a + t * (b + t * (c + t * d))


def poly(elements, key="s"):
    return Poly([tuple(float(e.get(k)) for k in (key, "a", "b", "c", "d")) for e in elements])


class Road:
    def __init__(self, element):
        self.element = element
        self.id = element.get("id")
        self.length = float(element.get("length"))
        self.junction = element.get("junction")
        self.geometry = []
        for g in element.findall("planView/geometry"):
            arc = g.find("arc")
            if arc is None and g.find("line") is None:
                raise ValueError(f"road {self.id}: only lines and arcs are supported")
            self.geometry.append((*(float(g.get(k)) for k in ("s", "x", "y", "hdg")), float(arc.get("curvature")) if arc is not None else 0.0))
        self.starts = [g[0] for g in self.geometry]
        self.height = poly(element.findall("elevationProfile/elevation"))
        self.offset = poly(element.findall("lanes/laneOffset"))
        self.sections = []
        for section in element.findall("lanes/laneSection"):
            lanes = {side: sorted(((abs(int(l.get("id"))), l.get("type"), poly(l.findall("width"), "sOffset"))
                                   for l in section.findall(side + "/lane")), key=lambda l: l[0]) for side in ("left", "right")}
            self.sections.append((float(section.get("s")), lanes))
        self.section_starts = [s for s, _ in self.sections]
        speeds = [float(e.get("max")) for e in element.findall("type/speed")]
        self.speed = max(speeds) * KMH if speeds else 11.1

    def link(self, which):
        e = self.element.find("link/" + which)
        return (e.get("elementType"), e.get("elementId"), e.get("contactPoint")) if e is not None else None

    def centre(self, s):
        """Reference line at `s`: x, y, heading in the OpenDRIVE frame."""
        s = min(max(s, 0.0), self.length)
        s0, x, y, h, k = self.geometry[max(0, bisect.bisect_right(self.starts, s + 1e-9) - 1)]
        d = s - s0
        if abs(k) < 1e-12:
            return x + d * math.cos(h), y + d * math.sin(h), h
        return x + (math.sin(h + k * d) - math.sin(h)) / k, y - (math.cos(h + k * d) - math.cos(h)) / k, h + k * d

    def place(self, s, t):
        """A point `t` metres to the left of the reference line, in the simulation's frame."""
        x, y, h = self.centre(s)
        return x - t * math.sin(h), -(y + t * math.cos(h)), self.height(s)

    def section(self, s):
        return self.sections[max(0, bisect.bisect_right(self.section_starts, s + 1e-9) - 1)]

    def profile(self, s):
        """For either side: middle of the kerbside driving lane, kerb, number of driving lanes, width of the pavement."""
        start, lanes = self.section(s)
        out = {}
        for side in ("left", "right"):
            across = kerb = 0.0
            lane = None
            count = pavement = 0
            for _, kind, width in lanes[side]:
                w = max(0.0, width(s - start))
                if kind == "driving" and w > 1.5:
                    lane, count = across + w / 2, count + 1
                if kind in ("driving", "parking", "biking", "shoulder") or (kind == "none" and count == 0):
                    kerb = across + w
                if kind == "sidewalk":
                    pavement = max(pavement, w)
                across += w
            out[side] = (lane, kerb, count, pavement)
        return out


def simplify(rows, tolerance=TOLERANCE):
    """Douglas-Peucker over position, height and offsets together."""
    keep = {0, len(rows) - 1}
    stack = [(0, len(rows) - 1)]
    while stack:
        a, b = stack.pop()
        p, q = rows[a], rows[b]
        dx, dy = q[0] - p[0], q[1] - p[1]
        square = dx * dx + dy * dy
        worst, at = tolerance, None
        for i in range(a + 1, b):
            r = rows[i]
            t = ((r[0] - p[0]) * dx + (r[1] - p[1]) * dy) / square if square > 0 else 0
            t = min(1.0, max(0.0, t))
            away = max(abs(r[k] - (p[k] + t * (q[k] - p[k]))) * (1.0 if k < 3 else 0.5) for k in range(len(p)))
            if away > worst:
                worst, at = away, i
        if at is not None:
            keep.add(at)
            stack += [(a, at), (at, b)]
    return [rows[i] for i in sorted(keep)]


class Union(dict):
    def find(self, k):
        self.setdefault(k, k)
        while self[k] != k:
            k = self[k]
        return k

    def join(self, a, b):
        self[self.find(a)] = self.find(b)


def network(path):
    root = ET.parse(path).getroot()
    roads = {e.get("id"): Road(e) for e in root.findall("road")}
    outside = [r for r in roads.values() if r.junction == "-1"]

    # Which road ends meet: (road, "start" | "end") in one group.
    ends = Union()
    for r in outside:
        for which, mine in (("predecessor", "start"), ("successor", "end")):
            ends.find((r.id, mine))
            link = r.link(which)
            if link and link[0] == "road" and roads[link[1]].junction == "-1":
                ends.join((r.id, mine), (link[1], link[2]))
    signals = set()
    stops = set()
    turns = 0
    for r in roads.values():
        if r.junction == "-1":
            continue
        joined = []
        for which in ("predecessor", "successor"):
            link = r.link(which)
            if link and link[0] == "road" and roads[link[1]].junction == "-1":
                joined.append((link[1], link[2]))
        drivable = any(kind == "driving" for _, lanes in r.sections for side in lanes.values() for _, kind, _ in side)
        if len(joined) == 2 and drivable:
            ends.join(*joined)
            turns += 1
        for s in r.element.findall("signals/signal"):
            name = s.get("name") or ""
            for end in joined:
                if s.get("type") == "1000001":
                    signals.add(end)
                elif s.get("type") == "206" or "Sign_Stop" in name:
                    stops.add(end)
        if any(True for _ in r.element.findall("signals/signalReference")):
            for end in joined:
                stops.add(end)
    for r in outside:
        for s in r.element.findall("signals/signal"):
            end = (r.id, "start" if float(s.get("s")) < r.length / 2 else "end")
            if s.get("type") == "1000001":
                signals.add(end)
            elif s.get("type") == "206":
                stops.add(end)

    nodes, node_of = [], {}
    groups = collections.defaultdict(list)
    for r in outside:
        for mine in ("start", "end"):
            groups[ends.find((r.id, mine))].append((r.id, mine))
    lit = {ends.find(e) for e in signals if e in ends}
    halts = {ends.find(e) for e in stops if e in ends}
    for key in sorted(groups, key=lambda k: min((int(i), m) for i, m in groups[k])):
        places = [roads[i].place(0 if m == "start" else roads[i].length, 0) for i, m in groups[key]]
        for end in groups[key]:
            node_of[end] = len(nodes)
        control = "signals" if key in lit and len(places) > 2 else "stop" if key in halts and len(places) > 2 else "open"
        nodes.append([*(sum(p[k] for p in places) / len(places) for k in range(3)), control])

    edges, spaces, crossings = [], [], []
    for r in sorted(outside, key=lambda r: int(r.id)):
        count = max(1, math.ceil(r.length / STEP))
        stations = [r.length * i / count for i in range(count + 1)]
        profiles = [r.profile(min(max(s, 0.01), r.length - 0.01)) for s in stations]
        lanes = {side: max(p[side][2] for p in profiles) for side in ("left", "right")}
        if not lanes["left"] and not lanes["right"]:
            continue
        reverse = lanes["right"] == 0  # OpenDRIVE travels forward on the right; an edge with one direction runs that way
        near, far = ("left", "right") if reverse else ("right", "left")
        rows, before = [], {}
        order = range(count, -1, -1) if reverse else range(count + 1)
        for i in order:
            s = stations[i]
            x, y, z = r.place(s, r.offset(s))
            row = [x, y, z]
            for column in (0, 1):
                for side in (near, far):
                    v = profiles[i][side][column]
                    if v is None:
                        v = before.get((side, column))
                    before[side, column] = v
                    row.append(v)
            rows.append(row)
        for column in range(3, 7):  # a lane that begins later: use its first known offset
            known = [row[column] for row in rows if row[column] is not None]
            for row in rows:
                if row[column] is None:
                    row[column] = known[0] if known else 0.0
        a, b = node_of[r.id, "start"], node_of[r.id, "end"]
        if reverse:
            a, b = b, a
        pavement = [max(p[side][3] for p in profiles) for side in (near, far)]
        index = len(edges)
        edges.append({"road": int(r.id), "a": a, "b": b, "speed": round(r.speed, 2), "lanes": [lanes[near], lanes[far]],
                      "pavement": [round(v, 2) for v in pavement], "points": simplify(rows)})
        for o in r.element.findall("objects/object"):
            s, t = float(o.get("s")), float(o.get("t"))
            if o.get("type") == "parking":
                x, y, z = r.place(s, t)
                _, _, h = r.centre(s)
                right = t < r.offset(s)
                heading = -(h + (0 if right else math.pi))
                forward = right != reverse
                spaces.append({"edge": index, "x": x, "y": y, "z": z, "heading": math.atan2(math.sin(heading), math.cos(heading)),
                               "along": r.length - s if reverse else s, "side": 1 if forward else -1})
    for r in roads.values():
        for o in r.element.findall("objects/object"):
            if o.get("type") != "crosswalk":
                continue
            s, t, h = float(o.get("s")), float(o.get("t")), float(o.get("hdg"))
            x, y, along = r.centre(s)
            x, y = x - t * math.sin(along), y + t * math.cos(along)
            c, d = math.cos(along + h), math.sin(along + h)
            corners = [(float(v.get("u")), float(v.get("v"))) for v in o.findall("outline/cornerLocal")]
            crossings.append([[x + u * c - v * d, -(y + u * d + v * c)] for u, v in corners])
    return {"nodes": nodes, "edges": edges, "spaces": spaces, "crossings": crossings, "turns": turns, "roads": roads}
