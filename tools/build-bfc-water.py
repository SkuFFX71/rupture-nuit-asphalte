"""Fill regional water gaps from Geofabrik OSM extracts. Existing IGN tiles take priority.

Requires osmium, pyproj, NumPy and Shapely 2. Example:
    python tools/build-bfc-water.py bourgogne.osm.pbf franche-comte.osm.pbf
"""

from argparse import ArgumentParser
from collections import defaultdict
import gzip
import json
import math
from pathlib import Path

import numpy as np
import osmium
from pyproj import Transformer
from shapely import contains_xy, make_valid
from shapely.geometry import Polygon, box
from shapely.ops import unary_union


WATERWAYS = {'riverbank', 'dock', 'canal', 'river', 'stream'}


def polygons(shape):
    if shape.geom_type == 'Polygon' and not shape.is_empty:
        yield shape
    elif hasattr(shape, 'geoms'):
        for part in shape.geoms:
            yield from polygons(part)


def projected_ring(ring, project, origin):
    coords = [(node.lon, node.lat) for node in ring if node.location.valid()]
    if len(coords) < 4:
        return []
    x, z = project.transform(*map(list, zip(*coords)))
    return [(a - origin[0], b - origin[1]) for a, b in zip(x, z)]


def dry_woods(path, parts, ox, oz, side, cell):
    if not path.is_file():
        return 0
    raw = gzip.decompress(path.read_bytes())
    mask = np.frombuffer(raw, dtype=np.uint8).reshape(side, side).copy()
    centers = (np.arange(side) + .5) * cell
    before = np.count_nonzero(mask)
    for p in parts:
        x, z, east, north = p.bounds
        a, b = max(0, math.floor((x - ox) / cell)), max(0, math.floor((z - oz) / cell))
        q = mask[b:math.ceil((north - oz) / cell), a:math.ceil((east - ox) / cell)]
        xx = ox + centers[None, a:a + q.shape[1]]
        zz = oz + centers[b:b + q.shape[0], None]
        q[contains_xy(p, xx, zz)] = 0
    after = np.count_nonzero(mask)
    if before != after:
        path.write_bytes(gzip.compress(mask.tobytes(), mtime=0))
    return int(before - after)


def build(data, inputs):
    manifest_path = data / 'manifest.json'
    manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
    forest_path = data / 'forest/manifest.json'
    forest = json.loads(forest_path.read_text(encoding='utf-8'))
    size, scale = manifest['tileSize'], manifest['scale']
    step = size / manifest['grid'] * 2
    existing = manifest.get('waterTiles', {})
    ignore = set(existing) - set(manifest.get('osmWaterTiles', []))
    origins = manifest['origin']
    boundary = unary_union([make_valid(Polygon(ring)) for ring in manifest['outline']])
    projection = Transformer.from_crs(4326, 2154, always_xy=True)
    tiles, seen = defaultdict(list), set()
    tile_bounds = {}
    for key in manifest['tiles']:
        if key in ignore:
            continue
        x, z = (int(n) * size for n in key.split('_'))
        bounds = box(x, z, x + size, z + size)
        tile_bounds[key] = bounds.intersection(boundary)
    for path in inputs:
        processor = (osmium.FileProcessor(str(path)).with_locations('flex_mem').with_areas()
                     .with_filter(osmium.filter.EntityFilter(osmium.osm.AREA))
                     .with_filter(osmium.filter.KeyFilter('natural', 'landuse', 'waterway')))
        for area in processor:
            tags = area.tags
            if area.id in seen or (tags.get('natural') != 'water' and tags.get('landuse') not in {'reservoir', 'basin'}
                                   and tags.get('waterway') not in WATERWAYS):
                continue
            seen.add(area.id)
            for exterior in area.outer_rings():
                outer = projected_ring(exterior, projection, origins)
                if not outer:
                    continue
                holes = [coords for inner in area.inner_rings(exterior)
                         if (coords := projected_ring(inner, projection, origins))]
                poly = Polygon(outer, holes)
                if not poly.is_valid:
                    poly = make_valid(poly)
                west, south, east, north = poly.bounds
                candidates = [(f'{i}_{j}', i * size, j * size)
                              for j in range(math.floor(south / size), math.ceil(north / size))
                              for i in range(math.floor(west / size), math.ceil(east / size))]
                for key, ox, oz in candidates:
                    if key not in tile_bounds:
                        continue
                    clipped = poly.intersection(tile_bounds[key])
                    tiles[key].extend(p for p in polygons(clipped) if p.area >= 10)
        print(path.name, len(tiles), 'water tiles so far', flush=True)
    seen_tiles = []
    total = cleared = 0
    folder = data / 'water'
    folder.mkdir(exist_ok=True)
    for key, items in sorted(tiles.items()):
        if not items:
            continue
        ox, oz = (int(a) * size for a in key.split('_'))
        shapes = list(polygons(unary_union(items)))
        result = []
        for shape in shapes:
            west, south, east, north = shape.bounds
            for j in range(math.floor((south - oz) / step), math.ceil((north - oz) / step)):
                for i in range(math.floor((west - ox) / step), math.ceil((east - ox) / step)):
                    x, z = ox + i * step, oz + j * step
                    clip = shape.intersection(box(x, z, x + step, z + step))
                    for part in polygons(clip.simplify(.3, preserve_topology=True)):
                        rings = []
                        for ring in (part.exterior, *part.interiors):
                            coords = [(round((a - ox) * scale), round((b - oz) * scale)) for a, b in list(ring.coords)[:-1]]
                            if len(set(coords)) >= 3:
                                rings.append(coords)
                            elif not rings:
                                break
                        if rings and part.area >= 1:
                            result.append(rings)
        if not result:
            continue
        (folder / f'{key}.json.gz').write_bytes(gzip.compress(json.dumps(result, separators=(',', ':')).encode(), mtime=0))
        existing[key] = len(result)
        seen_tiles.append(key)
        total += len(shapes)
        removed = dry_woods(data / f'forest/{key}.bin.gz', shapes, ox, oz, forest['side'], forest['cell'])
        if removed and key in forest['tiles']:
            forest['tiles'][key] -= removed
        cleared += removed
    manifest['waterTiles'] = existing
    manifest['osmWaterTiles'] = seen_tiles
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, separators=(',', ':')), encoding='utf-8')
    forest['areaKm2'] = round(sum(forest['tiles'].values()) * forest['cell'] ** 2 / 1_000_000, 1)
    forest_path.write_text(json.dumps(forest, ensure_ascii=False, separators=(',', ':')), encoding='utf-8')
    print(f'{total} water shapes across {len(seen_tiles)} OSM tiles; {cleared} woodland cells removed from water.')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--data', type=Path, default=Path(__file__).resolve().parents[1] / 'bfc/data')
    parser.add_argument('inputs', type=Path, nargs='+')
    args = parser.parse_args()
    build(args.data, args.inputs)
