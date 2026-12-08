"""Tidy the body materials of the generated car models after the paint split:
 - small stray patches (a few triangles of 'Details' on the hood, of 'Paint' in a window...) take the
   material that surrounds them,
 - jagged borders between paint, glass and trims are smoothed (majority of the neighbouring triangles).
Lights are kept as they are. Edits <car>.glb and <car>_rig.glb in place.
Usage: python clean-car-labels.py FOLDER [car ...] [--dry]
"""
import json,sys
from collections import defaultdict,Counter,deque
from pathlib import Path
import importlib.util
import numpy as np

_spec=importlib.util.spec_from_file_location('fx',str(Path(__file__).with_name('fix-car-models.py')))
fx=importlib.util.module_from_spec(_spec);_spec.loader.exec_module(fx)

BODY={'Paint','Glass','Details','TailLight','HeadLight'}
LIGHTS={'TailLight','HeadLight'}
# Patch size (m²) below which a region takes the surrounding material.
MIN_AREA={'Details':.05,'Glass':.04,'Paint':.03}

def clean(path,dry=False):
    j,binary=fx.read(path)
    changed=0
    for mesh in j['meshes']:
        groups=defaultdict(list)
        for p in mesh['primitives']:
            if j['materials'][p['material']].get('name') in BODY:groups[p['attributes']['POSITION']].append(p)
        for pos,prims in groups.items():
            if len(prims)<2:continue
            P=fx.array(j,binary,pos).astype(np.float64)
            tris=[];labels=[]
            for k,p in enumerate(prims):
                I=fx.array(j,binary,p['indices']).reshape(-1,3);tris.append(I);labels+= [k]*len(I)
            T=np.concatenate(tris);L=np.array(labels)
            names=[j['materials'][p['material']]['name'] for p in prims]
            # Weld positions so the UV seams do not cut the surface into pieces.
            _,weld=np.unique(np.round(P,4),axis=0,return_inverse=True);W=weld.reshape(-1)[T]
            V=P[T];area=.5*np.linalg.norm(np.cross(V[:,1]-V[:,0],V[:,2]-V[:,0]),axis=1)
            edges=defaultdict(list)
            for t,(a,b,c) in enumerate(W):
                for u,v in ((a,b),(b,c),(c,a)):edges[(min(u,v),max(u,v))].append(t)
            nb=[[] for _ in range(len(T))]
            for ts in edges.values():
                if 2<=len(ts)<=4:
                    for x in ts:
                        for y in ts:
                            if x!=y:nb[x].append(y)
            light=np.array([names[l] in LIGHTS for l in L])
            # 1. Small patches take the surrounding material.
            for _ in range(6):
                seen=np.zeros(len(T),bool);moved=0
                for s in range(len(T)):
                    if seen[s]:continue
                    comp=[s];seen[s]=True;q=deque([s])
                    while q:
                        x=q.popleft()
                        for y in nb[x]:
                            if not seen[y] and L[y]==L[s]:seen[y]=True;comp.append(y);q.append(y)
                    name=names[L[s]]
                    if name in LIGHTS or area[comp].sum()>=MIN_AREA.get(name,.03):continue
                    around=Counter(L[y] for x in comp for y in nb[x] if L[y]!=L[s] and not light[y])
                    if not around:continue
                    L[comp]=around.most_common(1)[0][0];moved+=len(comp)
                changed+=moved
                if not moved:break
            # 2. Smooth the borders: a triangle surrounded mostly by another material joins it.
            for _ in range(3):
                new=L.copy()
                for t in range(len(T)):
                    if light[t] or len(nb[t])<3:continue
                    c=Counter(L[y] for y in nb[t] if not light[y])
                    if not c:continue
                    lab,n=c.most_common(1)[0]
                    if lab!=L[t] and n>=2 and n>=len(nb[t])-1:new[t]=lab
                changed+=int((new!=L).sum());L=new
            if not dry:
                for k,p in enumerate(prims):
                    if (L==k).any():p['indices']=fx.add_indices(j,binary,T[L==k])
                    else:mesh['primitives'].remove(p)
            print(f'  {Path(path).name}: '+', '.join(f'{names[k]} {int((L==k).sum())}' for k in range(len(prims))))
    if not dry:fx.write(path,j,binary)
    return changed

def main():
    args=[a for a in sys.argv[1:] if not a.startswith('--')];dry='--dry' in sys.argv
    folder=Path(args[0]);cars=args[1:] or json.loads((folder/'car-paint.json').read_text()).keys()
    for car in cars:
        for f in (folder/f'{car}.glb',folder/f"{car.replace('-','_')}_rig.glb"):
            if f.exists():print(car,f.name,'changed',clean(f,dry))
main()
