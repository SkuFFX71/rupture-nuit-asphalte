"""Verify the exported catalog and all placements without requiring Blender."""
from collections import Counter
import gzip
import json
import math
from pathlib import Path
import struct

ROOT=Path(__file__).resolve().parents[2]/'bfc'
meta=json.loads((ROOT/'roadkit/catalog.json').read_text(encoding='utf8'))
with (ROOT/'roadkit/roadkit.glb').open('rb') as file:
    magic,version,size=struct.unpack('<4sII',file.read(12))
    assert magic==b'glTF' and version==2 and size==(ROOT/'roadkit/roadkit.glb').stat().st_size
    extent,kind=struct.unpack('<I4s',file.read(8))
    assert kind==b'JSON'
    gltf=json.loads(file.read(extent))

nodes=gltf['nodes']
roots={nodes[i]['name']:i for i in gltf['scenes'][0]['nodes']}
assert len(meta['variants'])>=75
assert len(roots)==3*len(meta['variants'])
materials={m['name']:m for m in gltf['materials']}
assert materials['galva']['pbrMetallicRoughness']['metallicFactor']>.75 and 'normalTexture' in materials['galva']
assert materials['beton']['pbrMetallicRoughness']['roughnessFactor']>.75


def primitives(index):
    obj=nodes[index]
    if 'mesh' in obj:
        yield from gltf['meshes'][obj['mesh']]['primitives']
    for child in obj.get('children',[]):
        yield from primitives(child)


def triangles(variant):
    count=0
    for mesh in primitives(roots[variant]):
        attrs=gltf['accessors'][mesh['attributes']['POSITION']]
        assert attrs['min'][1]>=-.015 and all(map(math.isfinite,attrs['min']+attrs['max'])),variant
        number=gltf['accessors'][mesh['indices']]['count'] if 'indices' in mesh else attrs['count']
        assert number%3==0,variant
        count+=number//3
    return count


maxima=[0,0,0]
for model,variants in meta['variants'].items():
    assert len(variants)==3
    counts=[triangles(name) for name in variants]
    assert 0<counts[2]<=counts[1]<=counts[0]<5200,(model,counts)
    maxima=[max(a,b) for a,b in zip(maxima,counts)]

config=json.loads((ROOT/'data/roadkit/manifest.json').read_text(encoding='utf8'))
full=json.loads((ROOT/'data/manifest.json').read_text(encoding='utf8'))
totals=Counter();refs=set()
keys=('lanes','props','signs','joints','zebras','rails')
for tile,sizes in config['sizes'].items():
    content=json.loads(gzip.decompress((ROOT/'data/roadkit'/f'{tile}.json.gz').read_bytes()))
    assert sizes==[len(content[key]) for key in keys],tile
    totals.update(dict(zip(keys,sizes)))
    segments=len({row[0] for row in content['lanes']})
    assert segments==len(content['lanes']),tile
    for index,n,phase,flow,left,right,ref,ramp in content['lanes']:
        assert 0<=index<full['tiles'][tile] and 1<=n<=4 and flow in (-1,1)
        assert left+right<=.45 and math.isfinite(phase)
        refs.add(ref)
    for x,z,yaw,variant,identifier,*other in content['props']:
        assert all(map(math.isfinite,(x,z,yaw))) and 0<=x<=full['tileSize'] and 0<=z<=full['tileSize']
        assert variant in meta['variants'] or variant=='toll'
        assert identifier
    for x,z,yaw,style,arrow,ref,names,source,exit in content['signs']:
        assert source=='junction' and len(names) and all(name.strip() for name in names)
    for a,b,c,d,kind in content['rails']:
        assert 0<math.hypot(c-a,d-b)<=4.04 and kind in (0,1,2)

assert {'A6','A36','A39','N70','N80'}<=refs
assert totals['signs']>=60 and totals['rails']>1000 and totals['zebras']>0
print(len(meta['variants']),'models;',len(roots),'LOD entries;',maxima,'max triangles; placements',dict(totals),flush=True)

traffic_dir=ROOT/'data/traffic'
traffic=json.loads((traffic_dir/'manifest.json').read_text(encoding='utf8'))
groups={}
heads=0
signs=0
for tile,sizes in traffic['tiles'].items():
    assert tile in full['tiles'],tile
    content=json.loads(gzip.decompress((traffic_dir/f'{tile}.json.gz').read_bytes()))
    assert sizes==[len(content[key]) for key in ('lights','signs','panels')],tile
    heads+=sizes[0]
    signs+=sum(sizes[1:])
    for x,z,yaw,junction,phase,count,source in content['lights']:
        assert 0<=x<=full['tileSize'] and 0<=z<=full['tileSize'] and math.isfinite(yaw),tile
        assert source>0 and 0<=phase<count and count>=2 and groups.setdefault(junction,count)==count,tile
    for x,z,yaw,variant,source,stack in content['signs']:
        assert variant in meta['variants'] and source>0 and stack>=0,tile
    for x,z,yaw,style,arrow,ref,names,source,exit,identifier in content['panels']:
        assert source=='traffic' and style in ('white','town_in','town_out') and names and identifier>0,tile

assert heads==traffic['coverage']['lightHeads'] and len(groups)==traffic['coverage']['signalGroups']
assert signs==sum(traffic['coverage']['placedSigns'].values())
print(heads,'active traffic heads;',len(groups),'signal groups;',signs,'regulatory and named sign placements',flush=True)

bridge_dir=ROOT/'data/bridges'
bridges=json.loads((bridge_dir/'manifest.json').read_text(encoding='utf8'))
for tile,count in bridges['tiles'].items():
    rows=json.loads(gzip.decompress((bridge_dir/f'{tile}.json.gz').read_bytes()))
    assert count==len(rows)==len({index for index,_ in rows}),tile
    for index,offset in rows:
        assert 0<=index<full['tiles'][tile] and len(offset)>=2,tile
        assert all(0<=value<=7 for value in offset) and max(offset)>.005,tile
assert config['concreteMedianKm']>500 and bridges['motorwayCrossings']>600
print(bridges['spans'],'bridge spans;',bridges['crossings'],'grade-separated crossing points;',
      config['concreteMedianKm'],'km of concrete medians',flush=True)
