"""Split each car's single 'Bodywork' material into 'Paint' (the body colour) and 'Details'
(glass, lights, grilles, trims...), so a garage repaint only changes the bodywork.

The body colour is found from the texture: the most common non-black colour over the surface.
Usage: python split-car-paint.py FOLDER [car ...] [--preview DIR]
"""
import io,json,struct,sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw

def read(path):
    raw=Path(path).read_bytes();jl=struct.unpack('<I',raw[12:16])[0]
    j=json.loads(raw[20:20+jl]);bl=struct.unpack('<I',raw[20+jl:24+jl])[0]
    return j,bytearray(raw[28+jl:28+jl+bl])
def write(path,j,binary):
    js=json.dumps(j,separators=(',',':')).encode();js+=b' '*((4-len(js)%4)%4);binary+=b'\0'*((4-len(binary)%4)%4)
    Path(path).write_bytes(struct.pack('<III',0x46546C67,2,28+len(js)+len(binary))+struct.pack('<I',len(js))+b'JSON'+js+struct.pack('<I',len(binary))+b'BIN\0'+bytes(binary))
def array(j,binary,i):
    a=j['accessors'][i];bv=j['bufferViews'][a['bufferView']]
    n={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}[a['type']]
    dt={5126:np.float32,5123:np.uint16,5125:np.uint32,5121:np.uint8}[a['componentType']]
    size=np.dtype(dt).itemsize*n;stride=bv.get('byteStride',0) or size;off=bv.get('byteOffset',0)+a.get('byteOffset',0)
    raw=np.frombuffer(bytes(binary),np.uint8,count=stride*(a['count']-1)+size,offset=off)
    if stride==size:return raw.view(dt).reshape(a['count'],n)
    return np.lib.stride_tricks.as_strided(raw,(a['count'],size),(stride,1)).copy().view(dt).reshape(a['count'],n)
def add_indices(j,binary,indices):
    binary+=b'\0'*((4-len(binary)%4)%4);off=len(binary);data=indices.astype(np.uint32).tobytes();binary+=data
    j['bufferViews'].append({'buffer':0,'byteOffset':off,'byteLength':len(data),'target':34963})
    j['accessors'].append({'bufferView':len(j['bufferViews'])-1,'componentType':5125,'count':int(indices.size),'type':'SCALAR'})
    j['buffers'][0]['byteLength']=len(binary)
    return len(j['accessors'])-1
def texture(j,binary,material):
    ti=material['pbrMetallicRoughness']['baseColorTexture']['index'];img=j['images'][j['textures'][ti]['source']]
    bv=j['bufferViews'][img['bufferView']];o=bv.get('byteOffset',0)
    return np.asarray(Image.open(io.BytesIO(bytes(binary[o:o+bv['byteLength']]))).convert('RGB')).astype(np.float32)

def split(path,preview=None):
    j,binary=read(path)
    body=[i for i,m in enumerate(j['materials']) if m.get('name')=='Bodywork']
    if not body:return f'{path.name}: no Bodywork material'
    b=body[0];tex=texture(j,binary,j['materials'][b]);h,w,_=tex.shape
    prims=[(m,p) for m in j['meshes'] for p in m['primitives'] if p.get('material')==b]
    samples=[]
    for m,p in prims:
        P=array(j,binary,p['attributes']['POSITION']);UV=array(j,binary,p['attributes']['TEXCOORD_0']);I=array(j,binary,p['indices']).reshape(-1,3)
        pts=[UV[I].mean(1)]+[UV[I[:,k]]*.7+UV[I].mean(1)*.3 for k in range(3)]
        cols=np.median(np.stack([tex[np.clip((q[:,1]%1)*h,0,h-1).astype(int),np.clip((q[:,0]%1)*w,0,w-1).astype(int)] for q in pts]),axis=0)
        t=P[I];area=np.linalg.norm(np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]),axis=1)/2
        nrm=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]);nrm/=np.maximum(np.linalg.norm(nrm,axis=1,keepdims=True),1e-9)
        samples.append((m,p,I,cols,area,UV,t.mean(1),nrm))
    cols=np.concatenate([s[3] for s in samples]);area=np.concatenate([s[4] for s in samples])
    centres=np.concatenate([s[6] for s in samples]);normals=np.concatenate([s[7] for s in samples])
    # Reference surfaces: bonnet and boot lid (flat, high, away from the roof that may be glass).
    lo,hi=centres.min(0),centres.max(0);length=np.argmax((hi-lo)[[0,2]])*2
    along=(centres[:,length]-(lo[length]+hi[length])/2)/max(hi[length]-lo[length],1e-6)
    top=(abs(normals[:,1])>.8)&(centres[:,1]>lo[1]+.5*(hi[1]-lo[1]))&(abs(along)>.18)&(abs(along)<.45)
    value=cols.max(1);chroma=cols.max(1)-cols.min(1)
    # Body colour: biggest colour bin by area among non-black surfaces (black cars: among all).
    q=(cols//24).astype(int);keys,inv=np.unique(q,axis=0,return_inverse=True);inv=inv.ravel()
    weight=np.bincount(inv,weights=area*top,minlength=len(keys))
    if weight.max()<=0:weight=np.bincount(inv,weights=area*(value>40),minlength=len(keys))
    top=keys[weight.argmax()]*24+12
    near=np.linalg.norm(cols-top,axis=1)<40
    centre=(cols[near]*area[near,None]).sum(0)/area[near].sum()
    dist=np.linalg.norm(cols-centre,axis=1)
    paint_all=dist<(38 if centre.max()>60 else 22)
    if centre.max()-centre.min()>30:
        # Coloured paint: same hue, any shade from shadowed edges to highlights.
        import colorsys
        hue=lambda c:np.array([colorsys.rgb_to_hsv(*(x/255.))[0] for x in c])
        h0=colorsys.rgb_to_hsv(*(centre/255.))[0];hh=hue(cols)
        dh=np.minimum(abs(hh-h0),1-abs(hh-h0))
        sat=(cols.max(1)-cols.min(1))/np.maximum(cols.max(1),1)
        paint_all|=(dh<.07)&(sat>.35)&(cols.max(1)>.45*centre.max())
    share=area[paint_all].sum()/area.sum()
    # Materials: original becomes 'Details', a copy becomes 'Paint'.
    paint_mat=json.loads(json.dumps(j['materials'][b]));paint_mat['name']='Paint'
    j['materials'][b]['name']='Details';j['materials'].append(paint_mat);pm=len(j['materials'])-1
    k=0
    for m,p,I,c,a,UV,_,_ in samples:
        sel=paint_all[k:k+len(I)];k+=len(I)
        if sel.all():p['material']=pm;continue
        if not sel.any():continue
        p['indices']=add_indices(j,binary,I[~sel].ravel())
        new=json.loads(json.dumps(p));new['material']=pm;new['indices']=add_indices(j,binary,I[sel].ravel())
        m['primitives'].append(new)
    write(path,j,binary)
    if preview:
        im=Image.fromarray(tex.astype(np.uint8)).resize((1024,1024));d=ImageDraw.Draw(im,'RGBA');k=0
        for m,p,I,c,a,UV,_,_ in samples:
            sel=paint_all[k:k+len(I)];k+=len(I)
            for tri in UV[I[sel]]:d.polygon([(float(u%1*1024),float(v%1*1024)) for u,v in tri],fill=(255,0,255,90))
        im.save(Path(preview)/(path.stem+'_paint.png'))
    return f'{path.name}: body colour {np.round(centre).astype(int).tolist()}, paint {share*100:.0f}% of the surface'

args=[a for a in sys.argv[1:]];preview=None
if '--preview' in args:i=args.index('--preview');preview=args[i+1];del args[i:i+2]
folder=Path(args[0]);cars=args[1:] or [r['vehicle'] for r in json.loads((folder/'rigs.json').read_text())]
for car in cars:
    for f in (folder/f"{car.replace('-','_')}_rig.glb",folder/f'{car}.glb'):
        print(split(f,preview))
