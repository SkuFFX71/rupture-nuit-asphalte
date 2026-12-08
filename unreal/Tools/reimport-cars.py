"""Re-import corrected car models in place (same asset paths, so the map keeps its references).

RUPTURE_CARS: comma-separated car ids from Generated/Pilot/extra-car-rigs/rigs.json.
"""
import json
import os
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).parent))
from import_car_rigs import ASSET_ROOT
import car_materials

STATIC_ROOT = '/Game/Rupture/Library/ExtraCars'


def reimport(source, destination, name, kind):
    task = unreal.AssetImportTask()
    for key, value in {'filename': str(source), 'destination_path': destination, 'destination_name': name,
                       'replace_existing': True, 'automated': True, 'async_': False, 'save': False}.items():
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    found = [asset for asset in task.get_objects() if isinstance(asset, kind)]
    if len(found) != 1:
        raise RuntimeError(f'{source.name}: expected one {kind.__name__}, found {len(found)}')
    asset = found[0]
    expected = f'{destination}/{name}'
    actual = asset.get_path_name().partition('.')[0]
    if actual != expected:
        # The glTF importer may file the mesh in a sub-folder (<name>/StaticMeshes/...): move it where the game looks.
        if unreal.EditorAssetLibrary.does_asset_exist(expected):
            unreal.EditorAssetLibrary.delete_asset(expected)
        if not unreal.EditorAssetLibrary.rename_asset(actual, expected):
            raise RuntimeError(f'{source.name}: imported as {actual}, could not move it to {expected}')
        asset = unreal.load_asset(expected)
    if not unreal.EditorAssetLibrary.save_directory(destination, only_if_is_dirty=False):
        raise RuntimeError(f'Could not save {destination}')
    unreal.log(f'Rupture: reimporte {expected}')
    return asset


def share_materials(mesh, rig):
    materials = {str(s.get_editor_property('material_slot_name')): s.get_editor_property('material_interface')
                 for s in rig.get_editor_property('materials')}
    for index, slot in enumerate(mesh.get_editor_property('static_materials')):
        material = materials.get(str(slot.get_editor_property('material_slot_name')))
        if material:
            mesh.set_material(index, material)
    unreal.EditorAssetLibrary.save_loaded_asset(mesh)


def import_crops(project):
    """Field plants (Tools/make-crop-plants.py) for the regional map: /Game/Rupture/Crops/SM_*."""
    folder = project / 'Generated/Crops'
    for glb in sorted(folder.glob('SM_*.glb')):
        reimport(glb, f'/Game/Rupture/Crops/{glb.stem}', glb.stem, unreal.StaticMesh)


def main():
    project = Path(unreal.Paths.project_dir()).resolve()
    folder = project / 'Generated/Pilot/extra-car-rigs'
    cars = [c.strip() for c in os.environ.get('RUPTURE_CARS', '').split(',') if c.strip()]
    records = {r['vehicle']: r['file'] for r in json.loads((folder / 'rigs.json').read_text(encoding='utf-8'))}
    colours = car_materials.load_colours(folder)
    for car in cars:
        stem = Path(records[car]).stem
        rig = reimport(folder / records[car], f'{ASSET_ROOT}/{stem}', stem, unreal.SkeletalMesh)
        static_name = car.replace('-', '_')
        static = reimport(folder / f'{car}.glb', f'{STATIC_ROOT}/{static_name}', static_name, unreal.StaticMesh)
        share_materials(static, rig)
        car_materials.apply(car, rig, static, colours)
        unreal.SystemLibrary.collect_garbage()
    try:
        import_crops(project)
    except Exception as e:
        unreal.log_warning(f'Rupture: plantes des champs non importees: {e}')
    (project / 'Saved/reimport-ok.txt').write_text(','.join(cars), encoding='utf-8')
    unreal.log(f'Rupture: {len(cars)} voitures reimportees')


if __name__ == '__main__':
    main()
