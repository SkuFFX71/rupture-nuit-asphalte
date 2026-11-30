"""UE 5.6 editor only: generate the visual pilot map, never overwrite an existing level."""
import json, os, pathlib, re, unreal
folder=pathlib.Path(os.environ.get('RUPTURE_EXPORT',str(pathlib.Path(unreal.Paths.project_dir())/'Generated'/'Pilot'))).resolve()
m=json.loads((folder/'manifest.json').read_text(encoding='utf-8'))
levels=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors=unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
meshes=unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
assets=unreal.AssetToolsHelpers.get_asset_tools()
sector=os.environ.get('RUPTURE_SECTOR','Pilot')
if not re.fullmatch(r'[A-Za-z0-9_]+',sector):raise ValueError('Invalid sector name')
base='/Game/Rupture/'+sector;level=base+'/Maps/'+('L_Abergement_Pilot' if sector=='Pilot' else sector)
if unreal.EditorAssetLibrary.does_asset_exist(level):
    levels.load_level(level)
    unreal.log('Existing sector opened: '+level)
    raise SystemExit(0)
unreal.EditorAssetLibrary.make_directory(base+'/Maps')
if not levels.new_level(level):raise RuntimeError('Could not create level')
report={'level':level,'imported':[],'warnings':[]}
def spawn(cls,loc=None,rot=None):
    actor=actors.spawn_actor_from_class(cls,loc or unreal.Vector(),rot or unreal.Rotator())
    if not actor:raise RuntimeError('Failed to spawn '+str(cls))
    return actor
for spec in m['assets']:
    task=unreal.AssetImportTask()
    for k,v in {'filename':str(folder/spec['file']),'destination_path':base+'/Meshes/'+spec['name'],'automated':True,'replace_existing':False,'save':True}.items():task.set_editor_property(k,v)
    assets.import_asset_tasks([task])
    imported=[obj for obj in task.get_objects() if isinstance(obj,unreal.StaticMesh)]
    if not imported:raise RuntimeError('No static mesh imported: '+spec['file'])
    for mesh in imported:
        if spec['kind']=='buildings':
            settings=meshes.get_nanite_settings(mesh);settings.set_editor_property('enabled',True);meshes.set_nanite_settings(mesh,settings,True)
        if spec['collision']:
            try:
                mesh.get_editor_property('body_setup').set_editor_property('collision_trace_flag',unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
            except Exception as e:report['warnings'].append('Collision '+mesh.get_name()+': '+str(e))
        actor=spawn(unreal.StaticMeshActor);actor.set_actor_label(spec['name']+'_'+mesh.get_name())
        comp=actor.static_mesh_component;comp.set_static_mesh(mesh)
        comp.set_collision_profile_name('BlockAll' if spec['collision'] else 'NoCollision')
        unreal.EditorAssetLibrary.save_loaded_asset(mesh)
        report['imported'].append(mesh.get_path_name())
sun=spawn(unreal.DirectionalLight,rot=unreal.Rotator(-42,-35,0))
sun.get_editor_property('light_component').set_editor_property('intensity',85000.0)
sun.get_editor_property('light_component').set_editor_property('atmosphere_sun_light',True)
sky=spawn(unreal.SkyLight);sky.get_editor_property('light_component').set_editor_property('real_time_capture',True)
spawn(unreal.SkyAtmosphere);spawn(unreal.ExponentialHeightFog);spawn(unreal.VolumetricCloud)
pp=spawn(unreal.PostProcessVolume);pp.set_editor_property('unbound',True)
height=m.get('spawn',[0,30,0])[1]*100
spawn(unreal.PlayerStart,unreal.Vector(0,0,height+100))
try:unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).set_level_viewport_camera_info(unreal.Vector(-1500,-1500,height+1100),unreal.Rotator(-18,45,0))
except Exception as e:report['warnings'].append(str(e))
if not levels.save_current_level():raise RuntimeError('Level save failed')
(folder/'unreal-import-report.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
unreal.log('Rupture pilot imported: '+str(len(report['imported']))+' meshes; warnings '+str(len(report['warnings'])))
