"""Import mapped traffic controls and assign vehicle heads to game-road approaches."""
import argparse
from collections import Counter, defaultdict
from functools import lru_cache
import gzip
import json
import math
from pathlib import Path
import re
import struct
import sys


parser = argparse.ArgumentParser()
parser.add_argument("data", type=Path)
parser.add_argument("inputs", type=Path)
parser.add_argument("--libraries", type=Path)
args = parser.parse_args()
if args.libraries:
    sys.path.insert(0, str(args.libraries.resolve()))

import osmium
from pyproj import Transformer
from shapely import LineString, Point, Polygon, STRtree


VEHICLE_ROADS = {
    "motorway", "trunk", "primary", "secondary", "tertiary", "unclassified",
    "residential", "living_street", "service", "road",
}
SPEEDS = {20, 30, 40, 50, 70, 80, 90, 110, 130}
SIGN_CODES = {
    "AB4": "stop", "AB3A": "yield", "B1": "no_entry", "AB6": "priority",
    "C207": "motorway", "C208": "motorway_end", "B21F": "roundabout",
    "A1A": "bend_right", "A1B": "bend_left", "AK5": "work_warning",
    "B30": "zone_30", "B51": "zone_end_30", "B31": "restrictions_end",
    "J4": "j4", "J5": "j5", "J11": "j11", "J12": "j12", "J14A": "j14a", "J14B": "j14b",
}
BEARINGS = {"N": 0, "NE": 45, "E": 90, "SE": 135, "S": 180, "SW": 225, "W": 270, "NW": 315}
MAKING_SIGN = re.compile(r"(?<![A-Z0-9])(?:FR:)?([A-Z]{1,2}\d{1,3}[A-Z0-9]*)")
SPEED_VALUE = re.compile(r"B14[ _-]*[\[(]?(\d+)\b")
RECORD = struct.Struct("<4H4B")


def sign_types(tags):
    highway = tags.get("highway")
    type_ = tags.get("traffic_sign", "").upper()
    kinds = {{"stop": "stop", "give_way": "yield"}[highway]} if highway in ("stop", "give_way") else set()
    if type_ == "STOP":
        kinds.add("stop")
    for code in MAKING_SIGN.findall(type_):
        if code in SIGN_CODES:
            kinds.add(SIGN_CODES[code])
    if "B14" in type_ or type_ == "MAXSPEED":
        # Multiple plate values often have vehicle restrictions or supplementary panels.
        # With only the main plate available, draw the first signed number.
        match = SPEED_VALUE.search(type_)
        raw = match.group(1) if match else tags.get("maxspeed", "")
        if raw.isdecimal() and int(raw) in SPEEDS:
            kinds.add(f"speed_{int(raw)}")
    end = re.search(r"B33[ _-]*[\[(]?(\d+)\b", type_)
    if end and int(end.group(1)) in SPEEDS:
        kinds.add(f"end_speed_{end.group(1)}")
    name = tags.get("name", "").strip()
    if name and (type_ == "CITY_LIMIT" or re.search(r"\bEB10\b", type_)):
        kinds.add("town_in")
    if name and re.search(r"\bEB20\b", type_):
        kinds.add("town_out")
    if (type_ in ("DESTINATION", "DIRECTION") and tags.get("destination")):
        kinds.add("destination")
    return kinds


def facing(value):
    if value.upper() in BEARINGS:
        return math.radians(BEARINGS[value.upper()])
    try:
        number = float(value)
        return math.radians(number) if 0 <= number <= 360 else None
    except ValueError:
        return None


def angles_unique(approaches):
    result = []
    for approach in sorted(approaches, key=lambda item: (item[2], item[1])):
        if not any(math.cos(approach[1] - item[1]) > .97 for item in result):
            result.append(approach)
    return result


def import_osm(manifest):
    projection = Transformer.from_crs(4326, 2154, always_xy=True)
    ox, oz = manifest["origin"]
    area = STRtree([Polygon(ring) for ring in manifest["outline"]])
    nodes, seen_ways, unsupported, inventory = {}, set(), Counter(), Counter()
    approaches = defaultdict(list)

    for extract in ("bourgogne", "franche-comte"):
        source = args.inputs / f"{extract}.osm.pbf"
        filter_ = osmium.filter.KeyFilter("highway", "traffic_sign", "crossing")
        for entity in osmium.FileProcessor(str(source)).with_locations("flex_mem").with_filter(filter_):
            tags = entity.tags
            highway = tags.get("highway")
            if entity.is_node():
                if entity.id in nodes:
                    continue
                kinds = sign_types(tags)
                signal = highway == "traffic_signals"
                crossing = tags.get("crossing") == "traffic_signals" or tags.get("traffic_signals") == "pedestrian_crossing"
                signal_type = tags.get("traffic_signals", "")
                if not (kinds or signal or crossing or tags.get("traffic_sign")):
                    continue
                x, z = projection.transform(entity.lon, entity.lat)
                point = Point(x - ox, z - oz)
                if len(area.query(point, predicate="covered_by")) == 0:
                    continue
                if not kinds and tags.get("traffic_sign"):
                    unsupported[tags.get("traffic_sign").upper()] += 1
                for kind in kinds:
                    inventory[kind] += 1
                data = dict(tags)
                data.update({"kinds": kinds, "point": point, "signal": signal, "crossing": crossing})
                nodes[entity.id] = data
                if signal:
                    inventory["mapped_signal"] += 1
                if crossing and not signal:
                    inventory["mapped_signal_crossing"] += 1
                if signal_type in {"blink_mode", "blinker", "tram_priority", "give_way", "speed_control", "r_11v_récompense"}:
                    data["special"] = True
                continue

            if not entity.is_way() or entity.id in seen_ways:
                continue
            if not highway or highway.removesuffix("_link") not in VEHICLE_ROADS:
                continue
            if tags.get("tunnel") not in (None, "no") or tags.get("access") in ("no", "private"):
                continue
            refs = entity.nodes
            hits = [(i, nodes[n.ref], n.ref) for i, n in enumerate(refs) if n.ref in nodes]
            if not hits:
                continue
            seen_ways.add(entity.id)
            one_way = tags.get("oneway", "yes" if tags.get("junction") == "roundabout" or highway.startswith("motorway") else "no")
            for i, data, node_id in hits:
                for direction, step in (("forward", -1), ("backward", 1)):
                    if (direction == "forward" and one_way == "-1" or
                        direction == "backward" and one_way in ("yes", "1", "true")):
                        continue
                    if not 0 <= i + step < len(refs):
                        continue
                    other = refs[i + step]
                    if not other.location.valid():
                        continue
                    x, z = projection.transform(other.lon, other.lat)
                    point = data["point"]
                    dx, dz = point.x - (x - ox), point.y - (z - oz)
                    if math.hypot(dx, dz) < .45:
                        continue
                    # Distance along the source way toward the next endpoint.
                    ahead = len(refs) - 1 - i if step == -1 else i
                    approaches[node_id].append((direction, math.atan2(dx, dz), ahead))
        print(extract, len(nodes), "traffic points and", len(approaches), "road matches", flush=True)
    return nodes, approaches, inventory, unsupported


class Roads:
    def __init__(self, manifest):
        self.size = manifest["tileSize"]
        self.scale = manifest["scale"]
        self.header = 8 + 2 * (manifest["grid"] + 1) ** 2

    def tile(self, x, z):
        return math.floor(x / self.size), math.floor(z / self.size)

    @lru_cache(maxsize=12)
    def read(self, i, j):
        path = args.data / "tiles" / f"{i}_{j}.bin.gz"
        lines, attributes = [], []
        if path.is_file():
            for a, b, c, d, kind, width, surface, flags in RECORD.iter_unpack(gzip.decompress(path.read_bytes())[self.header:]):
                if kind > 7 or flags & 6 or (a, b) == (c, d):
                    continue
                x, z = i * self.size, j * self.size
                lines.append(LineString(((x + a/self.scale, z + b/self.scale), (x + c/self.scale, z + d/self.scale))))
                width = width * .1
                if not flags & 8:
                    width += min(width * .14, 1.1)
                attributes.append((width, math.atan2(c-a, d-b)))
        return lines, attributes, STRtree(lines)

    def near(self, query, radius):
        left, bottom = self.tile(query.x-radius, query.y-radius)
        right, top = self.tile(query.x+radius, query.y+radius)
        for i in range(left, right+1):
            for j in range(bottom, top+1):
                lines, attrs, index = self.read(i, j)
                for k in index.query(query, predicate="dwithin", distance=radius):
                    yield lines[k], *attrs[k]

    def locate(self, point, heading=None):
        options = []
        for line, width, axis in self.near(point, 22):
            skew = 0 if heading is None else 1 - abs(math.cos(heading - axis))
            if skew > .21:
                continue
            distance = line.distance(point)
            if distance <= (15 if heading is None else 9):
                options.append((distance + skew * 12, line, width, axis))
        if not options:
            return None
        _, line, width, axis = min(options, key=lambda value: value[0])
        return line.interpolate(line.project(point)), width, axis

    def gap(self, point):
        return min((line.distance(point) - width * .5 for line, width, _ in self.near(point, 15)), default=math.inf)

    def pole(self, point, heading, setbacks, preserve=False, min_gap=.66):
        location = self.locate(point, heading)
        if location is None:
            return None
        anchor, width, _ = location
        if preserve and min_gap <= self.gap(point) <= 8:
            return point
        dx, dz = math.sin(heading), math.cos(heading)
        for setback in setbacks:
            for side in (1, -1):
                for clear in (min_gap+.28, min_gap+.96, min_gap+1.84):
                    offset = side * (width * .5 + clear)
                    pos = Point(anchor.x-dx*setback+dz*offset, anchor.y-dz*setback-dx*offset)
                    if self.gap(pos) >= min_gap:
                        return pos
        return None


def directions(data, known, is_signal):
    field = ("traffic_signals:direction" if is_signal else "traffic_sign:direction")
    direction = data.get(field, data.get("direction", ""))
    bearing = facing(direction)
    if direction in ("forward", "backward"):
        choices = [item for item in known if item[0] == direction]
    elif bearing is not None:
        heading = bearing + math.pi
        choices = [item for item in known if math.cos(item[1]-heading) > .84]
        if not choices and not is_signal:
            choices = [("", heading, 0)]
    else:
        choices = known
    picks = angles_unique(choices)
    if is_signal or direction == "both" or data.get("stop") == "all":
        return [item[1] for item in picks]
    if len(picks) == 1:
        return [picks[0][1]]
    if len(picks) > 1 and picks[0][2] < picks[1][2] and picks[0][2] <= 3:
        return [picks[0][1]]
    return []


def grouped_lights(heads, nodes):
    anchors = {ident: nodes[ident]["point"] for ident, _, _, _ in heads}
    ids = sorted(anchors)
    points = [anchors[ident] for ident in ids]
    spatial = STRtree(points)
    groups, order = {}, defaultdict(list)
    # Nearby, separately mapped stop lines are assigned the same signal group.
    for i, root in enumerate(ids):
        if root in groups:
            continue
        for j in spatial.query(points[i], predicate="dwithin", distance=25):
            node = ids[j]
            if node not in groups:
                groups[node] = root
    for head in heads:
        order[groups[head[0]]].append(head)
    for group, items in order.items():
        axes, assigned = [], []
        for ident, position, heading, source in items:
            phase = next((i for i, axis in enumerate(axes) if abs(math.cos(axis-heading)) > .90), len(axes))
            if phase == len(axes):
                axes.append(heading)
            assigned.append((ident, position, heading, phase, source))
        for ident, position, heading, phase, source in assigned:
            yield ident, position, heading, group, phase, max(2, len(axes)), source


def main():
    manifest = json.loads((args.data / "manifest.json").read_text(encoding="utf8"))
    nodes, incoming, inventory, unsupported = import_osm(manifest)
    roads = Roads(manifest)
    bundles = defaultdict(lambda: {"lights": [], "signs": [], "panels": []})
    lamps, misses, represented = [], Counter(), Counter()
    counts = Counter()

    def local(point):
        i, j = roads.tile(point.x, point.y)
        return f"{i}_{j}", round(point.x - i*roads.size, 2), round(point.y - j*roads.size, 2)

    signals = [data["point"] for data in nodes.values() if data["signal"] and not data.get("special")]
    signal_index = STRtree(signals)
    by_tile = sorted(nodes, key=lambda ident: (roads.tile(nodes[ident]["point"].x, nodes[ident]["point"].y), ident))
    for ident in by_tile:
        data, known = nodes[ident], incoming[ident]
        point = data["point"]
        crossing_only = not data["signal"] and data["crossing"]
        has_lights = data["signal"] or crossing_only
        if has_lights and not data.get("special") and (not crossing_only or len(signal_index.query(point, predicate="dwithin", distance=17)) == 0):
            headings = directions(data, known, True)
            for heading in headings:
                setback = (6., 9., 12., 16.) if len(angles_unique(known)) > 2 else (1.25, 3., 6.)
                pole = roads.pole(point, heading, setback)
                if pole and local(pole)[0] in manifest["tiles"]:
                    lamps.append((ident, pole, heading, "crossing" if crossing_only else "signal"))
            if not headings:
                misses["no_vehicle_approach"] += 1

        kinds = data["kinds"]
        if not kinds:
            continue
        sign_directions = directions(data, known, False)
        if not sign_directions and not known:
            nearby = roads.locate(point)
            if nearby:
                projected, _, axis = nearby
                # A detached roadside sign without a bearing faces against traffic
                # from the near lane, on the recorded side of the road.
                side = (point.x-projected.x)*math.cos(axis) - (point.y-projected.y)*math.sin(axis)
                if abs(side) > .7:
                    sign_directions = [axis if side > 0 else axis+math.pi]
        if not sign_directions:
            misses["sign_without_approach"] += 1
            continue
        for heading in sign_directions:
            has_panel = bool(kinds & {"town_in", "town_out", "destination"})
            pole = roads.pole(point, heading, (0., 2.5, 5.5), preserve=True, min_gap=2.15 if has_panel else .66)
            if not pole:
                misses["sign_without_clear_shoulder"] += 1
                continue
            tile, x, z = local(pole)
            if tile not in manifest["tiles"]:
                continue
            yaw = round(math.remainder(heading+math.pi, math.tau), 5)
            controls = bundles[tile]
            height_index = 0
            for kind in sorted(kinds):
                if kind in ("town_in", "town_out", "destination"):
                    names = ([data["name"]] if kind != "destination" else
                             [piece.strip() for piece in data["destination"].split(";") if piece.strip()][:4])
                    if not names:
                        continue
                    style = kind if kind != "destination" else "white"
                    arrow = data.get("destination:direction", "")
                    controls["panels"].append([x,z,yaw,style,arrow,"",names,"traffic",None,ident])
                else:
                    controls["signs"].append([x,z,yaw,kind,ident,height_index])
                    height_index += 1
                counts[kind] += 1
                represented[(ident, kind)] = 1

    light_nodes = set()
    phase_groups = set()
    poles_seen = set()
    for ident, pole, heading, group, phase, phases, source in grouped_lights(lamps, nodes):
        tile, x, z = local(pole)
        key = (tile, round(x/2), round(z/2), round(math.remainder(heading, math.tau)*4))
        if key in poles_seen:
            continue
        poles_seen.add(key)
        yaw = round(math.remainder(heading+math.pi, math.tau), 5)
        bundles[tile]["lights"].append([x,z,yaw,group,phase,phases,ident])
        light_nodes.add(ident)
        phase_groups.add(group)

    output = args.data / "traffic"
    output.mkdir(exist_ok=True)
    tiles = {}
    for tile, data in sorted(bundles.items()):
        tiles[tile] = [len(data[key]) for key in ("lights", "signs", "panels")]
        (output / (tile + ".json.gz")).write_bytes(gzip.compress(
            json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode("utf8"), mtime=0))
    stats = {"inventory": dict(inventory), "placedSigns": dict(counts), "representedSigns": len(represented),
             "lightHeads": sum(row[0] for row in tiles.values()), "representedLightNodes": len(light_nodes),
             "signalGroups": len(phase_groups), "unmatched": dict(misses), "unsupported": unsupported.most_common(30)}
    (output / "manifest.json").write_text(json.dumps(
        {"source": "OpenStreetMap (Geofabrik)", "license": "ODbL 1.0", "tiles": tiles, "coverage": stats},
        ensure_ascii=False, separators=(",", ":")), encoding="utf8")
    print(json.dumps(stats, ensure_ascii=False), flush=True)


if __name__ == "__main__":
    main()
