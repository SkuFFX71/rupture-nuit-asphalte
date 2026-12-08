"""After the paint split, give the new 'Paint' and 'Details' slots the car's textured material.

The in-place reimport keeps the old material assets and leaves new slots empty (grey)."""
import json
import os
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).parent))
from import_car_rigs import ASSET_ROOT

STATIC_ROOT = '/Game/Rupture/Library/ExtraCars'
lib = unreal.EditorAssetLibrary


def main():
    project = Path(unreal.Paths.project_dir()).resolve()
    folder = project / 'Generated/Pilot/extra-car-rigs'
    cars = [c.strip() for c in os.environ.get('RUPTURE_CARS', '').split(',') if c.strip()]
    records = {r['vehicle']: r['file'] for r in json.loads((folder / 'rigs.json').read_text(encoding='utf-8'))}
    fixed = 0
    for car in cars:
        stem = Path(records[car]).stem
        body = lib.load_asset(f'{ASSET_ROOT}/{stem}/{stem}/Materials/Bodywork')
        if not body:
            raise RuntimeError(f'{car}: no Bodywork material')
        rig = lib.load_asset(f'{ASSET_ROOT}/{stem}/{stem}')
        slots = []
        for slot in rig.get_editor_property('materials'):
            if not slot.get_editor_property('material_interface'):
                slot.set_editor_property('material_interface', body)
                fixed += 1
            slots.append(slot)
        rig.set_editor_property('materials', slots)
        lib.save_loaded_asset(rig, only_if_is_dirty=False)
        name = car.replace('-', '_')
        static = lib.load_asset(f'{STATIC_ROOT}/{name}/{name}')
        for index, slot in enumerate(static.get_editor_property('static_materials')):
            if not slot.get_editor_property('material_interface'):
                static.set_material(index, body)
                fixed += 1
        lib.save_loaded_asset(static, only_if_is_dirty=False)
        unreal.log(f'Rupture: materiaux {car}: ' + ', '.join(str(s.get_editor_property("material_slot_name")) for s in slots))
    (project / 'Saved/slots-ok.txt').write_text(str(fixed), encoding='utf-8')
    unreal.log(f'Rupture: {fixed} emplacements de materiau remplis')


if __name__ == '__main__':
    main()
