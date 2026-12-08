"""Rims sticking out of the tyres: move each wheel's alloy back so its lip sits 3 cm outside the tyre.

Usage: python fix-rim-offsets.py FOLDER [car ...]   (edits <car>_rig.glb and <car>.glb in place)
"""
import json,struct,sys
from pathlib import Path
import numpy as np

KEEP=.03        # normal lip outside the tyre wall (m)
THRESHOLD=.05   # only fix rims sticking out more than this

def read(path):
    raw=Path(path).read_bytes();jl=struct.unpack('<I',raw[12:16])[0]
    j=json.loads(raw[20:20+jl]);bl=struct.unpack('<I',raw[20+jl:24+jl])[0]
    return j,bytearray(raw[28+jl:28+jl+bl])
def write(path,j,binary):
    js=json.dumps(j,separators=(',',':')).encode();js+=b' '*((4-len(js)%4)%4);binary+=b'\0'*((4-len(binary)%4)%4)
    Path(path).write_bytes(struct.pack('<III',0x46546C67,2,28+len(js)+len(binary))+struct.pack('<I',len(js))+b'JSON'+js+struct.pack('<I',len(binary))+b'BIN\0'+bytes(binary))
def view(j,binary,i,count_only=False):
    a=j['accessors'][i];bv=j['bufferViews'][a['bufferView']]
    n={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}[a['type']]
    dt={5126:'f',5123:'H',5125:'I',5121:'B'}[a['componentType']];size=struct.calcsize('<'+dt)
    stride=bv.get('byteStride',0) or size*n;off=bv.get('byteOffset',0)+a.get('byteOffset',0)
    return [off+k*stride for k in range(a['count'])],n,dt
def array(j,binary,i):
    offs,n,dt=view(j,binary,i);return np.array([struct.unpack_from(f'<{n}{dt}',binary,o) for o in offs])
def shift(j,binary,i,dz):
    offs,_,_=view(j,binary,i);a=j['accessors'][i]
    V=np.array([struct.unpack_from('<3f',binary,o) for o in offs],dtype=np.float32);V[:,2]+=dz
    for o,v in zip(offs,V):struct.pack_into('<3f',binary,o,*v)
    a['min']=V.min(0).tolist();a['max']=V.max(0).tolist()
def alloy(j,p):return 'alloy' in j['materials'][p['material']].get('name','').lower()

def fix(folder,car):
    rig=folder/f"{car.replace('-','_')}_rig.glb";static=folder/f"{car}.glb"
    j,b=read(rig);skin=j['skins'][0];ibm=array(j,b,skin['inverseBindMatrices']).reshape(-1,4,4)
    moves={}
    for k in range(1,len(skin['joints'])):
        centre=np.linalg.inv(ibm[k].T)[:3,3];side=1. if centre[2]>0 else -1.
        parts=[]
        for m in j['meshes']:
            for p in m['primitives']:
                J=array(j,b,p['attributes']['JOINTS_0'])[:,0];sel=J==k
                if not sel.any():continue
                V=array(j,b,p['attributes']['POSITION'])[sel]-centre
                parts.append((p,(V[:,2]*side).max(),np.hypot(V[:,0],V[:,1]).max()))
        tyre=max(parts,key=lambda t:t[2])[1]
        for p,out,_ in parts:
            if alloy(j,p)and out-tyre>THRESHOLD:
                dz=-side*(out-tyre-KEEP);shift(j,b,p['attributes']['POSITION'],dz)
                moves[(np.sign(centre[0]),side)]=dz
    if not moves:print(car,'ok');return
    write(rig,j,b)
    # Static variant: same car turned round (X flipped), one primitive per wheel part.
    j,b=read(static);done=0
    for m in j['meshes']:
        for p in m['primitives']:
            if not alloy(j,p):continue
            V=array(j,b,p['attributes']['POSITION']);key=(-np.sign(V[:,0].mean()),np.sign(V[:,2].mean()))
            if abs(V[:,0].mean())>.8 and key in moves:shift(j,b,p['attributes']['POSITION'],moves[key]);done+=1
    write(static,j,b)
    print(car,'rims moved (cm):',{f'{"front" if k[0]>0 else "rear"} {"right" if k[1]>0 else "left"}':round(v*100,1) for k,v in moves.items()},'static parts',done)

folder=Path(sys.argv[1])
cars=sys.argv[2:] or [r['vehicle'] for r in json.loads((folder/'rigs.json').read_text())]
for car in cars:fix(folder,car)
