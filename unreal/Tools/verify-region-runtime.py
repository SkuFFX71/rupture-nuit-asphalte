import json, pathlib,struct,zlib,sys
folder=pathlib.Path(sys.argv[1]);m=json.loads((folder/'index.json').read_text());seen=set();roads=buildings=0;traffic=[0,0]
for c in m['chunks']:
    k=(c['x'],c['z']);assert k not in seen;seen.add(k)
    f=folder/f'{k[0]}_{k[1]}.rup';raw=f.read_bytes();assert len(raw)==c['bytes']
    b=zlib.decompress(raw[4:]);assert len(b)==struct.unpack_from('<I',raw)[0]
    magic,nr,nb,grid=struct.unpack_from('<4sIII',b);assert magic==b'RUP1' and grid==64 and nr==c['roads'] and nb==c['buildings']
    p=16+65*65*2+nr*12;nf=0
    for _ in range(nb):
        nv,nt,h,typ,rise,nh=struct.unpack_from('<HHHBBH',b,p);p+=10
        assert nv>=3 and nt%3==0 and nt>=3
        holes=struct.unpack_from(f'<{nh}H',b,p);p+=nh*2;assert all(0<x<nv for x in holes)
        p+=nv*4
        tri=struct.unpack_from(f'<{nt}H',b,p);p+=nt*2;assert max(tri)<nv;nf+=nt//3
    assert p==len(b) and nf==c['roofTriangles'];roads+=nr;buildings+=nb
    if 'trafficRoutes' in m:
        routes=json.loads((folder/f'{k[0]}_{k[1]}.routes.json').read_text())
        for j,kind in enumerate(('cars','feet')):
            assert len(routes[kind])==c['traffic'][j] and len(routes[kind])<=(48 if j==0 else 24)
            traffic[j]+=len(routes[kind])
            for route in routes[kind]:
                assert len(route['points'])>=2 and 0<route['speed']<=50
                assert all(len(p)==2 and all(-2<=v<=4002 for v in p) for p in route['points'])
assert len(seen)==m['sourceTiles']*4 and roads==m['roads'] and buildings==m['buildings']
if m['complete']:assert m['sourceTiles']==1005 and m['sourceBuildings']==2684721
if 'trafficRoutes' in m:assert traffic==m['trafficRoutes'];print('VERIFIED regional traffic',traffic)
print('VERIFIED',len(seen),'chunks,',roads,'road pieces,',buildings,'buildings;',m['sourceBuildings']-buildings,'degenerate/unsupported source footprints')

if 'destinations' in m:
    import math
    destinations=json.loads((folder/'destinations.json').read_text())
    assert len({d['name'] for d in destinations})==len(destinations)==m['destinations']
    if m['complete']:assert len(destinations)>=10
    for d in destinations:
        assert tuple(d['sector']) in seen and tuple(d['sector'])==(math.floor(d['east']/4000),math.floor(d['north']/4000))
        assert all(math.isfinite(d[k]) for k in ('east','north','height','dirEast','dirNorth','snapDistance'))
        assert abs(math.hypot(d['dirEast'],d['dirNorth'])-1)<.00001 and 0<=d['snapDistance']<2500
    print('VERIFIED destinations',len(destinations))
