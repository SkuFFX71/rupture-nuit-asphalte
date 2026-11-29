"""Import OSM hedges and clear carriageways, building footprints and water."""
from argparse import ArgumentParser
from collections import defaultdict
import gzip
import json
import math
from pathlib import Path
import struct

import osmium
from pyproj import Transformer
from shapely import make_valid
from shapely.geometry import LineString, Polygon, box
from shapely.ops import unary_union
from shapely.strtree import STRtree


def members(shape):
    if isinstance(shape, LineString):
        yield shape
    elif hasattr(shape,'geoms'):
        for item in shape.geoms:
            yield from members(item)


def number(value, fallback, low, high):
    try:
        parsed=float(str(value).strip().removesuffix('m').replace(',','.'))
        return min(high,max(low,parsed)) if math.isfinite(parsed) else fallback
    except (TypeError,ValueError):
        return fallback


def building_shapes(data, key, ox, oz, config, near):
    file=data/'buildings'/f'{key}.bin.gz'
    if not file.is_file():
        return
    raw=gzip.decompress(file.read_bytes())
    offset=8
    pad,scale=config['pad'],config['scale']
    while offset<len(raw):
        rings=raw[offset+13]
        offset+=14
        polygon=[]
        for _ in range(rings):
            count,=struct.unpack_from('<H',raw,offset)
            offset+=2
            end=offset+count*4
            polygon.append([(ox+x/scale-pad,oz+z/scale-pad) for x,z in struct.iter_unpack('<2H',raw[offset:end])])
            offset=end
        if polygon and len(polygon[0])>=3 and near(*zip(*polygon[0])):
            yield Polygon(polygon[0],[r for r in polygon[1:] if len(r)>=3])


def blockers(data, key, ox, oz, config, buildings, near):
    header=8+(config['grid']+1)**2*2
    scale=config['scale']
    file=data/'tiles'/f'{key}.bin.gz'
    raw=gzip.decompress(file.read_bytes())
    for a,b,c,d,kind,width,surface,flags in struct.iter_unpack('<4H4B',raw[header:]):
        xa,za,xb,zb=ox+a/scale,oz+b/scale,ox+c/scale,oz+d/scale
        if (a==c and b==d) or not near((xa,xb),(za,zb)):
            continue
        width*=.1
        if kind<=7 and width>=.5 and not flags&8:
            width+=min(width*.14,1.1)
        line=LineString([(xa,za),(xb,zb)])
        yield line.buffer(width*.5+1.55,quad_segs=3)
    for shape in building_shapes(data,key,ox,oz,buildings,near):
        yield shape.buffer(1.55)
    water=data/'water'/f'{key}.json.gz'
    if water.is_file():
        for polygon in json.loads(gzip.decompress(water.read_bytes())):
            rings=[[(ox+x/scale,oz+z/scale) for x,z in ring] for ring in polygon]
            if rings and len(rings[0])>=3:
                yield make_valid(Polygon(rings[0],rings[1:])).buffer(1.4)


def build(data, paths):
    config=json.loads((data/'manifest.json').read_text(encoding='utf8'))
    buildings=json.loads((data/'buildings/manifest.json').read_text(encoding='utf8'))
    project=Transformer.from_crs(4326,2154,always_xy=True)
    size,scale=config['tileSize'],config['scale']
    ex,ez=config['origin']
    border=unary_union([make_valid(Polygon(ring)) for ring in config['outline']])
    tiles,seen=defaultdict(list),set()
    for path in paths:
        processor=osmium.FileProcessor(str(path)).with_locations('flex_mem').with_filter(osmium.filter.EntityFilter(osmium.osm.WAY))
        processor=processor.with_filter(osmium.filter.TagFilter(('barrier','hedge')))
        for way in processor:
            if way.id in seen:
                continue
            seen.add(way.id)
            coords=[(node.lon,node.lat) for node in way.nodes if node.location.valid()]
            if len(coords)<2:
                continue
            x,z=project.transform(*map(list,zip(*coords)))
            line=LineString([(a-ex,b-ez) for a,b in zip(x,z)])
            x0,z0,x1,z1=line.bounds
            width=number(way.tags.get('width'),1.15,.5,2.5)
            height=number(way.tags.get('height'),1.45,.65,3.2)
            for j in range(math.floor(z0/size),math.floor(z1/size)+1):
                for i in range(math.floor(x0/size),math.floor(x1/size)+1):
                    key=f'{i}_{j}'
                    detail=config.get('localGround',{}).get(key,{})
                    if key not in config['tiles'] or (detail.get('asset') and not detail.get('lidarPlace')):
                        continue
                    piece=line.intersection(box(i*size,j*size,(i+1)*size,(j+1)*size))
                    tiles[key].extend((l,width,height) for l in members(piece) if l.length>1.1)
        print(path.name,len(tiles),'hedge tiles so far',flush=True)
    out=data/'hedges'
    out.mkdir(exist_ok=True)
    manifest={}
    for key, rows in sorted(tiles.items()):
        i,j=map(int,key.split('_'))
        ox,oz=i*size,j*size
        clip=border.intersection(box(ox,oz,ox+size,oz+size))
        if clip.is_empty:
            continue
        active=set()
        def cells(xs,zs,margin):
            return ((a,b) for b in range(math.floor((min(zs)-margin)/128),math.floor((max(zs)+margin)/128)+1)
                    for a in range(math.floor((min(xs)-margin)/128),math.floor((max(xs)+margin)/128)+1))
        for line,_,_ in rows:
            a,b,c,d=line.bounds
            active.update(cells((a,c),(b,d),12))
        def near(xs,zs):
            return any(key in active for key in cells(xs,zs,0))
        shapes=list(blockers(data,key,ox,oz,config,buildings,near))
        tree=STRtree(shapes)
        records=bytearray()
        for route,width,height in rows:
            blocked=tree.query(route,predicate='intersects')
            line=route.intersection(clip)
            if len(blocked):
                line=line.difference(unary_union([shapes[index] for index in blocked]))
            for shape in members(line):
                if shape.length<1.1:
                    continue
                coords=list(shape.simplify(.32).segmentize(5.4).coords)
                for (a,b),(c,d) in zip(coords,coords[1:]):
                    if math.hypot(a-c,b-d)<.75:
                        continue
                    vals=[round((a-ox)*scale),round((b-oz)*scale),round((c-ox)*scale),round((d-oz)*scale)]
                    if min(vals)<0 or max(vals)>size*scale:
                        continue
                    records+=struct.pack('<4H2B',*vals,round(width*10),round(height*10))
        if records:
            (out/f'{key}.bin.gz').write_bytes(gzip.compress(records,mtime=0))
            manifest[key]=len(records)//10
    (out/'manifest.json').write_text(json.dumps({'source':'OpenStreetMap / Geofabrik','tiles':manifest},separators=(',',':')),encoding='utf8')
    print(len(seen),'mapped hedges,',sum(manifest.values()),'segments in',len(manifest),'tiles',flush=True)


if __name__=='__main__':
    parser=ArgumentParser(description=__doc__)
    parser.add_argument('--data',type=Path,default=Path(__file__).resolve().parents[1]/'bfc/data')
    parser.add_argument('inputs',type=Path,nargs='+')
    args=parser.parse_args()
    build(args.data,args.inputs)
