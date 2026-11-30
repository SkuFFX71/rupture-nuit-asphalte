"""Export mapped shops and churches from Geofabrik extracts (OSM/ODbL)."""

from argparse import ArgumentParser
from collections import Counter, defaultdict
import gzip
import json
from pathlib import Path
import re
import unicodedata

import osmium
from pyproj import Transformer
from shapely import make_valid
from shapely.geometry import Point, Polygon, shape
from shapely.ops import unary_union
from shapely.strtree import STRtree


FOOD = {'bar', 'pub', 'cafe', 'restaurant', 'fast_food', 'ice_cream', 'biergarten'}
CHURCHES = {'church', 'chapel', 'cathedral', 'basilica'}
PHOTOS = {
    ('L’Abergement-Sainte-Colombe', 'Église Saint-Martin'): "Category:Église Saint-Martin de L'Abergement-Sainte-Colombe",
    ('Chalon-sur-Saône', 'Cathédrale Saint-Vincent'): 'Category:Cathédrale Saint-Vincent de Chalon-sur-Saône',
    ('Chalon-sur-Saône', 'Église Saint-Pierre'): 'Category:Église Saint-Pierre de Chalon-sur-Saône',
    ('Louhans-Châteaurenaud', 'Église Saint-Pierre'): 'Category:Église Saint-Pierre de Louhans',
}


def normalized(text):
    letters = unicodedata.normalize('NFKD', text.casefold())
    return ' '.join(re.findall(r'[a-z0-9]+', ''.join(c for c in letters if not unicodedata.combining(c))))


def category(tags):
    shop, amenity, building = (tags.get(key) for key in ('shop', 'amenity', 'building'))
    if tags.get('disused') == 'yes' or tags.get('abandoned') == 'yes':
        return None
    if shop == 'tobacco' or (tags.get('tobacco') == 'yes' or tags.get('sells:tobacco') == 'yes') and (shop or amenity in FOOD):
        return 'tobacco'
    if shop == 'bakery':
        return 'bakery'
    if building in CHURCHES or amenity == 'place_of_worship' and tags.get('religion') == 'christian':
        return 'church'
    if shop in {'supermarket', 'convenience', 'general', 'department_store', 'mall', 'greengrocer'}:
        return 'grocery'
    if shop and shop not in {'vacant', 'closed', 'no', 'disused', 'abandoned', 'construction'}:
        return 'shop'
    if amenity in FOOD:
        return 'food'
    if amenity == 'townhall':
        return 'townhall'
    if amenity in {'community_centre', 'social_centre'}:
        return 'community'
    if amenity in {'school', 'college', 'university', 'kindergarten'}:
        return 'school'
    if tags.get('landuse') == 'cemetery' or amenity == 'grave_yard':
        return 'cemetery'
    if tags.get('leisure') in {'pitch', 'stadium', 'sports_centre'}:
        return 'sport'
    if amenity == 'parking' and tags.get('parking') not in {'underground', 'multi-storey'}:
        return 'parking'
    if amenity in {'fuel', 'pharmacy', 'marketplace'}:
        return amenity
    return None


def points(osm, projection):
    if isinstance(osm, osmium.osm.Node):
        yield f'n{osm.id}', projection.transform(osm.lon, osm.lat)
        return
    key = ('w' if osm.from_way() else 'r') + str(osm.orig_id())
    # One point per mapped establishment, even when the site has multiple buildings.
    footprint = []
    for ring in osm.outer_rings():
        coords = [(node.lon, node.lat) for node in ring if node.location.valid()]
        if len(coords) >= 4:
            footprint.append(Polygon(coords))
    if footprint:
        position = max(footprint, key=lambda poly: poly.area).representative_point()
        yield key, projection.transform(position.x, position.y)


def main(args):
    config = json.loads((args.data / 'manifest.json').read_text(encoding='utf8'))
    origin = config['origin']
    boundary = unary_union([make_valid(Polygon(ring)) for ring in config['outline']])
    projection = Transformer.from_crs(4326, 2154, always_xy=True)
    communes = json.loads(args.communes.read_text(encoding='utf8'))['features']
    districts = STRtree([shape(c['geometry']) for c in communes])
    inverse = Transformer.from_crs(2154, 4326, always_xy=True)
    fallback_photos = {(normalized(town), normalized(name)): ref for (town, name), ref in PHOTOS.items()}
    seen, candidates = set(), []
    for path in args.inputs:
        processor = (osmium.FileProcessor(str(path)).with_locations('flex_mem').with_areas()
                     .with_filter(osmium.filter.EntityFilter(osmium.osm.NODE | osmium.osm.AREA))
                     .with_filter(osmium.filter.KeyFilter('amenity', 'shop', 'building', 'landuse', 'leisure')))
        for entity in processor:
            tags = entity.tags
            kind = category(tags)
            if not kind:
                continue
            name = ' '.join((tags.get('name') or tags.get('brand') or tags.get('official_name') or '').split())[:160]
            ref = tags.get('wikimedia_commons') or ''
            if not ref.startswith(('File:', 'Category:')):
                ref = ''
            for key, (east, north) in points(entity, projection):
                x, z = round(east - origin[0]), round(north - origin[1])
                if key in seen or not boundary.covers(Point(x, z)):
                    continue
                seen.add(key)
                matches = districts.query(Point(inverse.transform(east, north)), predicate='intersects')
                town = communes[matches[0]]['properties']['nom'] if matches.size else tags.get('addr:city', '')
                if kind == 'church' and not ref:
                    ref = fallback_photos.get((normalized(town), normalized(name)), '')
                candidates.append([key, x, z, kind, name, town, ref])
        print(path.name, len(candidates), 'points reçus', flush=True)

    # Prefer surveyed POI nodes when a nearby polygon describes the same named venue.
    buckets, result = defaultdict(list), []
    for item in sorted(candidates, key=lambda row: (not row[0].startswith('n'), row[0])):
        key, x, z, kind, name, town, ref = item
        group = (kind, normalized(name), town)
        duplicate = next((other for other in buckets[group] if other[0][0] != key[0]
                          and (x-other[1])**2 + (z-other[2])**2 <= 38**2), None) if name else None
        if duplicate:
            duplicate[6] = duplicate[6] or ref
            continue
        if name:
            buckets[group].append(item)
        result.append(item)
    counts = Counter(row[3] for row in result)
    output = {'version': 1, 'counts': dict(sorted(counts.items())), 'places': result}
    raw = json.dumps(output, ensure_ascii=False, separators=(',', ':')).encode('utf8')
    (args.data / 'landmarks.json.gz').write_bytes(gzip.compress(raw, mtime=0))
    print(len(result), 'repères', dict(counts), 'photos:', sum(bool(row[6]) for row in result))


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--data', type=Path, default=Path(__file__).resolve().parents[1] / 'bfc/data')
    parser.add_argument('--communes', type=Path, required=True, help='GeoJSON des contours communaux, avec la propriété nom')
    parser.add_argument('inputs', type=Path, nargs='+')
    main(parser.parse_args())
