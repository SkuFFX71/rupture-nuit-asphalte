"""Land use for the Unreal regional map: real woods and declared crops, per 4 km sector.

Sources (already in bfc/data):
 - forest/<tile>.bin.gz: OSM woods, 1 byte per 8 m cell (0 open, 1 mixed, 2 broadleaf, 3 conifer),
   rows south to north, west to east, 1000 x 1000 per 8 km tile.
 - parcels/<tile>.bin.gz: RPG 2024 (IGN / ASP) crop mask, 2 bytes per 4 m cell (kind from 1, row angle
   in pi/256), rows south to north, placed at the tile's 'origin' with 'width' x 'height' cells.

Output: Content/RuptureRegion/<x>_<y>.land, next to the .rup sectors (same keys, east/north / 4000 m):
 u32 raw size, then zlib of:
  'LND1', u32 flags (1 forest, 2 crops),
  forest: 500 x 500 bytes (8 m), crops: 1000 x 1000 kind bytes then 1000 x 1000 angle bytes (4 m).
Crop kinds keep the parcels manifest order (1 procedural, 2 ble, 3 mais, 4 colza, 5 tournesol, ...).

Usage: python build-region-land.py [repo root]
"""
import gzip
import json
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

TILE, CHUNK = 8000, 4000


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parents[2])
    data, out = root / 'bfc' / 'data', root / 'unreal' / 'Content' / 'RuptureRegion'
    index = json.loads((out / 'index.json').read_text(encoding='utf-8'))
    chunks = {(c['x'], c['z']) for c in index['chunks']}
    parcels = json.loads((data / 'parcels' / 'manifest.json').read_text(encoding='utf-8'))
    forest_cache, crop_cache = {}, {}

    def forest(tile):
        if tile not in forest_cache:
            f = data / 'forest' / f'{tile}.bin.gz'
            forest_cache[tile] = np.frombuffer(gzip.open(f).read(), np.uint8).reshape(1000, 1000) if f.exists() else None
        return forest_cache[tile]

    def crops(tile):
        if tile not in crop_cache:
            info, f = parcels['tiles'].get(tile), data / 'parcels' / f'{tile}.bin.gz'
            if not info or not f.exists():
                crop_cache[tile] = None
            else:
                raw = np.frombuffer(gzip.open(f).read(), np.uint8).reshape(info['height'], info['width'], 2)
                full = np.zeros((2000, 2000, 2), np.uint8)
                ox, oz = info['origin'][0] // 4, info['origin'][1] // 4
                h, w = min(info['height'], 2000 - oz), min(info['width'], 2000 - ox)
                full[oz:oz + h, ox:ox + w] = raw[:h, :w]
                crop_cache[tile] = full
        return crop_cache[tile]

    written = 0
    for (kx, ky) in sorted(chunks):
        tx, tz = (kx * CHUNK) // TILE, (ky * CHUNK) // TILE
        ex, ez = kx * CHUNK - tx * TILE, ky * CHUNK - tz * TILE
        tile = f'{tx}_{tz}'
        fm, cm = forest(tile), crops(tile)
        flags, body = 0, b''
        if fm is not None:
            part = fm[ez // 8:ez // 8 + 500, ex // 8:ex // 8 + 500]
            if part.any():
                flags |= 1
        if cm is not None:
            cpart = cm[ez // 4:ez // 4 + 1000, ex // 4:ex // 4 + 1000]
            if cpart[..., 0].any():
                flags |= 2
        if not flags:
            continue
        body = b'LND1' + struct.pack('<I', flags)
        body += (part if flags & 1 else np.zeros((500, 500), np.uint8)).tobytes()
        if flags & 2:
            body += np.ascontiguousarray(cpart[..., 0]).tobytes() + np.ascontiguousarray(cpart[..., 1]).tobytes()
        (out / f'{kx}_{ky}.land').write_bytes(struct.pack('<I', len(body)) + zlib.compress(body, 6))
        written += 1
    print(f'Rupture: {written} secteurs avec bois ou cultures ({parcels["source"]} {parcels["year"]}, OSM)')


if __name__ == '__main__':
    main()
