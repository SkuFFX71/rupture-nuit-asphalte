"""Append prepared cars to the existing regional level, preserving saved car indices."""

import json
from pathlib import Path
import shutil
import sys

import unreal

sys.path.insert(0, str(Path(__file__).parent))
from import_car_rigs import ASSET_ROOT, import_rigs, load_animated_cars


LEVEL = '/Game/Rupture/Pilot/Maps/L_Abergement_Region'
STATIC_ROOT = '/Game/Rupture/Library/ExtraCars'


def import_static(source):
    name = source.stem.replace('-', '_')
    destination = f'{STATIC_ROOT}/{name}'
    asset_path = f'{destination}/{name}'
    library = unreal.EditorAssetLibrary
    if library.does_asset_exist(asset_path):
        asset = library.load_asset(asset_path)
        if isinstance(asset, unreal.StaticMesh):
            return asset
        raise RuntimeError(f'{asset_path} is not a static mesh')
    task = unreal.AssetImportTask()
    for key, value in {'filename': str(source), 'destination_path': destination,
                       'automated': True, 'async_': False, 'save': False}.items():
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    meshes = [asset for asset in task.get_objects() if isinstance(asset, unreal.StaticMesh)]
    if len(meshes) != 1:
        raise RuntimeError(f'{source.name}: expected one static mesh, found {len(meshes)}')
    mesh = meshes[0]
    if mesh.get_path_name().partition('.')[0] != asset_path and not library.rename_loaded_asset(mesh, asset_path):
        raise RuntimeError(f'Could not set asset path for {source.name}')
    if not library.save_directory(destination, only_if_is_dirty=False):
        raise RuntimeError(f'Could not save {source.name}')
    return mesh


def share_materials(mesh, rig_name):
    rig = unreal.EditorAssetLibrary.load_asset(f'{ASSET_ROOT}/{rig_name}/{rig_name}')
    if not isinstance(rig, unreal.SkeletalMesh):
        raise RuntimeError(f'{rig_name} is not a skeletal mesh')
    rig_materials = {
        str(slot.get_editor_property('material_slot_name')): slot.get_editor_property('material_interface')
        for slot in rig.get_editor_property('materials')
    }
    changed = False
    for index, slot in enumerate(mesh.get_editor_property('static_materials')):
        material = rig_materials.get(str(slot.get_editor_property('material_slot_name')))
        if material and material != slot.get_editor_property('material_interface'):
            mesh.set_material(index, material)
            changed = True
    if changed and not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
        raise RuntimeError(f'Could not share materials on {mesh.get_name()}')


def main():
    project = Path(unreal.Paths.project_dir()).resolve()
    folder = project / 'Generated/Pilot/extra-car-rigs'
    records = json.loads((folder / 'rigs.json').read_text(encoding='utf-8'))
    import_rigs(folder)
    additions = {}
    for record in records:
        name = record['vehicle']
        additions[name] = import_static(folder / (name + '.glb'))
        share_materials(additions[name], Path(record['file']).stem)
        unreal.SystemLibrary.collect_garbage()
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if not levels.load_level(LEVEL):
        raise RuntimeError('Could not load the Rupture map')
    traffic = next(actor for actor in actors.get_all_level_actors() if isinstance(actor, unreal.RuptureTraffic))
    names = list(traffic.get_editor_property('car_names'))
    models = list(traffic.get_editor_property('car_models'))
    if len(names) != len(models) or len(names) != len(set(names)):
        raise RuntimeError('Car catalogue indices are inconsistent')
    for name, mesh in additions.items():
        if name in names:
            models[names.index(name)] = mesh
        else:
            names.append(name)
            models.append(mesh)
    traffic.set_editor_property('car_names', names)
    traffic.set_editor_property('car_models', models)
    animated = load_animated_cars(traffic)
    if any(unreal.Name(name) not in animated for name in additions):
        raise RuntimeError('At least one new car is missing its animated model')
    recovery = project / 'Saved/RuptureRecovery'
    recovery.mkdir(parents=True, exist_ok=True)
    backup = recovery / 'L_Abergement_Region-avant-extension-catalogue.umap'
    if not backup.exists():
        shutil.copy2(project / 'Content/Rupture/Pilot/Maps/L_Abergement_Region.umap', backup)
    if not levels.save_current_level():
        raise RuntimeError('Could not save the pilot map')
    report = {name: {'index': names.index(name), 'static': mesh.get_path_name(),
                     'animated': animated[unreal.Name(name)].get_path_name()}
              for name, mesh in additions.items()}
    (recovery / 'catalogue-voitures.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    unreal.log(f'Rupture: catalogue voitures enregistre ({len(additions)} ajouts, {len(names)} modeles)')


if __name__ == '__main__':
    main()
