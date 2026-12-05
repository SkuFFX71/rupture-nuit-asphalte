"""Import the generated player rigs and connect them to the pilot map."""

import json
from pathlib import Path
import shutil
import sys
import unreal

sys.path.insert(0, str(Path(__file__).parent))
from rupture_collision import configure_exact_collision


ASSET_ROOT = '/Game/Rupture/AnimatedCars'


def load_animated_cars(traffic):
    models = {}
    for name in traffic.get_editor_property('car_names'):
        stem = name.replace('-', '_') + '_rig'
        path = f'{ASSET_ROOT}/{stem}/{stem}'
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            mesh = unreal.EditorAssetLibrary.load_asset(path)
            if isinstance(mesh, unreal.SkeletalMesh):
                models[unreal.Name(name)] = mesh
    traffic.set_editor_property('animated_car_models', models)
    return models


def import_rigs(folder):
    records = json.loads((folder / 'rigs.json').read_text(encoding='utf-8'))
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    for record in records:
        source = folder / record['file']
        destination = f'{ASSET_ROOT}/{source.stem}'
        asset_path = f'{destination}/{source.stem}'
        if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
            continue
        task = unreal.AssetImportTask()
        for key, value in {'filename': str(source), 'destination_path': destination,
                           'automated': True, 'async_': False, 'save': False}.items():
            task.set_editor_property(key, value)
        tools.import_asset_tasks([task])
        meshes = [asset for asset in task.get_objects() if isinstance(asset, unreal.SkeletalMesh)]
        if len(meshes) != 1:
            raise RuntimeError(f'{source.name}: expected one skeletal mesh, found {len(meshes)}')
        mesh = meshes[0]
        if mesh.get_path_name().partition('.')[0] != asset_path:
            if not unreal.EditorAssetLibrary.rename_loaded_asset(mesh, asset_path):
                raise RuntimeError('Could not set the asset path for ' + source.name)
        if not unreal.EditorAssetLibrary.save_directory(destination, only_if_is_dirty=False):
            raise RuntimeError('Could not save ' + source.name)
        unreal.log(f'Rupture: roue et carrosserie importees {mesh.get_path_name()}')
        unreal.SystemLibrary.collect_garbage()
    return len(records)


def main():
    project = Path(unreal.Paths.project_dir()).resolve()
    folder = project / 'Generated/Pilot/car-rigs'
    count = import_rigs(folder)
    report_path = project / 'Generated/Pilot/unreal-import-report.json'
    report = json.loads(report_path.read_text(encoding='utf-8'))
    mesh_editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    buildings = [path for path in report['imported'] if path.rsplit('/', 1)[-1].startswith('buildings_')]
    for path in buildings:
        asset = Path(path.partition('.')[0].removeprefix('/Game/') + '.uasset')
        backup = project / 'Saved/RuptureRecovery/batiments-avant-collision' / asset
        backup.parent.mkdir(parents=True, exist_ok=True)
        if not backup.exists():
            shutil.copy2(project / 'Content' / asset, backup)
        mesh = unreal.EditorAssetLibrary.load_asset(path)
        if not configure_exact_collision(mesh, mesh_editor) or not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
            raise RuntimeError('Could not rebuild building collision for ' + path)
        unreal.log(f'Rupture: collision batiments reconstruite {mesh.get_name()}')
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    level = '/Game/Rupture/Pilot/Maps/L_Abergement_Region'
    if not levels.load_level(level):
        raise RuntimeError('Could not load the Rupture map')
    traffic = next(actor for actor in actors.get_all_level_actors() if isinstance(actor, unreal.RuptureTraffic))
    models = load_animated_cars(traffic)
    if len(models) != count:
        raise RuntimeError(f'Expected {count} animated cars in the map, found {len(models)}')
    backup = project / 'Saved/RuptureRecovery/L_Abergement_Region-avant-roues.umap'
    if not backup.exists():
        shutil.copy2(project / 'Content/Rupture/Pilot/Maps/L_Abergement_Region.umap', backup)
    if not levels.save_current_level():
        raise RuntimeError('Could not save the pilot map')
    report = {'cars': {str(name): asset.get_path_name() for name, asset in models.items()},
              'building_collision_meshes': buildings}
    (project / 'Saved/RuptureRecovery/roues-importees.json').write_text(
        json.dumps(report, indent=2), encoding='utf-8',
    )
    unreal.log(f'Rupture: {count} voitures animees enregistrees')


if __name__ == '__main__':
    main()
