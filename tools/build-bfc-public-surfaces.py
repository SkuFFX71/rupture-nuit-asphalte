"""Export mapped outdoor surfaces, tile-clipped, Lambert-93. OSM/ODbL."""
import argparse, json, math
from collections import defaultdict, Counter
from pathlib import Path
import osmium
from pyproj import Transformer
from shapely import make_valid, wkb
from shapely.geometry import box
from shapely.ops import transform

def kind(t):
    if t.get('disused') == 'yes' or t.get('access') == 'no':
        return None
    if t.get('amenity') in ('parking','parking_space'):
        if t.get('parking') in ('underground','multi-storey','rooftop','garage','garages'):
            return None
        surface = t.get('surface','')
        return 'parking_gravel' if surface in ('gravel','fine_gravel','compacted','unpaved','ground','grass','dirt','earth','sand') else ('parking_space' if t.get('amenity') == 'parking_space' else 'parking')
    if t.get('leisure') == 'pitch':
        return 'football' if 'soccer' in t.get('sport','').split(';') else 'pitch'
    if t.get('landuse') == 'cemetery' or t.get('amenity') == 'grave_yard':
        return 'cemetery'
    return None

def polygons(g):
    if g.geom_type == 'Polygon':
        yield g
    elif hasattr(g,'geoms'):
        for sub in g.geoms:
            yield from polygons(sub)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inputs',nargs='+',type=Path)
    parser.add_argument('--data',type=Path,default=Path('bfc/data'))
    args=parser.parse_args()
    config=json.loads((args.data/'manifest.json').read_text())
    ox,oz=config['origin']; size=config['tileSize']
    proj=Transformer.from_crs(4326,2154,always_xy=True)
    def local(x,y,z=None):
        a,b=proj.transform(x,y)
        return a-ox,b-oz
    output=args.data/'public-surfaces'
    output.mkdir(parents=True,exist_ok=True)
    by_tile=defaultdict(list); seen=set(); counts=Counter()
    factory=osmium.geom.WKBFactory()
    for path in args.inputs:
        stream=(osmium.FileProcessor(str(path)).with_locations('flex_mem').with_areas()
                .with_filter(osmium.filter.EntityFilter(osmium.osm.AREA))
                .with_filter(osmium.filter.KeyFilter('amenity','leisure','landuse')))
        for area in stream:
            k=kind(area.tags)
            if not k: continue
            key=('w' if area.from_way() else 'r')+str(area.orig_id())
            if key in seen: continue
            try:
                geo=make_valid(transform(local,wkb.loads(factory.create_multipolygon(area),hex=True)))
            except (RuntimeError, ValueError):
                continue
            if geo.is_empty or geo.area<1: continue
            seen.add(key)
            a,b,c,d=geo.bounds
            for i in range(math.floor(a/size),math.floor(c/size)+1):
                for j in range(math.floor(b/size),math.floor(d/size)+1):
                    tile=f'{i}_{j}'
                    if tile not in config['tiles']: continue
                    clipped=geo.intersection(box(i*size,j*size,(i+1)*size,(j+1)*size))
                    for p in polygons(clipped):
                        if p.area<1: continue
                        rings=[]
                        for ring in [p.exterior,*p.interiors]:
                            rings.append([[round(x-i*size,2),round(y-j*size,2)] for x,y in list(ring.coords)[:-1]])
                        if len(rings[0])<3: continue
                        by_tile[tile].append([k,key,rings])
                        counts[k]+=1
    for old in output.glob('*.json'):
        old.unlink()
    for key,rows in sorted(by_tile.items()):
        (output/(key+'.json')).write_text(json.dumps(rows,separators=(',',':')))
    (output/'manifest.json').write_text(json.dumps({'version':1,'tiles':{k:len(v) for k,v in sorted(by_tile.items())},'counts':dict(counts),'source':'OpenStreetMap contributors / Geofabrik, ODbL 1.0'},indent=2))
    print(dict(counts), 'tiles:',len(by_tile))
if __name__=='__main__': main()
