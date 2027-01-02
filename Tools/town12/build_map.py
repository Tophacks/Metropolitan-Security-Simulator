# SPDX-License-Identifier: Apache-2.0
"""Makes the simulation's map of Town12 from CARLA's road description and the placements read by Tools/assets/Town12Export.

    python Tools/town12/build_map.py Town12.xodr export/ Simulation/Data/maps/town12.json

`export/` holds scan.json, raw/meshes.json and raw/meshes.bin. Documentation/MAPS.md describes the result. Everything is a function
of the input files: the same files give the same map, byte for byte.
"""
from __future__ import annotations

import collections
import json
import math
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from roads import network  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
#: district -> does a point belong to it? The first match wins. The town has towers in the north-east, houses in the north-west,
#: apartments to the west and east of the centre, and farmland in the south.
DISTRICTS = (("southfields", lambda x, y: y < 3000), ("westbrook", lambda x, y: y >= 5000 and x < 500),
             ("harrowgate", lambda x, y: y >= 5500 or (y >= 4500 and x < 1500 and x >= 1000) or (y >= 5000 and x < 2500)),
             ("fernhill", lambda x, y: x < 1000), ("eastmoor", lambda x, y: y >= 4500), ("parliament", lambda x, y: True))
STOREY = 3.6
STREETS = """Abbey Acorn Alder Almond Anchor Anvil Apple Archer Ash Aspen Aster Badger Barley Baron Basil Bay Beacon Beech Bell Birch
Bishop Blossom Border Bracken Bramble Briar Bridge Brook Cable Calder Canal Candle Canterbury Carver Castle Cedar Chapel Charter
Cherry Chestnut Clay Clover Coach Cobble College Cooper Copper Coral Cotton Court Cricket Cross Crown Curlew Cutler Daisy Dale Dean
Deer Dove Drover Duke Eagle Earl East Elder Elm Ember Exchange Fairfield Falcon Farrier Fennel Fern Field Finch Fletcher Flint Forge
Foundry Fountain Fox Garden Garnet Gate George Glade Glebe Glover Gorse Granary Granite Grange Green Grove Guild Harbour Harvest Haven
Hawk Hawthorn Hazel Heath Heron High Hill Holly Hope Hunter Iris Iron Ivory Ivy Jasper Jubilee Juniper Keel Kestrel King Kiln Lantern
Larch Lark Laurel Lavender Lime Linden Lion Lock Loom Maple Market Marsh Martin Mason Meadow Merchant Mill Mint Mitre Moor Moss Mulberry
Myrtle Needle Nettle New Nightingale North Oak Olive Orchard Osprey Otter Owl Park Parsley Pearl Pebble Pepper Pine Plover Poplar
Poppy Potter Primrose Prince Priory Quarry Quay Queen Quill Raven Reed Ridge River Robin Rook Rope Rose Rowan Royal Rush Saddler Sage
Salter Sandstone School Shepherd Silver Slate Smith Sorrel South Spinner Spring Spruce Square Stable Starling Station Stone Swallow
Swan Sycamore Tanner Teasel Temple Thistle Thorn Thyme Tower Trinity Union Vale Valley Victory Vine Violet Walnut Warren Water Weaver
Well West Wharf Wheat Willow Wren Yarrow Yew""".split()
WORDS = {"highway": ("Expressway",), "arterial": ("Avenue", "Boulevard", "Parade"), "street": ("Street", "Road", "Lane", "Way", "Close")}


def district(x, y):
    return next(k for k, inside in DISTRICTS if inside(x, y))


def fraction(*key):
    """A number in [0, 1) that depends only on the key."""
    h = 2166136261
    for c in repr(key).encode():
        h = (h ^ c) * 16777619 & 0xFFFFFFFF
    h ^= h >> 15
    return (h * 2654435761 & 0xFFFFFFFF) / 2 ** 32


def heading(q):
    x, y, z, w = q
    return math.atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z))


class Roads:
    """Finds the closest road to a point."""
    CELL = 60.0

    def __init__(self, roads, usable):
        self.cells = collections.defaultdict(set)
        self.roads = roads
        for k, r in enumerate(roads):
            if not usable(r):
                continue
            c = r["course"]
            s = 0.0
            for i in range(7, len(c), 7):
                a, b = (c[i - 7], c[i - 6]), (c[i], c[i + 1])
                n = max(1, int(math.dist(a, b) / 20))
                for j in range(n + 1):
                    x, y = a[0] + (b[0] - a[0]) * j / n, a[1] + (b[1] - a[1]) * j / n
                    self.cells[int(x // self.CELL), int(y // self.CELL)].add((k, i, round(s, 6)))
                s += math.dist(a, b)

    def nearest(self, x, y, reach=6):
        i, j, best = int(x // self.CELL), int(y // self.CELL), (1e18,)
        for ring in range(reach):
            for a in range(i - ring, i + ring + 1):
                for b in range(j - ring, j + ring + 1):
                    if max(abs(a - i), abs(b - j)) != ring:
                        continue
                    for k, n, s in self.cells.get((a, b), ()):
                        c = self.roads[k]["course"]
                        ax, ay, bx, by = c[n - 7], c[n - 6], c[n], c[n + 1]
                        dx, dy = bx - ax, by - ay
                        length = math.hypot(dx, dy)
                        t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / length ** 2))
                        px, py = ax + dx * t, ay + dy * t
                        found = (math.hypot(px - x, py - y), k, s + t * length, px, py, 1 if (x - px) * -dy + (y - py) * dx >= 0 else -1,
                                 c[n - 5] + (c[n + 2] - c[n - 5]) * t, math.atan2(dy, dx))
                        best = min(best, found)
            if best[0] < ring * self.CELL:
                break
        return best if len(best) > 1 else None


def kinds(net):
    out = []
    for e in net["edges"]:
        out.append("highway" if e["speed"] >= 22 else "arterial" if max(e["lanes"]) >= 2 else "street")
    return out


def names(net, kind):
    """A street keeps its name straight on through junctions."""
    at = collections.defaultdict(list)
    for k, e in enumerate(net["edges"]):
        p = e["points"]
        at[e["a"]].append((k, math.atan2(p[1][1] - p[0][1], p[1][0] - p[0][0])))
        at[e["b"]].append((k, math.atan2(p[-2][1] - p[-1][1], p[-2][0] - p[-1][0])))
    group = list(range(len(net["edges"])))

    def root(k):
        while group[k] != k:
            k = group[k]
        return k
    for node in sorted(at):
        pairs = []
        for i, (a, ha) in enumerate(at[node]):
            for b, hb in at[node][i + 1:]:
                if a != b and kind[a] == kind[b]:
                    pairs.append((abs(math.remainder(ha - hb - math.pi, 2 * math.pi)), a, b))
        used = set()
        for turn, a, b in sorted(pairs):
            if turn < 0.45 and not {a, b} & used:
                used |= {a, b}
                group[max(root(a), root(b))] = min(root(a), root(b))
    given, count = {}, collections.Counter()
    for k in range(len(group)):
        r = root(k)
        if r not in given:
            words = WORDS[kind[k]]
            n = count[words]
            count[words] += 1
            stem = STREETS[n * 73 % len(STREETS)]
            given[r] = f"{stem} {words[(n // len(STREETS) + n) % len(words)]}"
    seen = collections.Counter()
    unique = {}
    for r, name in given.items():
        seen[name] += 1
        unique[r] = name if seen[name] == 1 else f"{name} {seen[name]}"
    return [unique[root(k)] for k in range(len(group))]


def plots(scan, index, raw):
    """Every building of the town as an upright box: kind of model, centre, size, heading, height of the ground, storeys."""
    boxes, out = {}, []
    for cell in scan["cells"]:
        for p in cell["placed"]:
            mesh = p["mesh"]
            short = mesh.split(".")[-1]
            if not re.match(r"SM_(House|Apt|Skysc)\d+$|SM_farm0[12]$|SM_Farm03$", short, re.I):
                continue
            if mesh not in boxes:
                lod = index[mesh]["lods"][0]
                v = np.frombuffer(raw[lod["position"]:lod["position"] + 12 * lod["vertices"]].tobytes(), np.float32).reshape(-1, 3)
                boxes[mesh] = v.min(0).astype(float), v.max(0).astype(float)
            lo, hi = boxes[mesh]
            for x, y, z, *q, sx, sy, sz in p["at"]:
                h = heading(q)
                cx, cy = (lo[0] + hi[0]) / 2 * sx, (lo[1] + hi[1]) / 2 * sy
                out.append({"mesh": mesh, "short": short.lower(), "x": x + cx * math.cos(h) - cy * math.sin(h),
                            "y": y + cx * math.sin(h) + cy * math.cos(h), "z": z, "h": h, "w": (hi[0] - lo[0]) * sx,
                            "d": (hi[1] - lo[1]) * sy, "floors": max(1, round(hi[2] * sz / STOREY)), "at": [x, y, z, h, sx]})
    out.sort(key=lambda b: (round(b["x"], 2), round(b["y"], 2), b["mesh"]))
    unique = []
    for b in out:  # a cell may list a building that a neighbouring cell lists too
        if not any(abs(b["x"] - o["x"]) < 0.5 and abs(b["y"] - o["y"]) < 0.5 for o in unique[-8:]):
            unique.append(b)
    return unique


def door(b, road):
    """The point of the outer wall that faces the road, and the side it is on."""
    c, s = math.cos(b["h"]), math.sin(b["h"])
    dx, dy = road[3] - b["x"], road[4] - b["y"]
    u, v = dx * c + dy * s, -dx * s + dy * c
    hw, hd = b["w"] / 2, b["d"] / 2
    if abs(u) / hw > abs(v) / hd:
        u, v = math.copysign(hw, u), max(-hw * 0.0 - hd * 0.6, min(hd * 0.6, v))
    else:
        u, v = max(-hw * 0.6, min(hw * 0.6, u)), math.copysign(hd, v)
    return b["x"] + u * c - v * s, b["y"] + u * s + v * c


def kind_of(b, zone, road_kind):
    f, short = fraction("kind", round(b["x"]), round(b["y"])), b["short"]
    if short.startswith("sm_house"):
        return "house"
    if short.startswith("sm_farm"):
        return "warehouse" if f < 0.6 else "factory"
    if short.startswith("sm_apt"):
        busy = 0.16 if road_kind == "arterial" else 0.06
        return "shop" if f < busy else "school" if f > 0.992 else "office" if f > 0.95 else "apartment"
    return "shop" if f < 0.10 else "apartment" if f < (0.45 if zone == "harrowgate" else 0.3) else "office"


def facility_plots(scenario, buildings, sizes):
    """Public buildings need more ground than one house: each takes over neighbouring plots on one side of a street."""
    rows = collections.defaultdict(list)
    for k, b in enumerate(buildings):
        rows[b["road"], b["side"]].append(k)
    for row in rows.values():
        row.sort(key=lambda k: buildings[k]["along"])
    centre = {}
    for key, _ in DISTRICTS:
        inside = [(b["x"], b["y"]) for b in buildings if b["district"] == key]
        centre[key] = tuple(np.median(np.array(inside), axis=0))
    taken, made, number = set(), [], collections.Counter()
    for f in scenario["facilities"]:
        width, _, depth = sizes[f["kind"]]
        aspect = width / depth
        # Facilities of one district stand apart from each other, around its middle.
        n = number[f["district"]]
        number[f["district"]] += 1
        x0, y0 = centre[f["district"]]
        tx, ty = x0 + 380 * math.sqrt(n) * math.cos(n * 2.4), y0 + 380 * math.sqrt(n) * math.sin(n * 2.4)
        best = None
        for (road, side), row in sorted(rows.items()):
            for i in range(len(row)):
                for count in (1, 2, 3, 4):
                    run = row[i:i + count]
                    if len(run) < count or taken & set(run) or any(buildings[k]["district"] != f["district"] for k in run):
                        continue
                    lots = [buildings[k] for k in run]
                    a, b = lots[0], lots[-1]
                    if count > 1 and max(q["along"] - p["along"] for p, q in zip(lots, lots[1:])) > 45:
                        continue
                    if any(abs(math.remainder(p["roadway"] - a["roadway"], 2 * math.pi)) > 0.05 for p in lots):
                        continue
                    c, s = math.cos(a["roadway"]), math.sin(a["roadway"])
                    # the box around all of them, along the street
                    us, vs = [], []
                    for p in lots:
                        for i1 in (-.5, .5):
                            for j1 in (-.5, .5):
                                px = p["x"] + p["w"] * i1 * math.cos(p["h"]) - p["d"] * j1 * math.sin(p["h"])
                                py = p["y"] + p["w"] * i1 * math.sin(p["h"]) + p["d"] * j1 * math.cos(p["h"])
                                us.append(px * c + py * s), vs.append(-px * s + py * c)
                    w, d = max(us) - min(us), max(vs) - min(vs)
                    fit = min(w / width, d / depth)  # share of its real size at which the building fits
                    if fit < 0.45 or max(p["z"] for p in lots) - min(p["z"] for p in lots) > 1.0:
                        continue
                    u, v = (max(us) + min(us)) / 2, (max(vs) + min(vs)) / 2
                    x, y = u * c - v * s, u * s + v * c
                    cost = math.hypot(x - tx, y - ty) + 700 * max(0.0, 1 - fit) + 40 * count
                    if best is None or cost < best[0]:
                        fit = min(fit, 1.0)
                        best = cost, run, {"x": x, "y": y, "z": min(p["z"] for p in lots), "h": a["roadway"], "w": width * fit, "d": depth * fit,
                                           "road": road, "side": side, "along": (a["along"] + b["along"]) / 2, "district": f["district"],
                                           "kind": f["kind"], "facility": f["name"], "name": f["name"], "at": None, "mesh": None, "scale": fit}
        if best is None:
            raise SystemExit(f"no plot for {f['name']} in {f['district']}")
        taken |= set(best[1])
        made.append(best[2])
    return taken, made


FURNITURE = {"SM_StreetLight06_A": "street_light", "SM_HighwayLight01": "street_light", "SM_StreetLight07": "street_light",
             "SM_trashCan04": "litter_bin", "SM_TrashCan01": "litter_bin", "SM_Trashcan05": "litter_bin", "SM_TrashCan05": "litter_bin",
             "SM_TrashCan03": "litter_bin"}
PER_ROAD = 6


def furniture(scan, roads):
    """Lamps and bins beside a road that can be knocked over; the rest of the furniture is scenery."""
    near = collections.defaultdict(list)
    for cell in scan["cells"]:
        for p in cell["placed"]:
            asset = FURNITURE.get(p["mesh"].split(".")[-1])
            if not asset:
                continue
            for x, y, z, *q, _, _, _ in p["at"]:
                r = roads.nearest(x, y, 2)
                if r and r[0] < 25:
                    near[r[1]].append((r[2], round(x, 2), round(y, 2), round(z, 2), round(heading(q), 3) + 0.0, asset, p["mesh"]))
    out = {}
    for road, all_ in near.items():
        all_.sort()
        lamps, bins = [p for p in all_ if p[5] == "street_light"], [p for p in all_ if p[5] != "street_light"]
        spread = lambda list_, n: list_ if len(list_) <= n else [list_[int((i + 0.5) * len(list_) / n)] for i in range(n)]  # noqa: E731
        chosen = spread(bins, 2)
        out[road] = sorted(chosen + spread(lamps, PER_ROAD - len(chosen)))
    return out


def main():
    source, export, target = map(Path, sys.argv[1:4])
    scenario = json.loads((ROOT / "Simulation/Data/town12.json").read_text(encoding="utf-8"))
    sizes = {e["id"]: e["size_m"] for e in json.loads((ROOT / "CityAssets/registry.json").read_text(encoding="utf-8"))}
    net = network(source)
    scan = json.loads((export / "scan.json").read_text(encoding="utf-8"))
    index = json.loads((export / "raw/meshes.json").read_text(encoding="utf-8"))["meshes"]
    raw = np.memmap(export / "raw/meshes.bin", np.uint8, "r")
    kind = kinds(net)
    label = names(net, kind)
    r2, r3 = lambda v: round(v, 2) + 0.0, lambda v: round(v, 3) + 0.0
    junctions = [{"x": r2(x), "y": r2(y), "z": r2(z), "control": control, "district": district(x, y)} for x, y, z, control in net["nodes"]]
    roads = []
    for k, e in enumerate(net["edges"]):
        middle = e["points"][len(e["points"]) // 2]
        roads.append({"a": e["a"], "b": e["b"], "name": label[k], "kind": kind[k], "district": district(middle[0], middle[1]),
                      "speed": r2(e["speed"]), "lanes": e["lanes"], "course": [r2(v) for p in e["points"] for v in p], "props": []})
    local = Roads(roads, lambda r: r["kind"] != "highway")
    buildings = []
    for b in plots(scan, index, raw):
        r = local.nearest(b["x"], b["y"])
        if r is None or r[0] > 260:
            continue  # out of reach of any street: scenery
        b |= {"road": r[1], "side": r[5], "along": r[2], "roadway": r[7], "foot": r, "district": district(b["x"], b["y"])}
        b["kind"] = kind_of(b, b["district"], roads[r[1]]["kind"])
        buildings.append(b)
    taken, public = facility_plots(scenario, buildings, sizes)
    town = [b for k, b in enumerate(buildings) if k not in taken] + public
    town.sort(key=lambda b: (b["road"], b["along"], b["side"]))
    props = furniture(scan, Roads(roads, lambda r: True))
    models = sorted({b["mesh"] for b in town if b["mesh"]}) + sorted({p[6] for list_ in props.values() for p in list_})
    number, houses = {m: i for i, m in enumerate(models)}, collections.Counter()
    out = []
    for b in town:
        r = local.nearest(b["x"], b["y"])
        if b["at"] is None:
            b["road"], b["foot"] = r[1], r
        b["foot"] = r
        x, y = door(b, r)
        houses[b["road"]] += 2
        tall = b.get("floors") or max(1, round(sizes[b["kind"]][1] * b["scale"] / STOREY))
        row = {"kind": b["kind"], "name": b.get("name") or f"{houses[b['road']]} {label[b['road']]}", "district": b["district"],
               "x": r2(b["x"]), "y": r2(b["y"]), "z": r2(b["z"]), "h": round(b["h"], 4) + 0.0, "w": r2(b["w"]), "d": r2(b["d"]),
               "door_x": r2(x), "door_y": r2(y), "floors": tall, "road": b["road"]}
        if b["at"] is None:
            row["facility"] = b["facility"]
        else:
            row["model"] = number[b["mesh"]]
            row["at"] = [r3(v) for v in b["at"]]
        out.append(row)
    for k, list_ in props.items():
        roads[k]["props"] = [{"asset": p[5], "x": p[1], "y": p[2], "z": p[3], "h": p[4], "model": number[p[6]]} for p in list_]
    spaces = [{"e": s["edge"], "x": r2(s["x"]), "y": r2(s["y"]), "z": r2(s["z"]), "h": r3(s["heading"]), "at": r2(s["along"]), "side": s["side"]}
              for s in net["spaces"]]
    replaced = [[r2(v) for v in buildings[k]["at"][:2]] for k in sorted(taken)]
    data = {"key": "town12", "pack": "town12",
            "attribution": "Town12 from CARLA 1.0 (https://carla.org), Computer Vision Center, Universitat Autonoma de Barcelona. "
                           "Assets under CC BY 4.0. Converted, and changed: streets named, public buildings added.",
            "models": models, "junctions": junctions, "roads": roads, "buildings": out, "spaces": spaces,
            "crossings": [[[r2(v) for v in p] for p in c] for c in net["crossings"]], "replaced": replaced}
    text = "{" + ",\n".join(f'"{k}": ' + ("[\n" + ",\n".join(json.dumps(x, separators=(",", ":"), ensure_ascii=False) for x in v) + "\n]"
                                          if isinstance(v, list) else json.dumps(v, ensure_ascii=False)) for k, v in data.items()) + "}\n"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text, encoding="utf-8")
    tally = collections.Counter((b["district"], b["kind"]) for b in out)
    print(f"{len(junctions)} junctions, {len(roads)} roads, {len(out)} buildings, {len(spaces)} spaces, "
          f"{sum(len(r['props']) for r in roads)} damageable props, {len(text) / 1e6:.1f} MB")
    for key, _ in DISTRICTS:
        print(f"  {key}: " + ", ".join(f"{n} {k}" for (d, k), n in sorted(tally.items()) if d == key))


if __name__ == "__main__":
    main()
