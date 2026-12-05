"""UE 5.6 editor only: generate the visual pilot map, never overwrite an existing level."""
import json, os, pathlib, re, math, shutil, tempfile, traceback, datetime, unreal
if os.environ.get('RUPTURE_HEADLESS')!='1':unreal.EditorPythonScripting.set_keep_python_script_alive(True)
folder=pathlib.Path(os.environ.get('RUPTURE_EXPORT',str(pathlib.Path(unreal.Paths.project_dir())/'Generated'/'Pilot'))).resolve()
statefile=folder/'unreal-import-state.json'
def write_state(state,message,**extra):
    statefile.parent.mkdir(parents=True,exist_ok=True)
    tmp=statefile.with_suffix('.tmp')
    tmp.write_text(json.dumps({'state':state,'message':message,**extra},indent=2),encoding='utf-8')
    tmp.replace(statefile)
    unreal.log('Rupture import: '+message)
def preflight():
    paths=[('Projet',pathlib.Path(unreal.Paths.project_dir()),5),('Temporaire',pathlib.Path(tempfile.gettempdir()),2)]
    for key in ('UE-LocalDataCachePath','UE-ZenDataPath'):
        if os.environ.get(key):paths.append((key,pathlib.Path(os.environ[key]),2))
    for label,p,minimum in paths:
        p=p.resolve()
        while not p.exists() and p!=p.parent:p=p.parent
        free=shutil.disk_usage(p).free/(1024**3)
        if free<minimum:raise RuntimeError(f'{label}: {free:.1f} Gio libres sur {p}; seuil de prudence {minimum} Gio. Le projet reste intact.')
        unreal.log(f'Rupture: {label} {free:.1f} Gio libres')
def main():
    write_state('preflight','Verification des fichiers et de l espace disponible')
    preflight()
    m=json.loads((folder/'manifest.json').read_text(encoding='utf-8'))
    lib=json.loads((folder/'vehicle-library.json').read_text(encoding='utf-8'))
    routes=json.loads((folder/'traffic-routes.json').read_text(encoding='utf-8'))
    levels=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors=unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    meshes=unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    assets=unreal.AssetToolsHelpers.get_asset_tools()
    sector=os.environ.get('RUPTURE_SECTOR','Pilot')
    if not re.fullmatch(r'[A-Za-z0-9_]+',sector):raise ValueError('Invalid sector name')
    base='/Game/Rupture/'+sector;level=base+'/Maps/'+('L_Abergement_Region' if sector=='Pilot' else sector+'_Region')
    if unreal.EditorAssetLibrary.does_asset_exist(level):
        marker=folder/'drive-import-complete.txt'
        if marker.is_file() and marker.read_text(encoding='utf-8').strip()==level:
            if not levels.load_level(level):raise RuntimeError('Existing level could not be opened')
            existing=actors.get_all_level_actors()
            if any(isinstance(a,unreal.RuptureRegion) for a in existing) and any(isinstance(a,unreal.RuptureTraffic) for a in existing) and any(isinstance(a,unreal.PlayerStart) for a in existing) and sum(isinstance(a,unreal.StaticMeshActor) for a in existing)>=len(m['assets']):
                unreal.log('Existing sector opened: '+level)
                write_state('complete','Carte existante verifiee',level=level)
                return
        # Preserve the failed generated map. Never delete or overwrite a user asset.
        backup=level+'_Incomplete_'+datetime.datetime.now().strftime('%Y%m%d_%H%M%S')
        if not unreal.EditorAssetLibrary.rename_asset(level,backup):
            raise RuntimeError('Unable to preserve incomplete map at '+backup)
        if marker.exists():marker.unlink()
        unreal.log_warning('Previous incomplete level preserved: '+backup)

    for spec in m['assets']:
        if not (folder/spec['file']).is_file():raise RuntimeError('Missing mesh '+spec['file'])
    for record in lib:
        if not (folder/record['file']).is_file():raise RuntimeError('Missing model '+record['file'])
    region_index=pathlib.Path(unreal.Paths.project_dir())/'Content'/'RuptureRegion'/'index.json'
    if not region_index.is_file():raise RuntimeError('Regional data index absent')
    total=len(m['assets'])+len(lib)+3
    with unreal.ScopedSlowTask(float(total),'Rupture - preparation de la carte') as task_progress:
        if os.environ.get('RUPTURE_HEADLESS')!='1':task_progress.make_dialog(False)
        completed=0
        def progress(message):
            nonlocal completed
            task_progress.enter_progress_frame(1.0,message)
            completed+=1
            write_state('importing',message,step=completed,total=total)
        unreal.EditorAssetLibrary.make_directory(base+'/Maps')
        if not levels.new_level(level):raise RuntimeError('Could not create level')
        # Default level templates may include a floor and lights unrelated to the geographic world.
        for default_actor in actors.get_all_level_actors():
            if isinstance(default_actor,(unreal.StaticMeshActor,unreal.DirectionalLight,unreal.SkyLight,unreal.SkyAtmosphere,unreal.ExponentialHeightFog,unreal.VolumetricCloud,unreal.PlayerStart)):
                actors.destroy_actor(default_actor)
        report={'level':level,'imported':[],'vehicles':[],'warnings':[]}
        axis_mapping=None
        region_materials={}
        def spawn(cls,loc=None,rot=None):
            actor=actors.spawn_actor_from_class(cls,loc or unreal.Vector(),rot or unreal.Rotator())
            if not actor:raise RuntimeError('Failed to spawn '+str(cls))
            return actor
        for spec in m['assets']:
            progress('Import '+spec['name'])
            task=unreal.AssetImportTask()
            for k,v in {'filename':str(folder/spec['file']),'destination_path':base+'/Meshes/'+spec['name'],'automated':True,'replace_existing':False,'save':True}.items():task.set_editor_property(k,v)
            assets.import_asset_tasks([task])
            imported=[obj for obj in task.get_objects() if isinstance(obj,unreal.StaticMesh)]
            if not imported:
                existing=unreal.EditorAssetLibrary.list_assets(base+'/Meshes/'+spec['name'],recursive=True)
                imported=[obj for obj in (unreal.EditorAssetLibrary.load_asset(a) for a in existing) if isinstance(obj,unreal.StaticMesh)]
            if not imported:raise RuntimeError('No static mesh imported: '+spec['file'])
            for mesh in imported:
                if spec['kind']=='buildings':
                    settings=meshes.get_nanite_settings(mesh);settings.set_editor_property('enabled',True);meshes.set_nanite_settings(mesh,settings,True)
                if spec['collision']:
                    if not unreal.RuptureTraffic.configure_world_collision(mesh):raise RuntimeError('No collision body: '+mesh.get_name())
                actor=spawn(unreal.StaticMeshActor);actor.set_actor_label(spec['name']+'_'+mesh.get_name())
                comp=actor.static_mesh_component;comp.set_static_mesh(mesh)
                comp.set_collision_profile_name('BlockAll' if spec['collision'] else 'NoCollision')
                unreal.EditorAssetLibrary.save_loaded_asset(mesh)
                report['imported'].append(mesh.get_path_name())
                gltf=json.loads((folder/spec['file']).read_text())
                for slot in mesh.get_editor_property('static_materials'):
                    mat=slot.get_editor_property('material_interface')
                    if not mat:continue
                    label=(str(slot.get_editor_property('material_slot_name'))+' '+mat.get_name()).lower()
                    for name in ('grass','asphalt','gravel','pbr_0','pbr_1','pbr_5'):
                        if re.search(r'(?<![a-z0-9])'+name+r'(?![0-9])',label):region_materials.setdefault(name,mat)
                    region_materials.setdefault(spec['kind'],mat)
                if axis_mapping is None and spec['kind']=='terrain':
                    # Infer importer's horizontal axis transform from a real asymmetric tile.
                    gl=json.loads((folder/spec['file']).read_text());bounds=[gl['accessors'][p['attributes']['POSITION']] for p in gl['meshes'][0]['primitives']]
                    lo=[min(a['min'][j] for a in bounds)*100 for j in range(3)];hi=[max(a['max'][j] for a in bounds)*100 for j in range(3)]
                    center,extent=actor.get_actor_bounds(False);actual=[center.x,center.y,center.z];size=[extent.x,extent.y,extent.z]
                    choices=[]
                    for x,z in [(0,2),(2,0)]:
                        for sx in (-1,1):
                            for sz in (-1,1):
                                target=[sx*(lo[x]+hi[x])*.5,sz*(lo[z]+hi[z])*.5,(lo[1]+hi[1])*.5]
                                expected=[(hi[x]-lo[x])*.5,(hi[z]-lo[z])*.5,(hi[1]-lo[1])*.5]
                                error=sum(abs(a-b) for a,b in zip(target,actual))+sum(abs(a-b) for a,b in zip(expected,size))
                                choices.append((error,x,z,sx,sz))
                    choices.sort();error,x,z,sx,sz=choices[0]
                    if error>300 or choices[1][0]-error<10:raise RuntimeError('Unverified glTF axes/scale: '+str(choices[:2]))
                    axis_mapping=(x,z,sx,sz);report['axis_mapping']=axis_mapping
        progress('Eclairage et atmosphere')
        sun=spawn(unreal.DirectionalLight,rot=unreal.Rotator(roll=0,pitch=-42,yaw=-35))
        sun.get_editor_property('light_component').set_editor_property('intensity',85000.0)
        sun.get_editor_property('light_component').set_editor_property('atmosphere_sun_light',True)
        sky=spawn(unreal.SkyLight);sky.get_editor_property('light_component').set_editor_property('real_time_capture',True)
        spawn(unreal.SkyAtmosphere);spawn(unreal.ExponentialHeightFog);spawn(unreal.VolumetricCloud)
        pp=spawn(unreal.PostProcessVolume);pp.set_editor_property('unbound',True)
        if axis_mapping is None:raise RuntimeError('No terrain transform')
        def convert(east,north,height=0):
            # glTF export: X east, Y up, Z south (north = -Z).
            x,z,sx,sz=axis_mapping;coords=[east*100,height*100,-north*100]
            return unreal.Vector(coords[x]*sx,coords[z]*sz,coords[1])
        # Unreal is left-handed: seen from above, east must be 90 degrees clockwise from north.
        _e,_n=convert(1,0),convert(0,1)
        if _n.x*_e.y-_n.y*_e.x<=0:
            raise RuntimeError('Mirrored map: east/north axes are not a rotation. Re-export with the current export-bfc.mjs.')
        report['handedness']='ok'
        # Import every local GLB, including lower-detail variants; only best available LOD used at runtime.
        catalogue=[]
        human=None
        for record in lib:
            progress('Vehicule ou personnage : '+record['name'])
            path=folder/record['file'];dest='/Game/Rupture/Library/'+re.sub(r'[^A-Za-z0-9_]','_',record['name'])
            task=unreal.AssetImportTask()
            for k,v in {'filename':str(path),'destination_path':dest,'automated':True,'replace_existing':False,'save':True}.items():task.set_editor_property(k,v)
            assets.import_asset_tasks([task]);objects=task.get_objects()
            if not objects:
                objects=[unreal.EditorAssetLibrary.load_asset(a) for a in unreal.EditorAssetLibrary.list_assets(dest,recursive=True)]
            if record['role']=='human':
                sk=[a for a in objects if isinstance(a,unreal.SkeletalMesh)]
                if not sk:raise RuntimeError('Avatar rig was not imported: '+str(path))
                human=sk[0];report['vehicles'].append({'source':record['name'],'assets':[a.get_path_name() for a in sk]});continue
            sm=[a for a in objects if isinstance(a,unreal.StaticMesh)]
            if not sm:raise RuntimeError('No imported car mesh: '+str(path))
            def volume(mesh):
                b=mesh.get_bounding_box();s=b.max-b.min;return s.x*s.y*s.z
            if len(sm)>1:report['warnings'].append(record['name']+' imported in multiple parts; largest mesh used provisionally')
            mesh=max(sm,key=volume)
            report['vehicles'].append({'source':record['name'],'assets':[a.get_path_name() for a in sm]})
            catalogue.append((record,mesh))
        selected=[]
        for record,mesh in catalogue:
            stem=record['name'];key=stem.split('-lod')[0]
            if any(r['name'].split('-lod')[0]==key for r,_ in selected):continue
            selected.append((record,mesh))
        selected.sort(key=lambda pair:(0 if pair[0]['name']=='bmw-116i-e87' else 1 if pair[0]['role']=='player' else 2,pair[0]['name']))
        progress('Circulation et streaming regional')
        director=spawn(unreal.RuptureTraffic)
        director.set_actor_label('Rupture - circulation et pietons')
        director.set_editor_property('car_models',[mesh for record,mesh in selected])
        director.set_editor_property('car_names',[record['name'] for record,mesh in selected])
        director.set_editor_property('human_model',human)
        front=convert(0,1)
        director.set_editor_property('model_yaw_offset',-math.degrees(math.atan2(front.y,front.x)))
        def paths(rows):
            result=[]
            for row in rows:
                path=unreal.RupturePath()
                path.set_editor_property('points',[convert(e,n) for e,n in row['points']])
                path.set_editor_property('speed_kmh',float(row['speed']))
                result.append(path)
            return result
        director.set_editor_property('car_paths',paths(routes['cars']))
        director.set_editor_property('foot_paths',paths(routes['feet']))
        region=spawn(unreal.RuptureRegion)
        region.set_actor_label('Rupture - streaming regional 4 km')
        east=convert(1,0);north=convert(0,1)
        region.set_editor_property('east_direction',unreal.Vector(east.x/100,east.y/100,0))
        region.set_editor_property('north_direction',unreal.Vector(north.x/100,north.y/100,0))
        region.set_editor_property('origin_metres',unreal.Vector(*m['origin']))
        report['region_streaming']=True
        region.set_editor_property('detailed_tiles',[unreal.IntPoint(*map(int,t['key'].split('_'))) for t in m['tiles']])
        for prop,choices in {'ground_material':['grass','terrain'],'road_material':['asphalt','roads'],'gravel_material':['gravel','asphalt','roads'],'wall_material':['pbr_1','pbr_5','buildings'],'roof_material':['pbr_0','buildings']}.items():
            mat=next((region_materials[k] for k in choices if k in region_materials),None)
            if mat:region.set_editor_property(prop,mat)
            else:report['warnings'].append('Regional material absent '+prop)
        spawn_height=m.get('spawn',[0,30,0])[1]
        if not isinstance(spawn_height,(int,float)) or not math.isfinite(spawn_height):spawn_height=30
        height=spawn_height*100
        p=convert(*routes['spawn'],height/100+1)
        f=convert(*routes['heading'])
        yaw=math.degrees(math.atan2(f.y,f.x))
        spawn(unreal.PlayerStart,p,unreal.Rotator(roll=0,pitch=0,yaw=yaw))
        report['traffic_routes']=len(routes['cars']);report['foot_routes']=len(routes['feet'])
        try:unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).set_level_viewport_camera_info(unreal.Vector(-1500,-1500,height+1100),unreal.Rotator(roll=0,pitch=-18,yaw=45))
        except Exception as e:report['warnings'].append(str(e))
        progress('Sauvegarde et verification du niveau')
        if len(report['imported'])<len(m['assets']):raise RuntimeError('World mesh import incomplete')
        if len(selected)<8 or not human:raise RuntimeError('Vehicle or character library incomplete')
        if not any(t['key']=='0_-5' for t in m['tiles']) and sector=='Pilot':raise RuntimeError('Pilot terrain absent')
        if not levels.save_current_level():raise RuntimeError('Level save failed')
        # Prevent an incomplete level from being considered finished by the launcher.
        (folder/'unreal-import-report.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
        (folder/'drive-import-complete.txt').write_text(level,encoding='utf-8')
        unreal.log('Rupture pilot imported: '+str(len(report['imported']))+' meshes; warnings '+str(len(report['warnings'])))

        write_state('complete','Carte importee et sauvegardee',step=total,total=total,level=level)
try:
    main()
except Exception:
    details=traceback.format_exc()
    try:write_state('failed','Import incomplet; consulter le journal',traceback=details)
    except Exception:pass
    unreal.log_error(details)
    raise
