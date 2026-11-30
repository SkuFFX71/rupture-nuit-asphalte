"""Generate deterministic, bounded local traffic itineraries from the packed real road network."""
import pathlib, json, struct, zlib, random, math, sys
root=pathlib.Path(sys.argv[1])
m=json.loads((root/'index.json').read_text())
totals=[0,0]
def build(graph,foot,rng):
    # Round-robin spatial buckets prevents all routes being concentrated in one town.
    buckets={}
    for p in graph:buckets.setdefault((p[0]//2000,p[1]//2000),[]).append(p)
    for b in buckets.values():rng.shuffle(b)
    keys=sorted(buckets);rng.shuffle(keys)
    seeds=[]
    for n in range(8):
        for k in keys:
            if len(buckets[k])>n:seeds.append(buckets[k][n])
    paths=[];used=[]
    for start in seeds:
        if len(paths)>=(24 if foot else 48):break
        if any(math.dist(start,p)<(160 if foot else 440) for p in used):continue
        chain=[start];visited={start};dist=0.
        for _ in range(160):
            here=chain[-1];opts=[p for p in graph[here] if p not in visited]
            if not opts:break
            if len(chain)>1:
                prev=chain[-2];dx,dz=here[0]-prev[0],here[1]-prev[1];l=math.hypot(dx,dz)
                opts.sort(key=lambda p:(dx*(p[0]-here[0])+dz*(p[1]-here[1]))/(l*math.dist(here,p)))
                nxt=opts[-1] if rng.random()<.8 else rng.choice(opts)
            else:nxt=rng.choice(opts)
            dist+=math.dist(here,nxt);chain.append(nxt);visited.add(nxt)
            if dist> (1000 if foot else 5600):break
        if dist<(160 if foot else 1000):continue
        pts=[]
        for j,p in enumerate(chain):
            a=chain[max(0,j-1)];b=chain[min(len(chain)-1,j+1)]
            dx,dz=b[0]-a[0],b[1]-a[1];l=math.hypot(dx,dz) or 1
            off=0 if foot else min(5,graph[p][chain[j+1] if j+1<len(chain) else chain[j-1]]*.24*4)
            pts.append([round((p[0]+dz/l*off)/4,2),round((p[1]-dx/l*off)/4,2)])
        used.append(start);paths.append({'points':pts,'speed':4.8 if foot else rng.choice([30,35,40,45])})
    return paths
for c in m['chunks']:
    x,z=c['x'],c['z'];name=f'{x}_{z}'
    raw=(root/(name+'.rup')).read_bytes();b=zlib.decompress(raw[4:])
    nr=struct.unpack_from('<I',b,4)[0]
    graphs=[{},{}]
    for ax,az,bx,bz,meta in struct.iter_unpack('<HHHHI',b[16+65*65*2:16+65*65*2+nr*12]):
        a=(ax,az);q=(bx,bz);kind=meta&255;flags=meta>>24;width=((meta>>8)&255)*.1;surface=(meta>>16)&255
        if a==q or flags&4 or kind>9:continue
        foot=kind>=8
        if not foot and (kind<2 or surface in (1,2) or width<4.2 or flags&1):continue
        if foot and width>4:continue
        g=graphs[int(foot)];g.setdefault(a,{})[q]=width;g.setdefault(q,{})[a]=width
    rng=random.Random((x*73856093)^(z*19349663))
    cars=build(graphs[0],False,rng);feet=build(graphs[1],True,rng)
    f=root/(name+'.routes.json');f.write_text(json.dumps({'cars':cars,'feet':feet},separators=(',',':')),encoding='utf-8')
    c['traffic']=[len(cars),len(feet)]
    totals[0]+=len(cars);totals[1]+=len(feet)
m['trafficRoutes']=totals
(root/'index.json').write_text(json.dumps(m,separators=(',',':')),encoding='utf-8')
print('Regional traffic:',totals[0],'vehicle routes,',totals[1],'walking routes')
