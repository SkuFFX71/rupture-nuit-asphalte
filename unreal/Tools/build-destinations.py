"""Build travel destinations snapped to a real, paved, driveable road in the regional dataset."""
import pathlib,json,struct,zlib,math,sys
from functools import lru_cache
folder=pathlib.Path(sys.argv[1])
source=pathlib.Path(__file__).resolve().parents[2]/'bfc/data'
region=json.loads((folder/'index.json').read_text())
manifest=json.loads((source/'manifest.json').read_text())
communes=json.loads((source/'communes-detail.json').read_text())
names=['L’Abergement-Sainte-Colombe','Chalon-sur-Saône','Saint-Germain-du-Bois','Louhans','Beaune','Dijon','Dole','Lons-le-Saunier','Mâcon','Le Creusot','Autun','Besançon','Nevers','Auxerre','Belfort','Montbéliard','Vesoul']
by_name={c['name']:c for c in manifest['cities']}
by_name.update({c['name']:c for c in communes})
by_name[names[0]]={'name':names[0],'x':3277,'z':-40012}
available={(c['x'],c['z']) for c in region['chunks']}
@lru_cache(maxsize=24)
def read(x,z):
    raw=(folder/f'{x}_{z}.rup').read_bytes()
    b=zlib.decompress(raw[4:])
    nr=struct.unpack_from('<I',b,4)[0]
    h=struct.unpack_from('<4225h',b,16)
    roads=list(struct.iter_unpack('<HHHHI',b[16+8450:16+8450+nr*12]))
    return h,roads
def height(h,x,z):
    u=max(0,min(64,x/62.5));v=max(0,min(64,z/62.5))
    i=min(63,int(u));j=min(63,int(v));u-=i;v-=j;k=j*65+i
    return .1*((1-u-v)*h[k]+u*h[k+1]+v*h[k+65] if u+v<=1 else (u+v-1)*h[k+66]+(1-v)*h[k+1]+(1-u)*h[k+65])
result=[]
for name in names:
    if name not in by_name:continue
    pt=by_name[name];x,z=pt['x'],pt['z'];cx,cz=math.floor(x/4000),math.floor(z/4000)
    best=None
    for a in range(cx-1,cx+2):
        for b in range(cz-1,cz+2):
            if (a,b) not in available:continue
            h,roads=read(a,b)
            for ax,az,bx,bz,meta in roads:
                kind=meta&255;flags=meta>>24;width=((meta>>8)&255)*.1
                if kind<2 or kind>7 or width<4.2 or flags&4 or ((meta>>16)&255) in (1,2):continue
                ax,az,bx,bz=[v*.25 for v in (ax,az,bx,bz)]
                dx,dz=bx-ax,bz-az;length=math.hypot(dx,dz)
                if length<8:continue
                t=max(.15,min(.85,((x-a*4000-ax)*dx+(z-b*4000-az)*dz)/length**2))
                px,pz=ax+t*dx,az+t*dz
                off=min(1.2,width*.2)
                px+=dz/length*off;pz-=dx/length*off
                if not(1<=px<=3999 and 1<=pz<=3999):continue
                dist=math.hypot(px+a*4000-x,pz+b*4000-z)
                if best is None or dist<best[0]:
                    best=(dist,{'name':name,'east':round(px+a*4000,3),'north':round(pz+b*4000,3),'height':round(height(h,px,pz),3),'dirEast':dx/length,'dirNorth':dz/length,'sector':[a,b],'snapDistance':round(dist,2)})
    if best and best[0]<2500:result.append(best[1])
if region['complete'] and len(result)<10:raise RuntimeError('Insufficient destinations')
(folder/'destinations.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
region['destinations']=len(result)
(folder/'index.json').write_text(json.dumps(region,separators=(',',':')),encoding='utf-8')
print('Regional destinations:',len(result),', '.join(c['name'] for c in result))
