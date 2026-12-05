import json, pathlib, sys, math
root=pathlib.Path(sys.argv[1]);library=json.loads((root/'vehicle-library.json').read_text());r=json.loads((root/'traffic-routes.json').read_text())
players={x['name'] for x in library if x['role']=='player'}
# 5 voitures du jeu navigateur + toutes les versions statiques du pack Unreal (unreal/VehiclePack).
pack={p.stem for p in (pathlib.Path(__file__).resolve().parents[1]/'VehiclePack').glob('*.glb') if not p.stem.endswith('_rig')}
assert len(players)>=5 and pack<=players,('Missing pack cars',sorted(pack-players))
assert len([x for x in library if x['role']=='traffic'])==5
assert len([x for x in library if x['role']=='human' and x['skins']>0])>=1
assert all((root/x['file']).stat().st_size==x['bytes'] for x in library)
assert all(x.get('assembledParts',0)>=2 and x['meshes']==1 and (root/x['sourceFile']).stat().st_size==x['sourceBytes'] for x in library if x['role']=='traffic')
assert r['segments']>0 and len(r['cars'])>0
assert all(math.isfinite(x) for x in r['spawn']+list(r['heading']))
for route in r['cars']+r['feet']:
    pts=route['points'];assert len(pts)>=2
    assert all(len(p)==2 and all(math.isfinite(x) for x in p) for p in pts)
    assert all(math.dist(a,b)<1000 for a,b in zip(pts,pts[1:])),route
print('Gameplay data verified:',len(library),'GLBs,',len(r['cars']),'car routes,',len(r['feet']),'foot routes')
