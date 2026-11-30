#!/usr/bin/env python3
"""Build a compact CC0 PBR atlas from ambientCG 1K JPG packages. Requires Pillow."""
import argparse, io, json, pathlib, re, tempfile, urllib.request, zipfile
from PIL import Image, ImageOps
ROOT=pathlib.Path(__file__).resolve().parents[1]
OUT=ROOT/'bfc/data/world-materials'
def get_zip(asset,cache):
    path=cache/(asset+'_1K-JPG.zip')
    if not path.exists():
        req=urllib.request.Request('https://ambientcg.com/get?file='+path.name,headers={'User-Agent':'RuptureWorldEngine/0.3'})
        with urllib.request.urlopen(req,timeout=90) as r: data=r.read(40*1024*1024+1)
        if len(data)>40*1024*1024 or not zipfile.is_zipfile(io.BytesIO(data)): raise ValueError('Invalid ZIP: '+asset)
        path.write_bytes(data)
    return path
def read_map(z,kind):
    suffix={'color':'Color','normal':'NormalGL','rough':'Roughness'}[kind]
    names=[n for n in z.namelist() if re.search(r'_'+suffix+r'\.(jpg|jpeg|png)$',n,re.I)]
    if not names: raise ValueError('Missing '+kind+' in '+str(z.filename))
    with Image.open(io.BytesIO(z.read(names[0]))) as im: return im.convert('RGB').resize((992,992),Image.Resampling.LANCZOS)
def padded(im):
    tile=Image.new('RGB',(1024,1024));tile.paste(im,(16,16))
    tile.paste(im.crop((976,0,992,992)),(0,16));tile.paste(im.crop((0,0,16,992)),(1008,16))
    tile.paste(tile.crop((0,992,1024,1008)),(0,0));tile.paste(tile.crop((0,16,1024,32)),(0,1008))
    return tile
def build(cache):
    cfg=json.loads((OUT/'catalogue.json').read_text(encoding='utf-8'));cache.mkdir(parents=True,exist_ok=True)
    order=cfg['atlas']['order'];maps={k:Image.new('RGB',(cfg['atlas']['width'],cfg['atlas']['height'])) for k in ('color','normal','rough')};images={}
    for name in sorted(set(order)):
        asset=cfg['materials'][name]['asset'];print('Import',name,asset,flush=True)
        with zipfile.ZipFile(get_zip(asset,cache)) as z: images[name]={k:padded(read_map(z,k)) for k in maps}
    for i,name in enumerate(order):
        for k,atlas in maps.items():atlas.paste(images[name][k],((i%4)*1024,(i//4)*1024))
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        for k,atlas in maps.items():atlas.save(pathlib.Path(tmp)/('atlas-'+k+'.jpg'),quality=92,subsampling=0,optimize=True)
        for name,spec in cfg['surfaces'].items():
            with zipfile.ZipFile(get_zip(spec['asset'],cache)) as z:
                im=read_map(z,'color')
            im.save(pathlib.Path(tmp)/('surface-'+name+'.jpg'),quality=92,optimize=True)
            if name=='grass':
                detail=ImageOps.grayscale(im).point(lambda x: round(150+x*.39)).convert('RGB')
                detail.save(pathlib.Path(tmp)/'surface-grass-detail.jpg',quality=92,optimize=True)
        for p in pathlib.Path(tmp).glob('*.jpg'):p.replace(OUT/p.name)
    print('3 atlas PBR generated in',OUT)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--cache',type=pathlib.Path,default=ROOT/'.world-material-cache');args=p.parse_args();build(args.cache)
