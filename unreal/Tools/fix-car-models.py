"""Car model fixes after the paint split:
 - 'Glass': dark cabin surfaces moved to their own see-through material,
 - 'Paint': plain glossy colour (the measured body colour) instead of the noisy baked texture,
 - wheels: tilted / off-centre rims realigned on the axle, rim face kept outside the brake disc.
Usage: python fix-car-models.py FOLDER [car ...] [--preview DIR]   (edits <car>_rig.glb and <car>.glb in place, writes car-paint.json)
"""
import io,json,struct,sys,colorsys
from pathlib import Path
import numpy as np
from PIL import Image

def read(path):
    raw=Path(path).read_bytes();jl=struct.unpack('<I',raw[12:16])[0]
    j=json.loads(raw[20:20+jl]);bl=struct.unpack('<I',raw[20+jl:24+jl])[0]
    return j,bytearray(raw[28+jl:28+jl+bl])
def write(path,j,binary):
    js=json.dumps(j,separators=(',',':')).encode();js+=b' '*((4-len(js)%4)%4);binary+=b'\0'*((4-len(binary)%4)%4)
    Path(path).write_bytes(struct.pack('<III',0x46546C67,2,28+len(js)+len(binary))+struct.pack('<I',len(js))+b'JSON'+js+struct.pack('<I',len(binary))+b'BIN\0'+bytes(binary))
DT={5126:np.float32,5123:np.uint16,5125:np.uint32,5121:np.uint8}
NC={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}
def layout(j,i):
    a=j['accessors'][i];bv=j['bufferViews'][a['bufferView']];n=NC[a['type']];dt=DT[a['componentType']]
    size=np.dtype(dt).itemsize*n;stride=bv.get('byteStride',0) or size;off=bv.get('byteOffset',0)+a.get('byteOffset',0)
    return a,n,dt,size,stride,off
def array(j,binary,i):
    a,n,dt,size,stride,off=layout(j,i)
    raw=np.frombuffer(bytes(binary),np.uint8,count=stride*(a['count']-1)+size,offset=off)
    if stride==size:return raw.view(dt).reshape(a['count'],n).copy()
    return np.lib.stride_tricks.as_strided(raw,(a['count'],size),(stride,1)).copy().view(dt).reshape(a['count'],n)
def store(j,binary,i,V):
    a,n,dt,size,stride,off=layout(j,i);V=np.ascontiguousarray(V,dtype=dt)
    for k in range(a['count']):binary[off+k*stride:off+k*stride+size]=V[k].tobytes()
    if 'min' in a:a['min']=V.min(0).tolist();a['max']=V.max(0).tolist()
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
def mat_index(j,name):
    for i,m in enumerate(j['materials']):
        if m.get('name')==name:return i
    return None
def tri_data(j,binary,p,tex):
    P=array(j,binary,p['attributes']['POSITION']);UV=array(j,binary,p['attributes']['TEXCOORD_0']);I=array(j,binary,p['indices']).reshape(-1,3)
    h,w,_=tex.shape;pts=[UV[I].mean(1)]+[UV[I[:,k]]*.7+UV[I].mean(1)*.3 for k in range(3)]
    cols=np.median(np.stack([tex[np.clip((q[:,1]%1)*h,0,h-1).astype(int),np.clip((q[:,0]%1)*w,0,w-1).astype(int)] for q in pts]),axis=0)
    t=P[I];nrm=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]);area=np.linalg.norm(nrm,axis=1)/2;nrm/=np.maximum(2*area[:,None],1e-12)
    return I,cols,area,t.mean(1),nrm
def srgb_to_linear(c):
    c=np.asarray(c)/255.;return np.where(c<=.04045,c/12.92,((c+.055)/1.055)**2.4)

def body_colour(j,binary,tex):
    pm=mat_index(j,'Paint');cols=[];area=[]
    for m in j['meshes']:
        for p in m['primitives']:
            if p.get('material')==pm:_,c,a,_,_=tri_data(j,binary,p,tex);cols.append(c);area.append(a)
    c=np.concatenate(cols);a=np.concatenate(area)
    return (c*a[:,None]).sum(0)/a.sum()

# Cars whose windows are exactly the colour of the body: windows found from the cabin shape only.
SHAPE_GLASS=('toyota_gr_supra_a90','toyota-gr-supra-a90')
CURRENT=''

def glass(j,binary,tex,paint):
    """Move dark upper-cabin triangles of 'Details' into a new 'Glass' material."""
    dm=mat_index(j,'Details')
    if dm is None or mat_index(j,'Glass') is not None:return 0.
    # Shape-only cars: their black panes were taken for paint, so look in the paint as well.
    within=(dm,mat_index(j,'Paint')) if any(n in CURRENT for n in SHAPE_GLASS) else (dm,)
    prims=[(m,p) for m in j['meshes'] for p in m['primitives'] if p.get('material') in within]
    data=[tri_data(j,binary,p,tex) for _,p in prims]
    C=np.concatenate([d[3] for d in data]);lo,hi=C.min(0),C.max(0)
    total=sum(d[2].sum() for d in data);moved=0.
    gm=len(j['materials']);dark_limit=min(60.,.55*max(paint.max(),20.))
    j['materials'].append({'name':'Glass','alphaMode':'BLEND','doubleSided':True,
        'pbrMetallicRoughness':{'baseColorFactor':[.02,.025,.03,.35],'metallicFactor':0.,'roughnessFactor':.05}})
    length=0 if hi[0]-lo[0]>hi[2]-lo[2] else 2
    # Window panes: grown from clearly dark cabin seeds over neighbouring grey/dark (reflection) triangles.
    # Global vertex ids: primitives may or may not share a position accessor.
    base={};chunks=[];off=0
    for _,p in prims:
        a=p['attributes']['POSITION']
        if a not in base:base[a]=off;Q=array(j,binary,a);chunks.append(Q);off+=len(Q)
    P=np.concatenate(chunks);I=np.concatenate([d[0]+base[p['attributes']['POSITION']] for (_,p),d in zip(prims,data)])
    cols=np.concatenate([d[1] for d in data]);area=np.concatenate([d[2] for d in data]);cen=C;nrm=np.concatenate([d[4] for d in data])
    height=(cen[:,1]-lo[1])/(hi[1]-lo[1]);along=abs(cen[:,length]-(lo[length]+hi[length])/2)/((hi[length]-lo[length])/2)
    value=cols.max(1);chroma=value-cols.min(1);dist=np.linalg.norm(cols-paint,axis=1)
    cand=(height>.45)&(along<.82)&(nrm[:,1]<.95)&~((nrm[:,1]>.82)&(height>.86))&(chroma<45)&((value<dark_limit)|((dist>60)&(value<200)))
    seed=cand&(value<dark_limit)&(height>.68)
    if paint.max()<70:
        # Dark paint: the panes show up as lighter greys (reflections) instead.
        light=(chroma<45)&(value>paint.max()+45)&(value<215)&(height>.45)&(along<.82)&(nrm[:,1]<.95)
        light&=~((nrm[:,1]>.82)&(height>.86))
        cand|=light;seed|=light&(height>.68)
    # Triangle adjacency through welded vertex positions.
    key=np.round(P*2000).astype(np.int64);_,weld=np.unique(key,axis=0,return_inverse=True);weld=weld.ravel()
    W=weld[I];sel=seed.copy()
    for _ in range(60):
        on=np.zeros(weld.max()+1,bool);on[W[sel].ravel()]=True
        grow=cand&~sel&on[W].any(1)
        if not grow.any():break
        sel|=grow
    # Dark cars: the panes are as dark as the body and the search above finds little. Fall back on
    # the shape: the cabin greenhouse above the belt line, sloped or upright, grey or black.
    shape_only=any(n in CURRENT for n in SHAPE_GLASS)
    if shape_only or (area*sel).sum()<.09*area.sum():
        if shape_only:sel[:]=False
        shape=(height>.66)&(along<.62)&(nrm[:,1]<.8)&(nrm[:,1]>-.3)&(chroma<50)&(value<max(paint.max()+40,90))
        sel|=shape
    # Tiny isolated specks are not windows.
    k0=0
    for (m,p),d in zip(prims,data):
        n=len(d[0]);s_=sel[k0:k0+n];k0+=n
        if not s_.any():continue
        moved+=d[2][s_].sum()
        if s_.all():p['material']=gm;continue
        p['indices']=add_indices(j,binary,d[0][~s_].ravel())
        new=json.loads(json.dumps(p));new['material']=gm;new['indices']=add_indices(j,binary,d[0][s_].ravel())
        m['primitives'].append(new)
    return moved/total


def roof_and_rear(j,binary,tex,paint,front):
    """Roof left in 'Details' (dark texture) gets the paint; the sloped dark rear screen behind it becomes glass."""
    dm,pm,gm=mat_index(j,'Details'),mat_index(j,'Paint'),mat_index(j,'Glass')
    allp=[p for m in j['meshes'] for p in m['primitives'] if p.get('material') in(dm,pm,gm)]
    C=np.concatenate([tri_data(j,binary,p,tex)[3] for p in allp]);lo,hi=C.min(0),C.max(0)
    width=(hi[2]-lo[2])/2;mid=(hi[2]+lo[2])/2
    prims=[(m,p) for m in j['meshes'] for p in m['primitives'] if p.get('material')==dm]
    data=[tri_data(j,binary,p,tex) for _,p in prims]
    cen=np.concatenate([d[3] for d in data]);nrm=np.concatenate([d[4] for d in data]);cols=np.concatenate([d[1] for d in data])
    height=(cen[:,1]-lo[1])/(hi[1]-lo[1]);lateral=abs(cen[:,2]-mid)/width
    value=cols.max(1);chroma=value-cols.min(1);plain=(chroma<45)&(value<paint.max()+50)
    roof=plain&(height>.88)&(nrm[:,1]>.85)&(lateral<.75)
    if roof.sum()<20:return 0,0
    x=cen[:,0]*front;roof_x=x[roof];back=np.percentile(roof_x,3)
    dark=value<min(60.,.55*max(paint.max(),20.))
    rear=dark&(chroma<45)&~roof&(height>.74)&(nrm[:,1]>.2)&(nrm[:,1]<.99)&(nrm[:,0]*front<-.12)&(x<back+.05)&(lateral<.7)
    k=0;counts=[0,0]
    for (m,p),d in zip(prims,data):
        n=len(d[0]);r=roof[k:k+n];g=rear[k:k+n];k+=n
        keep=~(r|g)
        if keep.all():continue
        groups=[(r,pm),(g,gm)]
        if not keep.any():
            # whole primitive moves: reuse it for the largest group
            big=max(groups,key=lambda t:t[0].sum());p['indices']=add_indices(j,binary,d[0][big[0]].ravel());p['material']=big[1]
            groups=[t for t in groups if t is not big]
        else:p['indices']=add_indices(j,binary,d[0][keep].ravel())
        for sel,mat in groups:
            if not sel.any():continue
            new=json.loads(json.dumps(p));new['material']=mat;new['indices']=add_indices(j,binary,d[0][sel].ravel());m['primitives'].append(new)
    return d[2].sum() if False else float(np.concatenate([d[2] for d in data])[roof].sum()),float(np.concatenate([d[2] for d in data])[rear].sum())

def lights(j,binary,tex,front,paint):
    """Tail lights (red, at the back) and headlights (clear, at the front) get their own materials."""
    dm,pm=mat_index(j,'Details'),mat_index(j,'Paint')
    if mat_index(j,'TailLight') is not None:return 0,0
    allp=[(m,p) for m in j['meshes'] for p in m['primitives'] if p.get('material') in(dm,pm)]
    data=[tri_data(j,binary,p,tex) for _,p in allp]
    cen=np.concatenate([d[3] for d in data]);lo,hi=cen.min(0),cen.max(0)
    cols=np.concatenate([d[1] for d in data]);nrm=np.concatenate([d[4] for d in data])
    x=(cen[:,0]-(lo[0]+hi[0])/2)/((hi[0]-lo[0])/2)*front;height=(cen[:,1]-lo[1])/(hi[1]-lo[1])
    r,g,b=cols[:,0],cols[:,1],cols[:,2]
    away=np.linalg.norm(cols-paint,axis=1)>70  # never the body colour itself
    red=(r>50)&(r>1.5*g)&(r>1.4*b)&away
    side=abs(cen[:,2]-(lo[2]+hi[2])/2)/((hi[2]-lo[2])/2)
    tail=red&(x<-.72)&(height>.25)&(height<.85)&(nrm[:,0]*front<.3)&(side>.3)
    bright=(cols.max(1)>150)&(cols.max(1)-cols.min(1)<60)&away
    head=bright&(x>.74)&(height>.25)&(height<.8)&(nrm[:,0]*front>-.2)
    tm=len(j['materials']);j['materials'].append({'name':'TailLight','pbrMetallicRoughness':{'baseColorFactor':[.6,0.,0.,1],'metallicFactor':0.,'roughnessFactor':.15},'emissiveFactor':[1.,0.,0.]})
    hm=len(j['materials']);j['materials'].append({'name':'HeadLight','pbrMetallicRoughness':{'baseColorFactor':[.9,.9,.92,1],'metallicFactor':0.,'roughnessFactor':.05},'emissiveFactor':[1.,1.,1.]})
    k=0;area=np.concatenate([d[2] for d in data])
    for (m,p),d in zip(allp,data):
        n=len(d[0]);t=tail[k:k+n];h=head[k:k+n];k+=n
        keep=~(t|h)
        if keep.all():continue
        groups=[(t,tm),(h,hm)]
        if not keep.any():
            big=max(groups,key=lambda q:q[0].sum());p['indices']=add_indices(j,binary,d[0][big[0]].ravel());p['material']=big[1]
            groups=[q for q in groups if q is not big]
        else:p['indices']=add_indices(j,binary,d[0][keep].ravel())
        for sel,mat in groups:
            if not sel.any():continue
            new=json.loads(json.dumps(p));new['material']=mat;new['indices']=add_indices(j,binary,d[0][sel].ravel());m['primitives'].append(new)
    return float(area[tail].sum()),float(area[head].sum())

def plain_paint(j,paint):
    m=j['materials'][mat_index(j,'Paint')];pbr=m.setdefault('pbrMetallicRoughness',{})
    pbr.pop('baseColorTexture',None);pbr.pop('metallicRoughnessTexture',None)
    pbr['baseColorFactor']=[*srgb_to_linear(paint).round(4).tolist(),1.];pbr['metallicFactor']=.55;pbr['roughnessFactor']=.28

def rotation(a,b):
    a=a/np.linalg.norm(a);b=b/np.linalg.norm(b);v=np.cross(a,b);c=a@b
    if np.linalg.norm(v)<1e-9:return np.eye(3)
    K=np.array([[0,-v[2],v[1]],[v[2],0,-v[0]],[-v[1],v[0],0]]);return np.eye(3)+K+K@K/(1+c)

def wheels(j,binary,groups):
    """groups: list of wheel part lists [(primitive, material name)]. Align each wheel's alloy on its tyre."""
    report=[]
    for parts in groups:
        get=lambda name:[p for p,n in parts if n==name]
        tyres,alloys,brakes=get('Tyre_Rubber'),get('Original_Alloy'),get('Brake_and_Barrel')
        if not tyres or not alloys:continue
        T=np.concatenate([array(j,binary,p['attributes']['POSITION']) for p in tyres]).astype(float)
        centre=(T.min(0)+T.max(0))/2;side=1. if centre[2]>0 else -1.;tyre_out=(T[:,2]*side).max()
        A=np.concatenate([array(j,binary,p['attributes']['POSITION']) for p in alloys]).astype(float)
        ac=A.mean(0);w,v=np.linalg.eigh(np.cov((A-ac).T));axis=v[:,0]*np.sign(v[2,0] or 1)
        tilt=np.degrees(np.arccos(min(1,abs(axis[2]))))
        R=rotation(axis,np.array([0,0,1.])) if tilt>2.5 else np.eye(3)
        # Rotate about the alloy centre, then put the hub on the axle.
        def move(V):
            V=(V-ac)@R.T+ac;return V
        A2=move(A);hub=(A2.min(0)+A2.max(0))/2
        shift=np.array([centre[0]-hub[0],centre[1]-hub[1],0.])
        if np.hypot(*shift[:2])<.004:shift[:2]=0
        A2=A2+shift
        out=(A2[:,2]*side).max();inner=(A2[:,2]*side).min()
        target=tyre_out+.01
        dz=side*(target-out)
        if brakes:
            B=np.concatenate([array(j,binary,p['attributes']['POSITION']) for p in brakes]).astype(float)
            brake_out=(B[:,2]*side).max()
            # Spokes must sit outside the brake disc: keep at least 6 cm of rim depth beyond it.
            if out+dz*side< brake_out+.06:dz=side*(brake_out+.06-out)
        if abs(dz)<.004 and tilt<=2.5 and not shift[:2].any():continue
        shift[2]=dz
        # Spokes going deeper than the brake disc face are hidden by it: squeeze the rim depth outside it.
        floor=(brake_out+.012) if brakes else -1e9;top=out*side+0 if False else (out+dz*side)
        deep=(A2[:,2]+dz)*side
        squeeze=deep.min()<floor and top-floor>.02
        def depth(V):
            if not squeeze:return V
            d=V[:,2]*side;lo=deep.min();V=V.copy();V[:,2]=side*(top-(top-d)*(top-floor)/(top-lo));return V
        for p in alloys:
            P=array(j,binary,p['attributes']['POSITION']).astype(float);store(j,binary,p['attributes']['POSITION'],depth(move(P)+shift))
            if R is not np.eye(3) and tilt>2.5:
                for key in ('NORMAL',):
                    if key in p['attributes']:Nn=array(j,binary,p['attributes'][key]).astype(float);store(j,binary,p['attributes'][key],Nn@R.T)
                if 'TANGENT' in p['attributes']:
                    Tg=array(j,binary,p['attributes']['TANGENT']).astype(float);Tg[:,:3]=Tg[:,:3]@R.T;store(j,binary,p['attributes']['TANGENT'],Tg)
        if squeeze:tilt=tilt  # reported below
        report.append(('squeeze ' if squeeze else '')+f"{'av' if centre[0]>0 else 'ar'}{'D' if side>0 else 'G'} tilt {tilt:.0f}deg dz {dz*100:+.1f}cm xy {np.hypot(*shift[:2])*100:.1f}cm")
    return report

def rig_groups(j,binary):
    groups={}
    for m in j['meshes']:
        for p in m['primitives']:
            name=j['materials'][p['material']]['name']
            if name not in('Tyre_Rubber','Original_Alloy','Brake_and_Barrel'):continue
            J=array(j,binary,p['attributes']['JOINTS_0'])[:,0];groups.setdefault(int(np.bincount(J).argmax()),[]).append((p,name))
    return list(groups.values())
def static_groups(j,binary):
    parts=[];tyres=[]
    for m in j['meshes']:
        for p in m['primitives']:
            name=j['materials'][p['material']]['name']
            if name not in('Tyre_Rubber','Original_Alloy','Brake_and_Barrel'):continue
            c=array(j,binary,p['attributes']['POSITION']).mean(0);parts.append((p,name,c))
            if name=='Tyre_Rubber':tyres.append(c)
    groups=[[] for _ in tyres]
    for p,name,c in parts:groups[int(np.argmin([np.linalg.norm(c-t) for t in tyres]))].append((p,name))
    return groups

def fix(path,rig,preview=None):
    global CURRENT;CURRENT=path.name
    j,binary=read(path);pm=mat_index(j,'Paint')
    if pm is None:return path.name+': no Paint material (run split-car-paint.py first)',None
    dm=mat_index(j,'Details');tex=texture(j,binary,j['materials'][dm])
    paint=body_colour(j,binary,tex)
    share=glass(j,binary,tex,paint)
    ra=roof_and_rear(j,binary,tex,paint,1. if rig else -1.)
    li=lights(j,binary,tex,1. if rig else -1.,paint)
    plain_paint(j,paint)
    rep=wheels(j,binary,rig_groups(j,binary) if rig else static_groups(j,binary))
    write(path,j,binary)
    return f'{path.name}: lights {li[0]:.3f}/{li[1]:.3f}m2 roof/rear {ra[0]:.2f}/{ra[1]:.2f}m2 paint {np.round(paint).astype(int).tolist()} glass {share*100:.1f}% wheels {rep}',paint

if __name__=='__main__':
    args=sys.argv[1:];folder=Path(args[0]);cars=args[1:] or [r['vehicle'] for r in json.loads((folder/'rigs.json').read_text())]
    colours=json.loads((folder/'car-paint.json').read_text()) if (folder/'car-paint.json').exists() else {}
    for car in cars:
        for f,rig in ((folder/f"{car.replace('-','_')}_rig.glb",True),(folder/f'{car}.glb',False)):
            msg,paint=fix(f,rig);print(msg)
            if paint is not None and rig:colours[car]=[int(round(x)) for x in paint]
    (folder/'car-paint.json').write_text(json.dumps(colours,indent=1))
