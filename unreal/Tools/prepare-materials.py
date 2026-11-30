"""True 2K/4K textures from original CC0 packages, no upscaling."""
import argparse, io, json, pathlib, urllib.request, urllib.parse, zipfile, time
from PIL import Image
p=argparse.ArgumentParser()
p.add_argument('--source',type=pathlib.Path,required=True)
p.add_argument('--out',type=pathlib.Path,required=True)
p.add_argument('--tiles',required=True)
p.add_argument('--cache',type=pathlib.Path)
p.add_argument('--resolution',choices=['1K','2K','4K'],default='2K')
a=p.parse_args()
src=a.source/'world-materials';dst=a.out/'textures';dst.mkdir(parents=True,exist_ok=True)
cfg=json.loads((src/'catalogue.json').read_text(encoding='utf-8'))
maps={k:Image.open(src/f'atlas-{k}.jpg').convert('RGB') for k in ('color','normal','rough')}
cell=cfg['atlas']['cell'];gutter=cfg['atlas']['gutter'];cols=cfg['atlas']['width']//cell
assert all(im.size==(cfg['atlas']['width'],cfg['atlas']['height']) for im in maps.values())
result={}
def store(name,im,rough=False):
    if rough: im=Image.merge('RGB',(Image.new('L',im.size,255),im.convert('L'),Image.new('L',im.size,0)))
    im.convert('RGB').save(dst/(name+'.jpg'),quality=95,subsampling=0)
    return 'textures/'+name+'.jpg'
def download_package(asset,resolution):
    filename=f'{asset}_{resolution}-JPG.zip';print('Import original PBR',filename,flush=True);cache=(a.cache or a.out/'cache')/filename;cache.parent.mkdir(parents=True,exist_ok=True)
    if not cache.exists():
        url='https://ambientcg.com/get?'+urllib.parse.urlencode({'file':filename})
        for attempt in range(3):
            try:
                req=urllib.request.Request(url,headers={'User-Agent':'RuptureWorldEngine/0.3'})
                with urllib.request.urlopen(req,timeout=120) as r: raw=r.read(150_000_001)
                if len(raw)>150_000_000:raise ValueError('Texture archive too large')
                with zipfile.ZipFile(io.BytesIO(raw)) as z:
                    if z.testzip():raise ValueError('Invalid texture archive')
                temp=cache.with_suffix('.tmp');temp.write_bytes(raw);temp.replace(cache);break
            except Exception:
                if attempt==2:raise
                time.sleep(2**attempt)
    with zipfile.ZipFile(cache) as z:
        def read(suffix):
            name=next(n for n in z.namelist() if n.endswith('_'+suffix+'.jpg'))
            if z.getinfo(name).file_size>100_000_000:raise ValueError('Texture file too large')
            im=Image.open(io.BytesIO(z.read(name))).convert('RGB')
            print(asset,suffix,im.size,flush=True)
            return im
        return {'color':read('Color'),'normal':read('NormalGL'),'rough':read('Roughness')}
def download(asset):
    minimum=int(a.resolution[0])*1024
    errors=[]
    # Rectangular textures may have a shorter side below target in nominal 2K archives.
    # Try their original 4K package before failing. Never enlarge a texture.
    for resolution in ([a.resolution,'4K'] if a.resolution=='2K' else [a.resolution]):
        try:
            images=download_package(asset,resolution)
            if any(min(im.size)<minimum for im in images.values()):
                raise ValueError('Short side below target: '+str({k:im.size for k,im in images.items()}))
            if len({im.size for im in images.values()})!=1:raise ValueError('PBR map sizes differ')
            for im in images.values():im.thumbnail((minimum*2,minimum*2),Image.Resampling.LANCZOS)
            if any(min(im.size)<minimum for im in images.values()):
                # Preserve native aspect ratio if a very wide scan cannot be reduced.
                images=download_package(asset,resolution)
            return images
        except Exception as exc:
            errors.append(str(exc));print('PBR source retry:',asset,resolution,exc,flush=True)
    raise RuntimeError('No verified '+a.resolution+' source for '+asset+': '+'; '.join(errors))
for i,key in enumerate(cfg['atlas']['order']):
    x=i%cols*cell;y=i//cols*cell
    textures={k:im.crop((x+gutter,y+gutter,x+cell-gutter,y+cell-gutter)) for k,im in maps.items()} if a.resolution=='1K' else download(cfg['materials'][key]['asset'])
    result['pbr_'+str(i)]={k:store(f'pbr_{i}_{k}',im,k=='rough') for k,im in textures.items()}
    result['pbr_'+str(i)]['asset']=cfg['materials'][key]['asset']
for key in ('asphalt','gravel','grass'):
    if a.resolution=='1K': result[key]={'color':store(key,Image.open(src/f'surface-{key}.jpg')),'roughness':.9}
    else: result[key]={k:store(f'{key}_{k}',im,k=='rough') for k,im in download(cfg['surfaces'][key]['asset']).items()}
result['metal']={'factor':[.52,.55,.57,1],'metal':.45,'roughness':.48}
result['trim']={'factor':[.58,.55,.50,1]}
result['water']={'factor':[.08,.20,.25,1],'metal':.1,'roughness':.16}
manifest=json.loads((a.source/'manifest.json').read_text(encoding='utf-8'))
for key in a.tiles.split(','):
    ground=manifest.get('localGround',{}).get(key,{})
    if ground.get('asset'):
        f=a.source.parent/ground['asset']
        if f.is_file():
            name='ortho_'+key.replace('-','m')
            result[name]={'color':store(name,Image.open(f)),'roughness':.95}
(a.out/'materials.json').write_text(json.dumps(result,indent=2),encoding='utf-8')
print('PBR prepared:',a.resolution,len(result),'materials')
