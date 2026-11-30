"""Deterministic routes derived from native BFC road segments. No inferred traffic lights."""
import json, math, random, pathlib
def build_routes(folder,manifest,radius=2800):
    ox,oz,_=manifest['origin'];nodes={};graph={False:{},True:{}};segments=[]
    for tile in manifest['tiles']:
        tx,tz=tile['origin'];data=json.loads((folder/tile['layers']).read_text())['roads']
        for k in range(0,len(data),5):
            ax,az,bx,bz,meta=data[k:k+5]
            a=(round(tx+ax/4,2),round(tz+az/4,2));b=(round(tx+bx/4,2),round(tz+bz/4,2))
            length=math.dist(a,b);kind=meta&255;surface=(meta>>16)&255;flags=meta>>24;width=((meta>>8)&255)*.1
            if length<.8 or min(math.dist(a,(ox,oz)),math.dist(b,(ox,oz)))>radius:continue
            if flags&4:continue
            foot=kind>=8
            if not foot and (kind<2 or kind>7 or surface or width<4.2 or flags&1):continue
            if foot and width>4:continue
            for u,v in ((a,b),(b,a)):
                graph[foot].setdefault(u,{})[v]=width
            if not foot:segments.append((a,b,width))
    if not segments:raise ValueError('No eligible paved road near spawn')
    def closest(seg):
        a,b,_=seg;dx=b[0]-a[0];dz=b[1]-a[1]
        t=max(0,min(1,((ox-a[0])*dx+(oz-a[1])*dz)/(dx*dx+dz*dz)))
        pt=(a[0]+t*dx,a[1]+t*dz)
        return math.dist(pt,(ox,oz)),pt,(dx,dz)
    _,spawn,heading=min(map(closest,segments),key=lambda q:q[0])
    rnd=random.Random(1376);reserved=[]
    def routes(foot,count):
        g=graph[foot];seeds=list(g);rnd.shuffle(seeds)
        seeds.sort(key=lambda p:abs(math.dist(p,(ox,oz))-(180 if foot else 450)))
        result=[]
        for start in seeds:
            if len(result)>=count:break
            if any(math.dist(start,p)<(35 if foot else 90) for p in reserved):continue
            path=[start];visited={start};dist=0
            for _ in range(220):
                current=path[-1]
                options=[n for n in g.get(current,{}) if n not in visited]
                if not options:break
                if len(path)>1:
                    prev=path[-2];u=(current[0]-prev[0],current[1]-prev[1]);ul=math.hypot(*u)
                    options.sort(key=lambda n:(u[0]*(n[0]-current[0])+u[1]*(n[1]-current[1]))/(ul*math.dist(current,n)))
                    nxt=options[-1] if rnd.random()<.78 else rnd.choice(options)
                else:nxt=rnd.choice(options)
                dist+=math.dist(current,nxt);path.append(nxt);visited.add(nxt)
                if dist>(300 if foot else 1900):break
            if dist<(35 if foot else 300):continue
            # Keep right, averaging adjacent tangents at vertices.
            points=[]
            for j,pt in enumerate(path):
                before=path[max(0,j-1)];after=path[min(len(path)-1,j+1)]
                dx,dz=after[0]-before[0],after[1]-before[1];l=math.hypot(dx,dz) or 1
                off=0 if foot else min(1.25,min(g[path[j-1]][pt] if j else 5,g[pt][path[j+1]] if j+1<len(path) else 5)*.24)
                points.append([pt[0]+dz/l*off-ox,pt[1]-dx/l*off-oz])
            reserved.append(start);result.append({'points':points,'speed':4.8 if foot else rnd.choice([30,35,40,45])})
        return result
    return {'spawn':[spawn[0]-ox,spawn[1]-oz],'heading':heading,'cars':routes(False,24),'feet':routes(True,8),'segments':len(segments)}
if __name__=='__main__':
    import sys
    folder=pathlib.Path(sys.argv[1]);m=json.loads((folder/'manifest.json').read_text())
    result=build_routes(folder,m)
    (folder/'traffic-routes.json').write_text(json.dumps(result),encoding='utf-8')
    print('Road traffic:',len(result['cars']),'routes;',len(result['feet']),'walking paths;',result['segments'],'eligible segments')
