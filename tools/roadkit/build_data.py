"""Match OSM sidecar attributes to the unchanged regional road graph.

python tools/roadkit/build_data.py bfc/data <pbf-dir> --libraries <python-vendor-dir>
"""
import argparse
from collections import Counter, defaultdict
import gzip
from itertools import pairwise
import json
import math
from pathlib import Path
import re
import struct
import sys


PARSER=argparse.ArgumentParser()
PARSER.add_argument('data',type=Path)
PARSER.add_argument('inputs',type=Path)
PARSER.add_argument('--libraries',type=Path)
ARGS=PARSER.parse_args()
if ARGS.libraries:
    sys.path.insert(0,str(ARGS.libraries.resolve()))
import osmium
from pyproj import Transformer
from shapely.geometry import LineString,Point,Polygon
from shapely import STRtree
from shapely.ops import nearest_points

PRIORITY={'A6','A36','A39','N70','N80'}
RECORD=struct.Struct('<4H4B')


def refs(value):
    return re.findall(r'[ANE]\d+',value.replace(' ',''))


def lanes(tags):
    raw=tags.get('lanes') or tags.get('lanes:forward') or ''
    return int(raw) if raw in ('1','2','3','4') else 0


def destinations(tags):
    raw=tags.get('destination') or tags.get('destination:lanes') or ''
    return list(dict.fromkeys(part.strip() for part in re.split(r'[;|]',raw) if part.strip()))[:4]


def point_assets(node):
    tag=node.tags
    highway=tag.get('highway','')
    other={'traffic_signals':'traffic_light','street_lamp':'lamp','stop':'stop','give_way':'yield','emergency_access_point':'call_box','crossing':'crosswalk'}
    if highway in other:
        return other[highway]
    if tag.get('man_made')=='surveillance' and tag.get('surveillance:type')=='camera':
        return 'camera'
    if tag.get('emergency')=='phone':return 'call_box'
    if tag.get('barrier')=='toll_booth':return 'toll'
    if tag.get('barrier')=='bollard':return 'bollard'
    if tag.get('tourism')=='picnic_site':return 'picnic'
    if tag.get('amenity')=='waste_basket':return 'bin'
    if tag.get('highway')=='milestone':return 'km_marker'
    if tag.get('traffic_sign'):
        sign=tag.get('traffic_sign').upper()
        m=re.search(r'\bB14\[(30|50|70|80|90|110|130)\]',sign)
        if m:return 'speed_'+m.group(1)
        for code, model in (('AB4','stop'),('AB3A','yield'),('B1','no_entry'),('AB6','priority'),('C207','motorway'),('C208','motorway_end'),('J14A','j14a'),('J14B','j14b'),('J11','j11'),('J12','j12'),('J4','j4'),('J5','j5')):
            if re.search(r'(?<![A-Z0-9])'+code+r'(?![A-Z0-9])',sign):return model
    return None


def match(line, tree, source, radius=5.2):
    a,b=line.coords
    length=line.length
    if length<.32:return None
    dx,dz=(b[0]-a[0])/length,(b[1]-a[1])/length
    mid=line.interpolate(.5,normalized=True)
    best=None
    for idx in tree.query(mid,predicate='dwithin',distance=radius):
        axis, ref, count, ramp, phase, right = source[idx]
        (c,d),span=axis.coords,axis.length
        dot=(dx*(d[0]-c[0])+dz*(d[1]-c[1]))/span
        if abs(dot)<.89:continue
        distance=axis.distance(mid)
        score=distance + (1-abs(dot))*4
        if best is None or score<best[0]:
            # Project onto the infinite local axis so dash phase does not jump on a clipped edge.
            origin=((a[0]-c[0])*(d[0]-c[0])+(a[1]-c[1])*(d[1]-c[1]))/span
            best=(score,ref,count,ramp,phase+origin,1 if dot>0 else -1,right)
    return best


def main():
    data=ARGS.data.resolve()
    manifest=json.loads((data/'manifest.json').read_text(encoding='utf-8'))
    out=data/'roadkit';out.mkdir(exist_ok=True)
    size,scale=manifest['tileSize'],manifest['scale']
    ox,oz=manifest['origin']
    tx=Transformer.from_crs(4326,2154,always_xy=True)
    area=[Polygon(ring) for ring in manifest['outline']]
    outline=STRtree(area)
    def project(lon,lat):
        x,z=tx.transform(lon,lat)
        return x-ox,z-oz
    points, exits, ways, roadside_lines, seen_nodes, seen_ways = [],[],[],[],set(),set()
    for extract in ('bourgogne','franche-comte'):
        path=ARGS.inputs/f'{extract}.osm.pbf'
        tags=osmium.filter.KeyFilter('highway','traffic_sign','man_made','emergency','barrier','amenity','tourism','destination')
        stream=osmium.FileProcessor(str(path)).with_locations('flex_mem').with_filter(tags)
        for entity in stream:
            tag=entity.tags
            highway=tag.get('highway','')
            if entity.is_node():
                if entity.id in seen_nodes:continue
                model=point_assets(entity)
                if not model and highway!='motorway_junction':continue
                seen_nodes.add(entity.id)
                x,z=project(entity.lon,entity.lat)
                if highway=='motorway_junction':
                    exits.append((entity.id,x,z,tag.get('ref',''),destinations(tag)))
                elif model:
                    points.append((entity.id,x,z,model,tag.get('direction','')))
                continue
            if not entity.is_way() or entity.id in seen_ways:
                continue
            barrier=tag.get('barrier','')
            structure=None
            if barrier=='noise_barrier' or tag.get('wall')=='noise_barrier':
                structure={'wood':'screen_wood','glass':'screen_glass','transparent':'screen_glass'}.get(tag.get('material'),'screen_concrete')
            elif barrier=='fence' and tag.get('fence_type') in ('chain_link','wire','mesh'):
                structure='fence'
            if not structure and highway not in ('motorway','motorway_link','trunk','trunk_link','primary'):
                continue
            direct=refs(tag.get('ref',''))
            route=next((value for value in direct if value.startswith('A') or value in PRIORITY),'')
            if not structure and not route and highway!='motorway_link':continue
            if tag.get('tunnel') not in (None,'no') or tag.get('construction'):continue
            try:
                lon,lat=zip(*((p.lon,p.lat) for p in entity.nodes))
            except (ValueError,osmium.InvalidLocationError):
                continue
            xs,zs=tx.transform(lon,lat)
            coords=[(x-ox,z-oz) for x,z in zip(xs,zs)]
            if structure:
                roadside_lines.append((entity.id,structure,coords));seen_ways.add(entity.id)
                continue
            if tag.get('oneway')=='-1': coords.reverse()
            # OSM motorway carriageways are directional unless explicitly mapped otherwise.
            one_way=tag.get('oneway','yes' if highway.startswith('motorway') else 'no')!='no'
            count=lanes(tag) if one_way else 0
            names=destinations(tag)
            is_link=highway.endswith('_link')
            ways.append((entity.id,route,count,is_link,coords,names,tag.get('junction:ref',''),
                         0 if tag.get('shoulder') in ('no','left') else 1,tag.get('bridge') not in (None,'no')))
            seen_ways.add(entity.id)
        print(extract,len(ways),'ways',len(points),'points',flush=True)
    main_axes=[(LineString(coords),ref) for _,ref,_,link,coords,_,_,_,_ in ways if ref and not link and len(coords)>=2]
    main_tree=STRtree([axis for axis,_ in main_axes])
    source=[];ramp_access=[];bridge_props=[]
    for ident,ref,count,is_link,coords,names,exit_ref,right,bridge in ways:
        if len(coords)<2:continue
        if is_link and not ref:
            at=Point(coords[0]); candidates=main_tree.query(at,predicate='dwithin',distance=35)
            if not len(candidates):
                at=Point(coords[-1]); candidates=main_tree.query(at,predicate='dwithin',distance=25)
            if not len(candidates):continue
            ref=main_axes[min(candidates,key=lambda i:main_axes[i][0].distance(at))][1]
        phase=0
        for a,b in pairwise(coords):
            length=math.dist(a,b)
            if length>=.30:
                source.append((LineString([a,b]),ref,count or (1 if is_link else 0),is_link,phase,right and not is_link))
            phase+=length
        if is_link and names:
            ramp_access.append((Point(coords[0]),names,exit_ref,ident,ref,LineString(coords)))
        if bridge and not is_link and phase>14:
            for start,end in ((coords[0],coords[1]),(coords[-1],coords[-2])):
                yaw=math.atan2(end[0]-start[0],end[1]-start[1]);bridge_props.append((start[0],start[1],yaw,ref))
    tree=STRtree([item[0] for item in source]);ramp_tree=STRtree([item[0] for item in ramp_access])
    width_end=8+2*(manifest['grid']+1)**2
    database={}; surfaces=Counter(); main_lines=[]; endpoints=defaultdict(list)
    output=defaultdict(lambda:{'lanes':[],'props':[],'signs':[],'joints':[],'zebras':[],'rails':[]})
    search_tiles=set()
    for axis,_,_,_,_,_ in source:
        x0,z0,x1,z1=axis.bounds
        for j in range(math.floor((z0-12)/size),math.floor((z1+12)/size)+1):
            for i in range(math.floor((x0-12)/size),math.floor((x1+12)/size)+1):
                search_tiles.add((i,j))

    def read(key):
        if key not in database:
            i,j=key
            path=data/'tiles'/f'{i}_{j}.bin.gz'
            if path.is_file():
                raw=gzip.decompress(path.read_bytes())
                rows=list(RECORD.iter_unpack(raw[width_end:]))
            else:rows=[]
            lines=[];items=[]
            for n,(a,b,c,d,klass,width,surf,flag) in enumerate(rows):
                if klass>7 or surf or flag&2 or (a,b)==(c,d):continue
                line=LineString([(i*size+a/scale,j*size+b/scale),(i*size+c/scale,j*size+d/scale)])
                real_width=width*.1
                if not flag&8:real_width += min(real_width*.14,1.1)
                lines.append(line);items.append((n,klass,real_width,flag))
            database[key]=(lines,items,STRtree(lines))
        return database[key]

    for i,j in sorted(search_tiles):
        lines,items,index=read((i,j))
        for road,(n,klass,width,flag) in zip(lines,items):
            if klass>4:continue
            found=match(road,tree,source)
            if not found:continue
            _,ref,nlanes,is_link,phase,flow,has_right=found
            if ref.startswith('A') and klass!=0 or ref.startswith('N') and klass>3:continue
            if not nlanes:continue
            right=min(2.55,max(0,width-nlanes*2.75-.42),width*.26) if has_right else min(.32,width*.05)
            left=min(.64,width*.065)
            output[(i,j)]['lanes'].append([n,nlanes,round(phase,2),flow,round(left/width,4),round(right/width,4),ref,int(is_link)])
            surfaces[ref]+=road.length
            if klass==0 and not is_link:
                a,b=road.coords
                direction=((b[0]-a[0])*flow/road.length,(b[1]-a[1])*flow/road.length)
                main_lines.append((road,ref,direction,width,flag))
                for at in (a,b):endpoints[(at,ref)].append((direction,width))

    def local(x,z):
        key=math.floor(x/size),math.floor(z/size)
        return key,round(x-key[0]*size,2),round(z-key[1]*size,2)

    def closest(x,z,point_radius=70):
        query=Point(x,z);options=[]
        for j in range(math.floor((z-point_radius)/size),math.floor((z+point_radius)/size)+1):
            for i in range(math.floor((x-point_radius)/size),math.floor((x+point_radius)/size)+1):
                if (i,j) not in search_tiles:continue
                lines,attrs,index=read((i,j))
                for n in index.query(query,predicate='dwithin',distance=point_radius):
                    road=lines[n];width=attrs[n][2];distance=road.distance(query)
                    at=road.interpolate(road.project(query));a,b=road.coords
                    yaw=math.atan2(b[0]-a[0],b[1]-a[1]);options.append((distance-width*.5,at.x,at.y,yaw,width,attrs[n][1]))
        return min(options,default=None)

    main_index=STRtree([part[0] for part in main_lines]);covered_rails={}
    def missing_rail(a,b):
        centre=Point((a[0]+b[0])*.5,(a[1]+b[1])*.5)
        key,_,_=local(centre.x,centre.y)
        if key not in covered_rails:
            i,j=key
            path=data/'roadside'/f'{i}_{j}.json'
            native=json.loads(path.read_text(encoding='utf8'))['rails'] if path.is_file() else []
            shape=STRtree([LineString([(x+i*size,z+j*size),(xx+i*size,zz+j*size)]) for x,z,xx,zz,_ in native])
            covered_rails[key]=shape
        return len(covered_rails[key].query(centre,predicate='dwithin',distance=2.8))==0

    def offset(at,yaw,ref,width,side,distance=None):
        aligned=[(v,w) for v,w in endpoints[(at,ref)] if v[0]*yaw[0]+v[1]*yaw[1]>.85]
        dx,dz=(sum(v[k] for v,_ in aligned) for k in (0,1))
        length=math.hypot(dx,dz) or 1
        offset=distance if distance is not None else max((w for _,w in aligned),default=width)*.5+.97
        return at[0]+dz/length*offset*side,at[1]-dx/length*offset*side

    reserved=[]
    concrete=[]
    for axis,ref,direction,width,flag in main_lines:
        if axis.length<1.0:continue
        a,b=axis.coords;mid=axis.interpolate(.5,normalized=True)
        dominant=direction[1] if abs(direction[1])>=abs(direction[0]) else direction[0]
        sides=[(-1,0,None),(1,0,None)] if flag&1 else []
        if dominant>.05 and not sides:
            for idx in main_index.query(mid,predicate='dwithin',distance=24):
                opposite,to_ref,travel,other_width,_=main_lines[idx]
                if ref!=to_ref or sum(a*b for a,b in zip(direction,travel))>-.92:continue
                there=nearest_points(mid,opposite)[1]
                separation=(there.x-mid.x)*(-direction[1])+(there.y-mid.y)*direction[0]
                if width*.5+other_width*.5+2.15<=separation<=21:
                    centre=(separation+(width-other_width)*.5)*.5
                    sides.append((-1,2,centre));break
        for side,kind,distance in sides:
            p,q=offset(a,direction,ref,width,side,distance),offset(b,direction,ref,width,side,distance)
            n=max(1,math.ceil(math.dist(p,q)/4))
            if kind!=2 and not missing_rail(p,q):continue
            for step in range(n):
                start,end=step/n,(step+1)/n
                va=(p[0]+(q[0]-p[0])*start,p[1]+(q[1]-p[1])*start)
                vb=(p[0]+(q[0]-p[0])*end,p[1]+(q[1]-p[1])*end)
                if kind==2 and not missing_rail(va,vb):continue
                probes=[closest(x,z,20) for x,z in (va,vb,((va[0]+vb[0])*.5,(va[1]+vb[1])*.5))]
                if any(not hit or hit[0]<.72 for hit in probes):continue
                key,_,_=local((va[0]+vb[0])*.5,(va[1]+vb[1])*.5)
                i,j=key
                vals=[round(k,2) for k in (va[0]-i*size,va[1]-j*size,vb[0]-i*size,vb[1]-j*size)]
                output[key]['rails'].append([*vals,kind])
                (concrete if kind==2 else reserved).append(math.dist(va,vb))

    prop_seen=set()
    for ident,x,z,model,direction in points:
        if not len(tree.query(Point(x,z),predicate='dwithin',distance=165)) or not len(outline.query(Point(x,z),predicate='covered_by')):continue
        nearest=closest(x,z,55)
        if not nearest:continue
        gap,cx,cz,yaw,width,klass=nearest
        if model=='crosswalk' and klass==0:continue
        if (model=='toll' and klass>1) or (model=='picnic' and gap<2):continue
        if gap<1.1 and model!='crosswalk':
            side=1 if (x-cx)*math.cos(yaw)-(z-cz)*math.sin(yaw)>=0 else -1
            check=[]
            for side in (side,-side):
                for extra in (1.85,3.2,5.4,7.5):
                    shift=side*(width*.5+extra)
                    px,pz=cx+math.cos(yaw)*shift,cz-math.sin(yaw)*shift
                    probe=closest(px,pz,28)
                    if probe and probe[0]>=1.4:
                        check.append((px,pz));break
                if check:break
            if not check:continue
            x,z=check[0]
        try:yaw=math.radians(float(direction))
        except ValueError:yaw+=math.pi
        key,px,pz=local(x,z)
        cell=(model,round(x/4),round(z/4))
        if cell in prop_seen:continue
        prop_seen.add(cell)
        output[key]['props'].append([px,pz,round(yaw,5),model,str(ident)])
        if model=='toll' and 2.9<=width<=5.6:
            gate,gx,gz=local(cx,cz)
            output[gate]['props'].append([gx,gz,round(yaw,5),'toll_barrier',str(ident),round(width,2)])

    for ident,model,coords in roadside_lines:
        for n,(a,b) in enumerate(pairwise(coords)):
            length=math.dist(a,b)
            if length<.4:continue
            mid=Point((a[0]+b[0])*.5,(a[1]+b[1])*.5)
            if not len(tree.query(mid,predicate='dwithin',distance=40)):continue
            yaw=math.atan2(a[1]-b[1],b[0]-a[0]);count=math.ceil(length/(2.5 if model=='fence' else 3))
            for step in range(count):
                u=(step+.5)/count
                x,z=a[0]+u*(b[0]-a[0]),a[1]+u*(b[1]-a[1])
                if not len(outline.query(Point(x,z),predicate='covered_by')):continue
                matched=closest(x,z,38)
                if not matched or matched[0]<1.4:continue
                key,px,pz=local(x,z)
                output[key]['props'].append([px,pz,round(yaw,5),model,f'w{ident}:{n}:{step}',round(length/count,3)])

    for identifier,x,z,exit_ref,names in exits:
        at=Point(x,z)
        possible=ramp_tree.query(at,predicate='dwithin',distance=50)
        picked=ramp_access[min(possible,key=lambda i:ramp_access[i][0].distance(at))] if len(possible) else None
        if not names and picked:names=picked[1]
        if not names or not len(outline.query(at,predicate='covered_by')):continue
        near=main_tree.query(at,predicate='dwithin',distance=14)
        if not len(near):continue
        axis,ref=main_axes[min(near,key=lambda i:main_axes[i][0].distance(at))]
        distance=axis.project(at)
        before=axis.interpolate(max(0,distance-90));after=axis.interpolate(min(axis.length,distance+6))
        dx,dz=after.x-before.x,after.y-before.y
        norm=math.hypot(dx,dz)
        if norm<8:continue
        sign=None
        for shift in (8.2,9.8,11.6):
            px,pz=before.x+dz/norm*shift,before.y-dx/norm*shift
            around=closest(px,pz,27)
            if around and around[0]>1.8:
                sign=(px,pz);break
        if not sign:continue
        key,px,pz=local(*sign)
        code=(exit_ref or (picked[2] if picked else '')).strip()
        output[key]['signs'].append([px,pz,round(math.atan2(dx,dz),5),'blue','right',ref,names,'junction',code])
        if not picked or picked[0].distance(at)>10 or picked[4]!=ref:continue
        ramp=picked[5]
        for d in range(12,82,3):
            if distance+d+4>axis.length or d+3>ramp.length:break
            a,b=axis.interpolate(distance+d),ramp.interpolate(d)
            wa,wb=closest(a.x,a.y,8),closest(b.x,b.y,8)
            if not wa or not wb or wa[0]>-.8 or wb[0]>-.8:continue
            span=a.distance(b)
            if span<.1:continue
            left=wa[4]*.5+.13;right=span-wb[4]*.5-.13
            if not .65<=right-left<=3.1:continue
            cross=((b.x-a.x)/span,(b.y-a.y)/span)
            along=(dx/norm,dz/norm)
            stripe=[(a.x+cross[0]*offset+along[0]*advance,a.y+cross[1]*offset+along[1]*advance)
                    for offset,advance in ((left,0),(left,.49),(right,1.31),(right,.82))]
            centre=(sum(v[0] for v in stripe)/4,sum(v[1] for v in stripe)/4)
            check=closest(*centre,18)
            if not check or not -.03<=check[0]<=1.45:continue
            home,lx,lz=local(*centre)
            output[home]['zebras'].append([[round(x-home[0]*size,2),round(z-home[1]*size,2)] for x,z in stripe])

    for x,z,yaw,ref in bridge_props:
        fitted=closest(x,z,5)
        if not fitted or fitted[0]>0:continue
        _,px,pz,angle,width,_=fitted
        key,lx,lz=local(px,pz)
        output[key]['joints'].append([lx,lz,round(angle,5),round(width,2)])

    stats={};props=Counter();signs=zebras=0
    for (i,j),value in sorted(output.items()):
        name=f'{i}_{j}'
        if name not in manifest['tiles']:continue
        if len(value['props'])>500:
            value['props']=value['props'][:500]
        for prop in value['props']:props[prop[3]]+=1
        signs+=len(value['signs'])
        zebras+=len(value['zebras'])
        stats[name]=[len(value[k]) for k in ('lanes','props','signs','joints','zebras','rails')]
        (out/f'{name}.json.gz').write_bytes(gzip.compress(json.dumps(value,ensure_ascii=False,separators=(',',':')).encode(),mtime=0))
    meta={'license':'ODbL 1.0','source':'OpenStreetMap via Geofabrik','routesKm':{k:round(v/1000,2) for k,v in surfaces.items()},
          'sizes':stats,'props':dict(props),'junctionSigns':signs,'zebraStripes':zebras,
          'inferredRailsKm':round(sum(reserved)/1000,2),'concreteMedianKm':round(sum(concrete)/1000,2)}
    (out/'manifest.json').write_text(json.dumps(meta,ensure_ascii=False,separators=(',',':')),encoding='utf8')
    print({k:v for k,v in meta.items() if k!='sizes'},len(stats),'tiles',flush=True)


if __name__=='__main__':main()
