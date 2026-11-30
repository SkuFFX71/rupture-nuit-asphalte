#!/usr/bin/env python3
"""Merge World Engine ZIP; never overwrite existing roofs or overrides."""
import argparse,gzip,json,pathlib,re,zipfile,tempfile,struct
ROOT=pathlib.Path(__file__).resolve().parents[1]
FAMILIES={'stone','bresse','brick','modern','urban','workshop','barn','civic'}
def require(ok,msg):
    if not ok: raise ValueError(msg)
def profile_ok(p):
    if not isinstance(p,list) or len(p)!=4 or p[0]!=0:return False
    v,f,w=p[1:]
    return (all(isinstance(a,list) for a in (v,f,w)) and len(v)>=9 and len(v)%3==0 and len(f)>=3 and len(f)%3==0 and len(w)%2==0 and all(type(x)==int and abs(x)<100000000 for x in v) and all(type(x)==int and 0<=x<len(v)//3 for x in f+w))
def facade_ok(s):
    return isinstance(s,dict) and s.get('family') in FAMILIES and type(s.get('variant'))==int and 0<=s['variant']<=6 and s.get('source')=='estimated'
def building_ids(path):
    raw=gzip.decompress(path.read_bytes());require(raw[:4]==b'BFCB','Bad footprint header')
    n=struct.unpack_from('<I',raw,4)[0];i=8;ids=set()
    for _ in range(n):
        ident=struct.unpack_from('<Q',raw,i)[0];rings=raw[i+13];i+=14;ids.add(str(ident))
        for _ in range(rings):
            k=struct.unpack_from('<H',raw,i)[0];i+=2+4*k
    return ids
def run(root,patch,write=False):
    directory=root/'bfc/data/roofs';directory.mkdir(parents=True,exist_ok=True)
    manifest=json.loads((directory/'manifest.json').read_text(encoding='utf-8'));buildings=json.loads((root/'bfc/data/buildings/manifest.json').read_text(encoding='utf-8'))
    protected={str(x) for specs in buildings.get('models',{}).values() for spec in (specs if isinstance(specs,list) else [specs]) for x in spec.get('parts',[])}
    protected.update(['159850797056','127653708288','127654144512','127653701632'])
    out={};added=styles=0
    with zipfile.ZipFile(patch) as z:
        require(len(z.infolist())<=50,'Too many files')
        for entry in z.infolist():
            name=entry.filename
            if name in ('world-engine-report.json','bfc/data/roofs/manifest.json'):continue
            match=re.fullmatch(r'bfc/data/roofs/(-?\d+_-?\d+)\.json\.gz',name)
            require(match is not None,'Unexpected path: '+name)
            key=match.group(1);require(key in buildings['tiles'],'Unknown tile: '+key)
            require(entry.file_size<=15_000_000,'Oversize tile')
            with gzip.GzipFile(fileobj=z.open(entry)) as gz: raw=gz.read(50_000_001)
            require(len(raw)<=50_000_000,'Oversize inflated tile')
            incoming=json.loads(raw);require(isinstance(incoming,dict),'Bad tile')
            dest=directory/(key+'.json.gz');require(dest not in out,'Duplicate tile')
            existing=json.loads(gzip.decompress(dest.read_bytes())) if dest.exists() else {}
            ids=building_ids(root/'bfc/data/buildings'/(key+'.bin.gz'))
            for ident,p in incoming.items():
                if ident=='__facades':continue
                if ident in existing or ident in protected:continue
                require(ident in ids,'Unknown building ID '+ident)
                require(profile_ok(p),'Invalid new procedural roof '+ident)
                existing[ident]=p;added+=1
            sm=existing.get('__facades',{})
            for ident,s in incoming.get('__facades',{}).items():
                if ident in sm or ident in protected:continue
                require(ident in ids,'Unknown facade ID '+ident)
                require(facade_ok(s),'Invalid facade '+ident)
                sm[ident]=s;styles+=1
            if sm:existing['__facades']=sm
            out[dest]=gzip.compress(json.dumps(existing,separators=(',',':')).encode(),mtime=0)
            manifest['tiles'][key]=sum(k!='__facades' for k in existing)
    manifest['modeled']=int(manifest.get('modeled',0))+added;manifest['total']=int(manifest.get('total',0))+added
    print(f'{len(out)} tuiles, {added} nouveaux toits, {styles} façades. Existing data kept.')
    if not write:print('Dry run. Add --apply to write files.');return added,styles
    with tempfile.TemporaryDirectory(dir=directory) as tmp:
        t=pathlib.Path(tmp)
        for path,data in out.items():(t/path.name).write_bytes(data)
        (t/'manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf-8')
        for path in out:(t/path.name).replace(path)
        (t/'manifest.json').replace(directory/'manifest.json')
    return added,styles
if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('patch',type=pathlib.Path);parser.add_argument('--apply',action='store_true');args=parser.parse_args();run(ROOT,args.patch,args.apply)
