"""Small asset update without touching the cars: pump shotgun model and see-through car glass.

 - Generated/Weapons/SM_Shotgun.glb (Tools/make-shotgun.py) -> /Game/Weapons/Shotgun/SM_Shotgun
 - /Game/Rupture/Materials/M_CarGlass rebuilt (Tools/car_materials.py)
Writes Saved/assets-ok.txt when done.
"""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).parent))
import importlib.util
spec = importlib.util.spec_from_file_location('reimport_cars', Path(__file__).parent / 'reimport-cars.py')
reimport_cars = importlib.util.module_from_spec(spec)
spec.loader.exec_module(reimport_cars)
import car_materials


def main():
    project = Path(unreal.Paths.project_dir()).resolve()
    glb = project / 'Generated/Weapons/SM_Shotgun.glb'
    mesh = reimport_cars.reimport(glb, '/Game/Weapons/Shotgun', 'SM_Shotgun', unreal.StaticMesh)
    box = mesh.get_bounding_box()
    unreal.log(f'Rupture: fusil a pompe importe, bornes {box.min} {box.max}')
    rifle = unreal.load_asset('/Game/Weapons/Rifle/Meshes/SM_Rifle')
    if rifle:
        rb = rifle.get_bounding_box()
        unreal.log(f'Rupture: fusil d assaut, bornes {rb.min} {rb.max}')
    car_materials.glass_material()
    unreal.log('Rupture: vitres transparentes reconstruites')
    (project / 'Saved/assets-ok.txt').write_text('ok', encoding='utf-8')


if __name__ == '__main__':
    main()
