#!/usr/bin/env python3
"""Build a compact alpha-cutout crown texture from ambientCG LeafSet023 (CC0)."""
from pathlib import Path
from PIL import Image,ImageChops,ImageFilter
import urllib.request,zipfile,io,re,random,math
from collections import deque
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'bfc/data/world-materials'
ASSET='LeafSet023'
url='https://ambientcg.com/get?file='+ASSET+'_1K-PNG.zip'
req=urllib.request.Request(url,headers={'User-Agent':'RuptureWorldEngine/1.3'})
with urllib.request.urlopen(req,timeout=90) as response:
    raw=response.read(40*1024*1024+1)
if len(raw)>40*1024*1024: raise ValueError('Asset exceeds 40 MB')
with zipfile.ZipFile(io.BytesIO(raw)) as z:
    names=z.namelist()
    print('Maps:',names,flush=True)
    def load(pattern):
        name=next((n for n in names if re.search(pattern,n,re.I)),None)
        return Image.open(io.BytesIO(z.read(name))).copy() if name else None
    color=load(r'_Color\.(png|jpg)$')
    opacity=load(r'_(Opacity|Alpha|Mask)\.(png|jpg)$')
    if color is None: raise ValueError('Missing color map')
    if opacity is None:
        if 'A' not in color.getbands(): raise ValueError('No leaf opacity map')
        opacity=color.getchannel('A')
    opacity=opacity.convert('L').resize(color.size)
    leaf=color.convert('RGBA');leaf.putalpha(opacity)
# Find connected leaf components on a reduced opacity mask.
size=256
mask=opacity.resize((size,size)).point(lambda p:255 if p>90 else 0)
px=mask.load();seen=set();boxes=[]
for y in range(size):
    for x in range(size):
        if not px[x,y] or (x,y) in seen: continue
        q=deque([(x,y)]);seen.add((x,y));left=right=x;top=bottom=y;n=0
        while q:
            a,b=q.popleft();n+=1
            left=min(left,a);right=max(right,a);top=min(top,b);bottom=max(bottom,b)
            for c,d in ((a-1,b),(a+1,b),(a,b-1),(a,b+1)):
                if 0<=c<size and 0<=d<size and px[c,d] and (c,d) not in seen:
                    seen.add((c,d));q.append((c,d))
        if n>45:
            sx=leaf.width/size;sy=leaf.height/size
            boxes.append((max(0,int((left-2)*sx)),max(0,int((top-2)*sy)),min(leaf.width,math.ceil((right+3)*sx)),min(leaf.height,math.ceil((bottom+3)*sy))))
parts=[leaf.crop(box) for box in boxes]
if not parts:
    box=leaf.getbbox()
    if not box: raise ValueError('Empty opacity')
    parts=[leaf.crop(box)]
rng=random.Random(631)
canvas=Image.new('RGBA',(512,512),(55,80,30,0))
for i in range(90):
    angle=rng.random()*math.tau;r=math.sqrt(rng.random())*.81
    x=int(256+math.cos(angle)*r*252);y=int(256+math.sin(angle)*r*230)
    item=rng.choice(parts).copy()
    dim=rng.randint(53,110)
    item.thumbnail((dim,dim),Image.Resampling.LANCZOS)
    item=item.rotate(rng.uniform(0,360),resample=Image.Resampling.BICUBIC,expand=True)
    canvas.alpha_composite(item,(x-item.width//2,y-item.height//2))
alpha=canvas.getchannel('A')
if not 0.18 < sum(alpha.histogram()[128:])/(512*512) < .96: raise ValueError('Unexpected alpha coverage')
OUT.mkdir(parents=True,exist_ok=True)
canvas.save(OUT/'foliage-cluster.png',optimize=True)
print('Leaf texture imported:',ASSET,'components',len(parts),flush=True)
