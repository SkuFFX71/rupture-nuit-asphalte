"""Compile Lambert-93 RPG polygons into streamed game tiles (NumPy and Shapely 2)."""
from argparse import ArgumentParser
from collections import defaultdict
from gzip import compress, decompress
import json
import math
from pathlib import Path

import numpy as np
from shapely import contains_xy, make_valid
from shapely.geometry import Polygon, box, shape


CELL = 4
CULTURES = {
    'ble': {'BTH', 'BTP', 'BDH', 'BDP'},
    'mais': {'MIS', 'MIE', 'MID'},
    'colza': {'CZH', 'CZP'},
    'tournesol': {'TRN'},
    'orge': {'ORH', 'ORP'},
    'prairie': {'PPH', 'PTR'},
    'paturage': {'SPH', 'SPL'},
    'sol-nu': {'SNU'},
    'vigne': {'VRC'},
    'verger': {'VRG', 'PRU', 'PWT'},
    'jardin': set(),
    'friche': {'JAC'},
    'zone-humide': set(),
    'bordure': {'BOR', 'BTA', 'BFS'},
    'soja': {'SOJ'},
    'fourrage': {'TRE', 'FVL', 'MLG'},
}
KINDS = ['procedural', *CULTURES]
BY_CODE = {code: KINDS.index(kind) + 1 for kind, codes in CULTURES.items() for code in codes}


def polygons(geometry):
    if geometry.is_empty:
        return
    if geometry.geom_type == 'Polygon':
        yield geometry
    elif geometry.geom_type in {'MultiPolygon', 'GeometryCollection'}:
        for part in geometry.geoms:
            yield from polygons(part)


def rows_angle(polygon):
    corners = list(polygon.minimum_rotated_rectangle.exterior.coords)
    dx, dz = max(((b[0] - a[0], b[1] - a[1]) for a, b in zip(corners, corners[1:])),
                 key=lambda edge: edge[0] ** 2 + edge[1] ** 2)
    return round(math.atan2(dz, dx) % math.pi * 256 / math.pi) % 256


def encode_rings(polygon, left, bottom):
    return [[[round((x - left) * 4), round((z - bottom) * 4)] for x, z in ring.coords]
            for ring in (polygon.exterior, *polygon.interiors)]


def read_parcels(inputs):
    parcels = {}
    for path in inputs:
        data = json.loads(path.read_text(encoding='utf-8'))
        if not data.get('crs', {}).get('properties', {}).get('name', '').endswith('2154'):
            raise ValueError(f'{path}: expected an explicit EPSG:2154 CRS')
        for feature in data['features']:
            if not feature['geometry']:
                continue
            props = feature['properties']
            number = str(props['id_parcel'])
            if number not in parcels:
                geometry = make_valid(shape(feature['geometry']))
                parcels[number] = (props['code_cultu'], geometry)
    return parcels


def write_tile(output, key, bounds, parts, road_scale):
    west = math.floor(min(p.bounds[0] for _, _, p in parts) / CELL) * CELL
    south = math.floor(min(p.bounds[1] for _, _, p in parts) / CELL) * CELL
    east = math.ceil(max(p.bounds[2] for _, _, p in parts) / CELL) * CELL
    north = math.ceil(max(p.bounds[3] for _, _, p in parts) / CELL) * CELL
    width, height = (east - west) // CELL, (north - south) // CELL
    mask = np.zeros((height, width, 2), dtype=np.uint8)
    xx = west + (np.arange(width) + .5) * CELL
    zz = south + (np.arange(height) + .5) * CELL
    def rasterize(polygon, value):
        x1, z1, x2, z2 = polygon.bounds
        i = slice(max(0, math.floor((x1 - west) / CELL)), math.ceil((x2 - west) / CELL))
        j = slice(max(0, math.floor((z1 - south) / CELL)), math.ceil((z2 - south) / CELL))
        if x2 <= west or z2 <= south or x1 >= east or z1 >= north:
            return
        cells = contains_xy(polygon, xx[None, i], zz[j, None])
        mask[j, i][cells] = value

    records = []
    for (number, code, angle), _, polygon in parts:
        if polygon.area < .01:
            continue
        kind = BY_CODE.get(code, 1)
        rasterize(polygon, (kind, angle))
        records.append([number, code, kind, angle, round(polygon.area, 2), encode_rings(polygon, *bounds[:2])])
    water = output.parent / 'water' / f'{key}.json.gz'
    if water.is_file():
        for rings in json.loads(decompress(water.read_bytes())):
            coords = [[(bounds[0] + x / road_scale, bounds[1] + z / road_scale) for x, z in ring] for ring in rings]
            if coords and len(coords[0]) >= 3:
                rasterize(Polygon(coords[0], [ring for ring in coords[1:] if len(ring) >= 3]), (0, 0))
    (output / f'{key}.bin.gz').write_bytes(compress(mask.tobytes(), mtime=0))
    (output / f'{key}.json.gz').write_bytes(compress(json.dumps(records, separators=(',', ':')).encode(), mtime=0))
    return {'origin': [west - bounds[0], south - bounds[1]], 'width': width, 'height': height,
            'parts': len(records), 'pixels': int(np.count_nonzero(mask[:, :, 0]))}


def build(inputs, data, year):
    config = json.loads((data / 'manifest.json').read_text(encoding='utf-8'))
    ox, oz = config['origin']
    size = config['tileSize']
    if size % CELL:
        raise ValueError('The parcel raster step must divide the tile size')
    parcels = read_parcels(inputs)
    by_tile = defaultdict(list)
    for number, (code, geometry) in sorted(parcels.items()):
        for polygon in polygons(geometry):
            xmin, zmin, xmax, zmax = polygon.bounds
            angle = rows_angle(polygon)
            for j in range(math.floor((zmin - oz) / size), math.ceil((zmax - oz) / size)):
                for i in range(math.floor((xmin - ox) / size), math.ceil((xmax - ox) / size)):
                    key = f'{i}_{j}'
                    if key not in config['tiles']:
                        continue
                    left, bottom = ox + i * size, oz + j * size
                    bounds = (left, bottom, left + size, bottom + size)
                    for part in polygons(polygon.intersection(box(*bounds))):
                        by_tile[key].append(((number, code, angle), bounds, part))
    if not by_tile:
        raise ValueError('No parcels intersect the game map')
    output = data / 'parcels'
    output.mkdir(exist_ok=True)
    tiles = {key: write_tile(output, key, parts[0][1], parts, config['scale']) for key, parts in sorted(by_tile.items())}
    manifest = {'version': 1, 'source': 'IGN / ASP – Registre parcellaire graphique', 'year': year,
                'license': 'Licence Ouverte 2.0', 'cell': CELL, 'kinds': KINDS,
                'parcels': len({record[0][0] for parts in by_tile.values() for record in parts}), 'tiles': tiles}
    (output / 'manifest.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f"{manifest['parcels']} parcels in {len(tiles)} tiles")


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--data', type=Path, default=Path(__file__).resolve().parents[1] / 'bfc/data')
    parser.add_argument('--year', type=int, required=True)
    parser.add_argument('inputs', type=Path, nargs='+')
    args = parser.parse_args()
    build(args.inputs, args.data, args.year)
