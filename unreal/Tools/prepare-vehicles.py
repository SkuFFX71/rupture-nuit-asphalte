"""Copy every existing local car LOD and avatar. Never silently omit a broken GLB."""
import pathlib, json, shutil, struct, sys
root=pathlib.Path(__file__).resolve().parents[2];out=pathlib.Path(sys.argv[1]);dest=out/'library';dest.mkdir(parents=True,exist_ok=True)
sources=sorted((root/'bfc/cars').glob('*.glb'))
# Pack Unreal : versions statiques des voitures (les *_rig.glb articulés sont importés séparément).
pack=sorted(p for p in (root/'unreal/VehiclePack').glob('*.glb') if not p.stem.endswith('_rig'))
known={p.stem for p in sources}
sources+=[p for p in pack if p.stem not in known]
sources+=sorted(p for p in (root/'bfc/bibliotheque-3d/selection').glob('*.glb') if p.name.startswith(('family-sedan','estate-car','suv')))
sources+=sorted((root/'bfc/avatars').glob('*.glb'))
records=[]
for f in sources:
    with f.open('rb') as stream:
        magic,version,length=struct.unpack('<4sII',stream.read(12));size,kind=struct.unpack('<I4s',stream.read(8))
        assert magic==b'glTF' and version==2 and length==f.stat().st_size and kind==b'JSON',f
        g=json.loads(stream.read(size));assert g.get('meshes'),f
    target=dest/f.name;shutil.copy2(f,target)
    role='human' if f.parent.name=='avatars' else 'player' if f.parent.name in ('cars','VehiclePack') else 'traffic'
    records.append({'file':str(target.relative_to(out)).replace('\\','/'),'name':f.stem,'role':role,'skins':len(g.get('skins',[])),'meshes':len(g['meshes']),'textures':len(g.get('textures',[])),'bytes':length})
assert len([a for a in records if a['role']=='player'])>=5
assert any(a['role']=='human' for a in records)
(out/'vehicle-library.json').write_text(json.dumps(records,indent=2),encoding='utf-8')
for a in records:print(a)
