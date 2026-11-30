#!/usr/bin/env python3
"""Fit conservative rectangular roof profiles from IGN MNS + MNT GeoTIFFs in Lambert-93.
Creates a native ZIP patch (source 0: fitted/estimated), never modifies the game.
"""
import argparse,gzip,json,math,pathlib,struct,zipfile
import numpy as np
import rasterio
ROOT=pathlib.Path(__file__).resolve().parents[1]
def footprints(path,scale,pad,ox,oz):
    raw=gzip.decompress(path.read_bytes()); assert raw[:4]==b'BFCB'
    n=struct.unpack_from('<I',raw,4)[0];i=8
    for _ in range(n):
        ident,h,kind=struct.unpack_from('<QHB',raw,i);rings=raw[i+13];i+=14;parts=[]
        for _ in range(rings):
            k=struct.unpack_from('<H',raw,i)[0];i+=2
            pts=np.frombuffer(raw,dtype='<u2',count=k*2,offset=i).reshape(-1,2).astype(float)/scale-pad
            i+=k*4;parts.append(pts+[ox,oz])
        if kind<=1 and len(parts)==1 and len(parts[0])==4:yield str(ident),parts[0],h*.1
def fit_profile(pts,sample,ground):
    # Reject irregular rectangles and weak raster coverage rather than inventing measurements.
    p=np.asarray(pts,dtype=float)
    if p.shape!=(4,2) or not np.isfinite(p).all() or not np.isfinite(ground):return None
    edges=np.roll(p,-1,axis=0)-p;l=np.linalg.norm(edges,axis=1)
    if min(l)<4 or max(l)>60 or max(abs(np.sum(edges*np.roll(edges,-1,axis=0),axis=1)/(l*np.roll(l,-1))))>.12:return None
    if abs(l[0]-l[2])>.12*max(l) or abs(l[1]-l[3])>.12*max(l):return None
    a2,b2=p[1]-p[0],p[2]-p[0]
    if a2[0]*b2[1]-a2[1]*b2[0]>0:p=p[::-1]
    if np.linalg.norm(p[1]-p[0])<np.linalg.norm(p[2]-p[1]):p=np.roll(p,-1,axis=0)
    a,b,d,e=p;u=b-a;v=e-a;center=(p.min(axis=0)+p.max(axis=0))/2
    uv=np.array([(i,j) for i in np.linspace(.12,.88,9) for j in np.linspace(.12,.88,9)])
    xy=a+uv[:,0,None]*u+uv[:,1,None]*v;z=np.asarray(sample(xy),dtype=float)-ground
    ok=np.isfinite(z)&(z>1.8)&(z<45)
    if ok.sum()<65:return None
    v=uv[ok,1];z=z[ok];ridge=1-2*abs(v-.5)
    X=np.column_stack([np.ones(len(z)),ridge]);coef=np.linalg.lstsq(X,z,rcond=None)[0]
    residual=z-X@coef;mask=abs(residual-np.median(residual))<=max(.5,3*np.median(abs(residual-np.median(residual))))
    if mask.sum()<55:return None
    eave,rise=np.linalg.lstsq(X[mask],z[mask],rcond=None)[0]
    flat=float(np.median(z[mask]));err=float(np.sqrt(np.mean((z[mask]-flat)**2)));ferr=float(np.sqrt(np.mean((z[mask]-X[mask]@[eave,rise])**2)))
    if ferr>1.1 and err>.65:return None
    if not np.isfinite([eave,rise,flat,err,ferr]).all():return None
    if .45<rise<6 and eave>2 and ferr<err*.85:
        vertices=[[*q,eave] for q in p]+[[*((a+e)/2),eave+rise],[*((b+d)/2),eave+rise]]
        faces=[0,1,5,0,5,4,3,4,5,3,5,2];walls=[0,1,1,5,5,2,2,3,3,4,4,0]
    else:
        if err>.75 or flat<2:return None
        vertices=[[*q,flat] for q in p];faces=[0,1,2,0,2,3];walls=[0,1,1,2,2,3,3,0]
    packed=[int(round(x)) for q in vertices for x in ((q[0]-center[0])*1000,(q[1]-center[1])*1000,q[2]*100)]
    return [0,packed,faces,walls]
def sampler(ds):
    if ds.crs is None or ds.crs.to_epsg()!=2154:raise ValueError('Expected EPSG:2154')
    if max(abs(ds.res[0]),abs(ds.res[1]))>1:raise ValueError('Roof rasters need <=1 m resolution')
    def fn(coords):
        vals=[]
        for x,y in coords:
            if not (ds.bounds.left<=x<ds.bounds.right and ds.bounds.bottom<y<=ds.bounds.top):vals.append(np.nan);continue
            val=next(ds.sample([(x,y)],masked=True))[0];vals.append(np.nan if np.ma.is_masked(val) or not np.isfinite(val) or val<-30 or val>3000 else float(val))
        return np.array(vals)
    return fn
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--mnt',required=True,type=pathlib.Path);p.add_argument('--mns',required=True,type=pathlib.Path);p.add_argument('--tile',required=True);p.add_argument('--output',type=pathlib.Path,default=pathlib.Path('world-engine-lidar.zip'));a=p.parse_args()
    data=ROOT/'bfc/data';cfg=json.loads((data/'manifest.json').read_text());bm=json.loads((data/'buildings/manifest.json').read_text());rm=json.loads((data/'roofs/manifest.json').read_text())
    if a.tile not in bm['tiles']:raise ValueError('Unknown tile')
    ix,iz=map(int,a.tile.split('_'));origin=cfg['origin'];ox=origin[0]+ix*cfg['tileSize'];oz=origin[1]+iz*cfg['tileSize']
    rp=data/'roofs'/(a.tile+'.json.gz');existing=json.loads(gzip.decompress(rp.read_bytes())) if rp.exists() else {}
    protected={str(x) for specs in bm.get('models',{}).values() for spec in (specs if isinstance(specs,list) else [specs]) for x in spec.get('parts',[])}|{'159850797056','127653708288','127654144512','127653701632'}
    out={};attempted=0
    with rasterio.open(a.mnt) as dtm,rasterio.open(a.mns) as dsm:
        ground,surface=sampler(dtm),sampler(dsm)
        for ident,pts,h in footprints(data/'buildings'/(a.tile+'.bin.gz'),bm['scale'],bm['pad'],ox,oz):
            if ident in protected or ident in existing:continue
            center=(pts.min(axis=0)+pts.max(axis=0))/2
            if not(dsm.bounds.left<=center[0]<dsm.bounds.right and dsm.bounds.bottom<center[1]<=dsm.bounds.top):continue
            g=ground([center])[0]
            if not np.isfinite(g):continue
            attempted+=1;fit=fit_profile(pts,surface,g)
            if fit:out[ident]=fit
    if not out:raise SystemExit('No reliable new profiles; no patch produced.')
    report={'source':'User-supplied IGN MNT/MNS GeoTIFF, Lambert-93','classification':'source 0: roof model fitted from raster, not certified measured reconstruction','tile':a.tile,'attempted':attempted,'new':len(out),'mnt':a.mnt.name,'mns':a.mns.name}
    with zipfile.ZipFile(a.output,'w',compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr('bfc/data/roofs/'+a.tile+'.json.gz',gzip.compress(json.dumps(out,separators=(',',':')).encode(),mtime=0));z.writestr('world-engine-report.json',json.dumps(report,indent=2))
    print(report)
if __name__=='__main__':main()
