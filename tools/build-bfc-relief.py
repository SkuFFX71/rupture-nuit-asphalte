"""Import IGN LiDAR around mapped places, with smooth regional seams and protected races/bridges."""

from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from io import BytesIO
import gzip
import json
import math
from pathlib import Path
import struct

import numpy as np
from PIL import Image
import requests
from shapely import distance, points
from shapely.geometry import LineString, box
from shapely.ops import unary_union


WMS = 'https://data.geopf.fr/wms-r'
LAYER = 'IGNF_LIDAR-HD_MNT_ELEVATION.ELEVATIONGRIDCOVERAGE.LAMB93'
PLACES = {'Chalon-sur-Saône', 'Louhans-Châteaurenaud', 'Ouroux-sur-Saône', 'Saint-Germain-du-Plain', 'Dole'}
RADIUS = 1625
DIVISIONS = 4
MARGIN = 190


def read_json(path):
    return json.loads(path.read_text(encoding='utf-8'))


def get_raster(place, origin, cache):
    cx, cz = place['x'] + origin[0], place['z'] + origin[1]
    radius = RADIUS + 90
    x, z = math.floor((cx - radius) / 4) * 4, math.floor((cz - radius) / 4) * 4
    side = math.ceil(radius / 2 + 4)
    y = z + side * 4
    path = cache / f'{x}_{z}_{side}.tif'
    if path.is_file():
        raw = path.read_bytes()
    else:
        response = requests.get(WMS, timeout=(12, 55), params={'SERVICE': 'WMS', 'VERSION': '1.3.0',
            'REQUEST': 'GetMap', 'LAYERS': LAYER, 'CRS': 'EPSG:2154', 'STYLES': '', 'FORMAT': 'image/tiff',
            'BBOX': f'{x},{z},{x + side*4},{y}', 'WIDTH': side, 'HEIGHT': side})
        response.raise_for_status()
        raw = response.content
    with Image.open(BytesIO(raw)) as image:
        if image.size != (side, side) or image.mode != 'F':
            raise ValueError(f'MNT inattendu pour {place["name"]}')
        result = np.asarray(image, dtype=np.float32).copy()
    if not path.is_file():
        path.write_bytes(raw)
    return place, result, x-origin[0], y-origin[1]


def raster_sample(raster, west, north, x, z):
    ax, az = (x-west)/4-.5, (north-z)/4-.5
    i, j = np.floor(ax).astype(int), np.floor(az).astype(int)
    i, j = i.clip(0, raster.shape[1]-2), j.clip(0, raster.shape[0]-2)
    a, b = (ax-i).clip(0,1), (az-j).clip(0,1)
    return (raster[j,i]*(1-a)+raster[j,i+1]*a)*(1-b)+(raster[j+1,i]*(1-a)+raster[j+1,i+1]*a)*b


def base_sample(raster, spacing, x, z):
    ax, az = x / spacing, z / spacing
    i, j = np.floor(ax).astype(int).clip(0,raster.shape[1]-2), np.floor(az).astype(int).clip(0,raster.shape[0]-2)
    u, v = ax-i, az-j
    sw, se, nw, ne = raster[j,i], raster[j,i+1], raster[j+1,i], raster[j+1,i+1]
    return np.where(u+v <= 1, sw*(1-u-v)+se*u+nw*v, ne*(u+v-1)+se*(1-v)+nw*(1-u))


def protected_axes(data, tile, tile_data, ox, oz, header, scale, clip, courses):
    path = data / 'bridges' / f'{tile}.json.gz'
    result = [part for line in courses if line.intersects(clip) and not (part := line.intersection(clip)).is_empty]
    if path.is_file():
        for index, _ in json.loads(gzip.decompress(path.read_bytes())):
            x,z,e,n = struct.unpack_from('<4H',tile_data,header+index*12)
            line = LineString([(ox+x/scale,oz+z/scale),(ox+e/scale,oz+n/scale)])
            if line.intersects(clip):
                result.append(line)
    return unary_union(result)


def smooth(value):
    weight=np.clip(value,0,1)
    return weight*weight*(3-2*weight)


def generate(data, cache):
    path = data / 'manifest.json'
    manifest = read_json(path)
    sites = manifest['cities'] + [place for place in read_json(data/'communes-detail.json') if place['name'] in PLACES]
    courses = [LineString(event['points']) for event in read_json(data/'career-races.json')]
    cache.mkdir(parents=True,exist_ok=True)
    with ThreadPoolExecutor(max_workers=4) as pool:
        tasks = [(site,pool.submit(get_raster,site,manifest['origin'],cache)) for site in sites]
        sources=[]
        for site,task in tasks:
            try:
                sources.append(task.result())
                print(site['name'], 'MNT téléchargé', flush=True)
            except (ValueError,OSError,requests.RequestException) as error:
                print(site['name'], str(error), flush=True)
    size, n, scale = manifest['tileSize'], manifest['grid']+1,manifest['scale']
    spacing=size/(n-1)
    step=spacing/DIVISIONS
    ground=manifest.setdefault('localGround',{})
    protected={key for key, value in ground.items() if value.get('asset') and not value.get('lidarPlace')}
    by_tile={}
    for site,raster,west,north in sources:
        x,z=site['x'],site['z']
        for j in range(math.floor((z-RADIUS)/size),math.ceil((z+RADIUS)/size)):
            for i in range(math.floor((x-RADIUS)/size),math.ceil((x+RADIUS)/size)):
                key=f'{i}_{j}'
                if key not in manifest['tiles'] or key in protected:
                    continue
                ox,oz=i*size,j*size
                x0=max(0,math.ceil((x-RADIUS-ox)/spacing)*spacing)
                x1=min(size,math.floor((x+RADIUS-ox)/spacing)*spacing)
                z0=max(0,math.ceil((z-RADIUS-oz)/spacing)*spacing)
                z1=min(size,math.floor((z+RADIUS-oz)/spacing)*spacing)
                area=(x1-x0)*(z1-z0)
                if min(x1-x0,z1-z0)<spacing*5:
                    continue
                current=by_tile.get(key)
                if not current or current[0]<area:
                    by_tile[key]=(area,ox,oz,x0,z0,x1,z1,site,raster,west,north)
    converted=[]
    area=0
    for tile,(_,ox,oz,x0,z0,x1,z1,site,raster,west,north) in sorted(by_tile.items()):
        datafile=data/'tiles'/f'{tile}.bin.gz'
        tile_data=gzip.decompress(datafile.read_bytes())
        old=np.frombuffer(tile_data,dtype='<i2',count=n*n,offset=8).reshape(n,n)*.1
        x,z=np.meshgrid(np.arange(x0,x1+step,step),np.arange(z0,z1+step,step))
        baseline=base_sample(old,spacing,x,z)
        measured=raster_sample(raster,west,north,x+ox,z+oz)
        valid=np.isfinite(measured)&(measured>-30)&(measured<2600)
        if valid.mean()<.78:
            continue
        edge=np.minimum.reduce([x-x0,x1-x,z-z0,z1-z])
        weight=smooth(edge/MARGIN)
        corridor=protected_axes(data,tile,tile_data,ox,oz,8+n*n*2,scale,box(ox+x0-105,oz+z0-105,ox+x1+105,oz+z1+105),courses)
        if not corridor.is_empty:
            gap=distance(points(x+ox,z+oz),corridor)
            weight*=smooth((gap-28)/70)
        terrain=np.asarray(baseline+np.where(valid,measured-baseline,0)*weight,dtype='<f4')
        if np.count_nonzero(weight>.95)<200:
            continue
        assert np.max(np.abs(terrain[edge==0]-baseline[edge==0]))<.00009
        asset=f'data/ground/mnt-{tile}.bin.gz'
        (data.parent/asset).write_bytes(gzip.compress(terrain.tobytes(),compresslevel=7,mtime=0))
        ground.setdefault(tile,{}).update({'relief':{'asset':asset,'origin':[x0,z0],'width':terrain.shape[1],'height':terrain.shape[0],
            'divisions':DIVISIONS},'lidarPlace':site['name']})
        converted.append(tile)
        area+=np.count_nonzero(valid&(weight>.95))*step**2
    manifest['regionalLidar']={'tiles':converted,'places':sorted({ground[key]['lidarPlace'] for key in converted}),
        'coreKm2':round(area/1e6,2),'stepMetres':step}
    path.write_text(json.dumps(manifest,ensure_ascii=False,separators=(',',':')),encoding='utf-8')
    print(manifest['regionalLidar'],flush=True)


def orthophotos(data):
    path=data/'manifest.json'
    manifest=read_json(path)
    size=manifest['tileSize']; ex,ez=manifest['origin']
    def fetch(key):
        info=manifest['localGround'][key]
        relief=info['relief']
        ix,iz=map(int,key.split('_'))
        ax,az=ex+ix*size,ez+iz*size
        step=size/manifest['grid']/relief['divisions']
        left,lower=relief['origin']
        right=left+(relief['width']-1)*step
        upper=lower+(relief['height']-1)*step
        width,height=math.ceil((right-left)/1.65),math.ceil((upper-lower)/1.65)
        response=requests.get(WMS,timeout=(12,65),params={'SERVICE':'WMS','VERSION':'1.3.0','REQUEST':'GetMap',
            'LAYERS':'ORTHOIMAGERY.ORTHOPHOTOS','CRS':'EPSG:2154','STYLES':'','FORMAT':'image/jpeg',
            'BBOX':f'{ax+left},{az+lower},{ax+right},{az+upper}','WIDTH':width,'HEIGHT':height})
        response.raise_for_status()
        asset=f'data/ground/ortho-{key}.webp'
        with Image.open(BytesIO(response.content)) as image:
            if image.size!=(width,height):
                raise ValueError(f'Orthophoto inattendue pour {key}')
            image.convert('RGB').save(data.parent/asset,quality=80,method=6)
        return {'asset':asset,'bounds':[left,lower,right,upper]}
    done=[]
    with ThreadPoolExecutor(max_workers=4) as pool:
        tasks=[(key,pool.submit(fetch,key)) for key in manifest['regionalLidar']['tiles']]
        for key,task in tasks:
            try:
                manifest['localGround'][key].update(task.result())
                done.append(key)
                print(key,'BD ORTHO',flush=True)
            except (ValueError,OSError,requests.RequestException) as error:
                print(key,str(error),flush=True)
    manifest['regionalLidar']['orthophotos']=done
    path.write_text(json.dumps(manifest,ensure_ascii=False,separators=(',',':')),encoding='utf-8')


if __name__=='__main__':
    parser=ArgumentParser(description=__doc__)
    parser.add_argument('--data',type=Path,default=Path(__file__).resolve().parents[1]/'bfc/data')
    parser.add_argument('--cache',type=Path)
    parser.add_argument('--orthophotos',action='store_true')
    args=parser.parse_args()
    if args.cache:
        generate(args.data,args.cache)
    if args.orthophotos:
        orthophotos(args.data)
    if not args.cache and not args.orthophotos:
        parser.error('Provide --cache to build relief, or --orthophotos for existing relief tiles.')
