#!/usr/bin/env python3
"""Build a compact CC0 PBR atlas from ambientCG 1K JPG packages. Requires Pillow."""
import argparse, io, json, pathlib, re, tempfile, urllib.request, zipfile
from PIL import Image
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
    with Image.open(io.BytesIO(z.read(names[0]))) as im: return im.convert('RGB').resize((496,496),Image.Resampling.LANCZOS)
def padded(im):
    tile=Image.new('RGB',(512,512));tile.paste(im,(8,8))
    tile.paste(im.crop((488,0,496,496)),(0,8));tile.paste(im.crop((0,0,8,496)),(504,8))
    tile.paste(tile.crop((0,496,512,504)),(0,0));tile.paste(tile.crop((0,8,512,16)),(0,504))
    return tile
def build(cache):
    cfg=json.loads((OUT/'catalogue.json').read_text(encoding='utf-8'));cache.mkdir(parents=True,exist_ok=True)
    order=cfg['atlas']['order'];maps={k:Image.new('RGB',(1536,1024)) for k in ('color','normal','rough')};images={}
    for name in sorted(set(order)):
        asset=cfg['materials'][name]['asset'];print('Import',name,asset,flush=True)
        with zipfile.ZipFile(get_zip(asset,cache)) as z: images[name]={k:padded(read_map(z,k)) for k in maps}
    for i,name in enumerate(order):
        for k,atlas in maps.items():atlas.paste(images[name][k],((i%3)*512,(i//3)*512))
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        for k,atlas in maps.items():atlas.save(pathlib.Path(tmp)/('atlas-'+k+'.jpg'),quality=92,subsampling=0,optimize=True)
        for k in maps:(pathlib.Path(tmp)/('atlas-'+k+'.jpg')).replace(OUT/('atlas-'+k+'.jpg'))
    print('3 atlas PBR generated in',OUT)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--cache',type=pathlib.Path,default=ROOT/'.world-material-cache');args=p.parse_args();build(args.cache)
