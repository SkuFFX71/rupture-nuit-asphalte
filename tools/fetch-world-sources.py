#!/usr/bin/env python3
"""World Engine V0.4 – download planned IGN data to a separate workspace.
Standard library + Pillow. Never writes the Rupture map or manifests.
"""
import argparse, concurrent.futures, hashlib, io, json, pathlib, time, urllib.parse, urllib.request
from PIL import Image
LAYERS={'mnt':('IGNF_LIDAR-HD_MNT_ELEVATION.ELEVATIONGRIDCOVERAGE.LAMB93','image/tiff',4,'.tif'),
        'ortho':('ORTHOIMAGERY.ORTHOPHOTOS','image/jpeg',2,'.jpg')}
def checked(job):
    kind=job['kind'];layer,fmt,step,ext=LAYERS[kind]
    bbox=job['bbox']
    if len(bbox)!=4 or not all(type(v)==int for v in bbox):raise ValueError('BBOX invalid')
    x,z,e,n=bbox
    if e-x!=1024 or n-z!=1024 or not (0<x<1400000 and 6000000<z<7300000):raise ValueError('BBOX invalid')
    size=1024//step;key=f'{kind}_{x}_{z}'
    if job['key']!=key:raise ValueError('Invalid key')
    q={'SERVICE':'WMS','VERSION':'1.3.0','REQUEST':'GetMap','LAYERS':layer,'CRS':'EPSG:2154','STYLES':'','FORMAT':fmt,'BBOX':','.join(map(str,bbox)),'WIDTH':size,'HEIGHT':size}
    return key,ext,size,'https://data.geopf.fr/wms-r?'+urllib.parse.urlencode(q)
def validate(raw,kind,size):
    with Image.open(io.BytesIO(raw)) as im:
        im.load()
        if im.size!=(size,size):raise ValueError('Unexpected dimensions')
        if kind=='mnt' and im.mode!='F':raise ValueError('MNT is not float32 elevation')
        if kind=='ortho' and im.format!='JPEG':raise ValueError('Expected JPEG')
def fetch(job,out):
    key,ext,size,url=checked(job);path=out/(key+ext)
    if path.exists():
        try:
            raw=path.read_bytes();validate(raw,job['kind'],size)
            return {'key':key,'status':'cached','file':path.name,'sha256':hashlib.sha256(raw).hexdigest(),'bbox':job['bbox'],'crs':'EPSG:2154','width':size,'height':size}
        except (OSError,ValueError):pass
    for attempt in range(3):
        try:
            req=urllib.request.Request(url,headers={'User-Agent':'RuptureWorldEngine/0.4'})
            with urllib.request.urlopen(req,timeout=60) as response:raw=response.read(12_000_001)
            if len(raw)>12_000_000:raise ValueError('Raster too large')
            validate(raw,job['kind'],size)
            tmp=path.with_suffix(path.suffix+'.tmp');tmp.write_bytes(raw);tmp.replace(path)
            return {'key':key,'status':'downloaded','file':path.name,'sha256':hashlib.sha256(raw).hexdigest(),'bbox':job['bbox'],'crs':'EPSG:2154','width':size,'height':size}
        except Exception as e:
            if attempt==2:return {'key':key,'status':'error','message':str(e)}
            time.sleep(2**attempt)
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('plan',type=pathlib.Path);parser.add_argument('--out',type=pathlib.Path,default=pathlib.Path('world-engine-sources'));parser.add_argument('--max-jobs',type=int,default=40);parser.add_argument('--execute',action='store_true');args=parser.parse_args()
    plan=json.loads(args.plan.read_text(encoding='utf-8'));jobs=plan['jobs']
    if plan.get('crs')!='EPSG:2154' or len(jobs)>2000 or not 1<=args.max_jobs<=2000:raise ValueError('Invalid plan')
    keys=[checked(j)[0] for j in jobs]
    if len(set(keys))!=len(keys):raise ValueError('Duplicate jobs')
    print(f'{len(jobs)} requests; limit this run: {args.max_jobs}')
    if not args.execute:print('Dry run. Add --execute to download.');return
    args.out.mkdir(parents=True,exist_ok=True)
    report=args.out/'acquisition-report.json';previous={}
    if report.exists():previous={r['key']:r for r in json.loads(report.read_text(encoding='utf-8')).get('results',[])}
    ordered=sorted(jobs,key=lambda j:(previous.get(j['key'],{}).get('status') in ('downloaded','cached') and (args.out/(j['key']+LAYERS[j['kind']][3])).exists()))
    results=[]
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        for result in pool.map(lambda j:fetch(j,args.out),ordered[:args.max_jobs]):
            results.append(result);print(result['key'],result['status'],flush=True)
    previous.update({r['key']:r for r in results})
    report.write_text(json.dumps({'source':'IGN / Licence Ouverte 2.0','crs':'EPSG:2154','results':list(previous.values())},indent=2),encoding='utf-8')
    if any(r['status']=='error' for r in results):raise SystemExit(2)
if __name__=='__main__':main()
