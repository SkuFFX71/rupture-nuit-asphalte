"""Build drivable layers at grade separations marked in the regional road graph."""
import argparse
from collections import defaultdict
from dataclasses import dataclass
import gzip
import json
import math
from pathlib import Path
import struct
import sys


parser = argparse.ArgumentParser()
parser.add_argument("data", type=Path)
parser.add_argument("--libraries", type=Path)
args = parser.parse_args()
if args.libraries:
    sys.path.insert(0, str(args.libraries.resolve()))
from shapely import LineString, STRtree


RECORD = struct.Struct("<4H4B")
APPROACH = 150
# Rounded differences between BD TOPO road axes at the two measured crossings.
REFERENCE = [((31171.11, 1805.62), 6.57), ((-11015.27, -35770.07), 6.0)]


@dataclass(frozen=True)
class Segment:
    tile: str
    index: int
    a: tuple
    b: tuple
    kind: int
    width: float
    flags: int

    @property
    def length(self):
        return math.dist(self.a, self.b)


def crossings(segments):
    lines = [LineString((row.a, row.b)) for row in segments]
    index = STRtree(lines)
    endpoints = defaultdict(list)
    for row in segments:
        endpoints[row.a].append(row)
        endpoints[row.b].append(row)

    def continues_across(edge, pivot):
        end = edge.b if edge.a == pivot else edge.a
        dx, dz = (b-a for a,b in zip(pivot,end))
        for other in endpoints[pivot]:
            if other is edge or other.kind != edge.kind or (other.flags ^ edge.flags) & 1:
                continue
            end = other.b if other.a == pivot else other.a
            u,v = (b-a for a,b in zip(pivot,end))
            if (dx*u+dz*v)/(edge.length*other.length)<-.78:
                return True
        return False

    for i, upper in enumerate(segments):
        if not upper.flags & 1:
            continue
        hits = []
        for j in index.query(lines[i], predicate="intersects"):
            lower = segments[j]
            if lower.flags & 1 or min(upper.kind, lower.kind) != 0:
                continue
            shared = next((point for point in (upper.a,upper.b) if point in (lower.a,lower.b)),None)
            if shared and not (continues_across(upper,shared) and continues_across(lower,shared)):
                continue
            point = lines[i].intersection(lines[j])
            if point.geom_type != "Point":
                continue
            ax, az = (b-a for a, b in zip(upper.a, upper.b))
            bx, bz = (b-a for a, b in zip(lower.a, lower.b))
            sine = abs(ax*bz-az*bx)/(upper.length*lower.length)
            if sine < .28:
                continue
            along = lines[i].project(point)
            margin = lower.width*.5/sine + 3.5
            reference = next((height for coord,height in REFERENCE if math.dist((point.x,point.y),coord)<90), 6.)
            hits.append((along-margin, along+margin, reference, lower.kind == 0))
        if hits:
            yield upper, min(hit[0] for hit in hits), max(hit[1] for hit in hits), max(hit[2] for hit in hits), sum(hit[3] for hit in hits),len(hits)


def route_outward(edge, forward, graph, length):
    station = edge.b if forward else edge.a
    before = edge.a if forward else edge.b
    seen = {edge}
    found = []
    distance = 0
    while distance < length:
        dx, dz = (b-a for a,b in zip(before,station))
        scale = math.hypot(dx,dz)
        options = []
        for other in graph.get(station, []):
            if other in seen or other.kind != edge.kind:
                continue
            to = other.b if station == other.a else other.a
            u,v = (b-a for a,b in zip(station,to))
            dot = (dx*u+dz*v)/(scale*other.length)
            if dot >= .72:
                options.append((dot, other, to))
        if not options:
            break
        _, other, to = max(options, key=lambda item: item[0])
        found.append((other, station == other.a, distance))
        distance += other.length
        seen.add(other)
        before,station = station,to
    return distance, found


def smooth(value):
    u = max(0., min(1., value))
    return u*u*(3.-2.*u)


def profile(distance, start, end, height):
    if distance < start:
        return height * smooth(1.-(start-distance)/APPROACH)
    if distance > end:
        return height * smooth(1.-(distance-end)/APPROACH)
    return height


def build():
    config = json.loads((args.data/"manifest.json").read_text(encoding="utf8"))
    size, scale = config["tileSize"], config["scale"]
    header = 8+2*(config["grid"]+1)**2
    graph, candidates = defaultdict(list), []
    for tile in sorted(config["tiles"]):
        ix,iz = map(int,tile.split("_"))
        ox,oz = ix*size,iz*size
        raw = gzip.decompress((args.data/"tiles"/(tile+".bin.gz")).read_bytes())
        roads = []
        for i,(ax,az,bx,bz,kind,width,surface,flags) in enumerate(RECORD.iter_unpack(raw[header:])):
            if kind > 7 or (ax,az)==(bx,bz) or flags&6:
                continue
            a,b = (ox+ax/scale, oz+az/scale), (ox+bx/scale, oz+bz/scale)
            width *= .1
            if not flags & 8:
                width += min(width*.14,1.1)
            roads.append(Segment(tile,i,a,b,kind,width,flags))
        # Crossing searches stay local while the approach graph connects neighbouring tiles.
        if not any(row.kind==0 for row in roads):
            continue
        candidates.extend(crossings(roads))
        for road in roads:
            if road.kind <= 5:
                graph[road.a].append(road)
                graph[road.b].append(road)
    print(len(candidates), "marked crossing spans", flush=True)
    plans = defaultdict(list)
    used, motorway_crosses, under_crosses = 0,0,0
    for edge,start,end,height,motorway,hits in candidates:
        before_length, before = route_outward(edge,False,graph,APPROACH+max(0,-start))
        after_length, after = route_outward(edge,True,graph,APPROACH+max(0,end-edge.length))
        if before_length < max(0,APPROACH-start)-.01 or after_length < max(0,end+APPROACH-edge.length)-.01:
            continue
        plans[edge].append((0.,1.,start,end,height))
        for row,forward,distance in before:
            base = -distance if forward else -distance-row.length
            plans[row].append((base,-1. if forward else 1.,start,end,height))
        for row,forward,distance in after:
            base = edge.length+distance+(0 if forward else row.length)
            plans[row].append((base,1. if forward else -1.,start,end,height))
        used+=1
        motorway_crosses+=motorway
        under_crosses+=hits

    tiles = defaultdict(list)
    for row, profiles in plans.items():
        spans = max(1,math.ceil(row.length/3))
        offset = [round(max(profile(base+direction*row.length*i/spans,start,end,height)
                            for base,direction,start,end,height in profiles),3)
                  for i in range(spans+1)]
        if max(offset) > .005:
            tiles[row.tile].append([row.index, offset])
    output = args.data/"bridges"
    output.mkdir(exist_ok=True)
    counts = {}
    for tile,rows in sorted(tiles.items()):
        counts[tile] = len(rows)
        source = json.dumps(sorted(rows),separators=(",",":")).encode()
        (output/(tile+".json.gz")).write_bytes(gzip.compress(source,mtime=0))
    stats={"tiles":counts,"spans":used,"candidates":len(candidates),
           "motorwayCrossings":motorway_crosses,"crossings":under_crosses}
    (output/"manifest.json").write_text(json.dumps(stats,separators=(",",":")),encoding="utf8")
    print({k:v for k,v in stats.items() if k!="tiles"},len(counts),"tiles",flush=True)


if __name__=="__main__":
    build()
