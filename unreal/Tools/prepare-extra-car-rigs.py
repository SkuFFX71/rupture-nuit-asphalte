"""Prepare the selected textured cars from the local archive."""

import argparse
import importlib.util
import json
from pathlib import Path

import numpy as np

spec = importlib.util.spec_from_file_location('car_rigs', Path(__file__).with_name('export-car-rigs.py'))
exporter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(exporter)


def export_316i(source_path, folder):
    source = exporter.SourceGLB(source_path)
    name = 'bmw-316i-e46'
    rig = exporter.RigGLB(name.replace('-', '_') + '_rig')
    for index in range(len(source.doc['textures'])):
        image = source.texture(index)
        image.thumbnail((1536, 1536))
        rig.texture(image, f'BMW_316i_MAP_{index:02}', 'image/jpeg')
    rig.doc['materials'] = source.doc['materials']
    # The source body and each wheel are already separate with authored pivots.
    wheels = {node['name']: node for node in source.doc['nodes'][1:]}
    nodes = [source.doc['nodes'][0]] + [
        wheels[f'Wheel_{axle}_{side}']
        for axle in ('Front', 'Rear') for side in ('Right', 'Left')
    ]
    primitives, centers = [], []
    for joint, node in enumerate(nodes):
        offset = np.asarray(node.get('translation', [0., 0., 0.]), dtype='float32')
        if joint:
            center = offset[[2, 1, 0]] * [1., 1., -1.]
            center[1] -= exporter.RIDE_HEIGHT
            centers.append(center.astype('float32'))
        for primitive in source.doc['meshes'][node['mesh']]['primitives']:
            attrs = primitive['attributes']
            positions = (source.array(attrs['POSITION'], 3) + offset)[:, [2, 1, 0]]
            normals = source.array(attrs['NORMAL'], 3)[:, [2, 1, 0]].copy()
            positions[:, 2] *= -1
            normals[:, 2] *= -1
            positions[:, 1] -= exporter.RIDE_HEIGHT
            joints = np.zeros((len(positions), 4), dtype='uint16')
            joints[:, 0] = joint
            faces = source.array(primitive['indices'], 1).reshape(-1, 3)
            primitives.append(rig.primitive(positions, normals, source.array(attrs['TEXCOORD_0'], 2),
                                            faces, joints, primitive['material']))
    path = rig.write(folder, centers, primitives)
    exporter.write_static_variant(rig, folder, name)
    return {'vehicle': name, 'file': path.name}


def keep_supra_faces(triangles):
    # The reference's display plinth and a reflection were fused into the mesh.
    heights = triangles[:, :, 1] + exporter.RIDE_HEIGHT
    plinth = (heights.min(axis=1) > .040) & (heights.max(axis=1) < .091)
    centers = triangles.mean(axis=1)
    reflection = (centers[:, 0] < -1.62) & (centers[:, 1] + exporter.RIDE_HEIGHT > 1.03)
    return ~(plinth | reflection)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path, help='Directory containing work and outputs')
    parser.add_argument('destination', type=Path)
    args = parser.parse_args()
    args.destination.mkdir(parents=True, exist_ok=True)
    records = [export_316i(args.archive / 'outputs/BMW 316i E46/bmw-316i-e46-unreal.glb', args.destination)]
    # Axle positions are fitted to the actual wheel centres in the exported meshes.
    models = (
        ('bmw-m3-e46', 'e46', 4.492, (-1.25, 1.49), (.760, .750), (.330, .330), (.255, .225)),
        ('bmw-m2-f87', 'f87', 4.468, (-1.28, 1.48), (.793, .795), (.345, .340), (.265, .245)),
        ('bmw-m4-g82', 'g82', 4.794, (-1.37, 1.57), (.814, .810), (.378, .365), (.285, .275)),
    )
    generated = (
        ('audi-rs3-8y', 'rs3-8y', 4.389, (-1.34, 1.31), (.762, .796), (.333, .333), (.245, .265)),
        ('mercedes-amg-c63-s', 'c63-s', 4.751, (-1.31, 1.53), (.795, .797), (.341, .338), (.285, .255)),
        ('porsche-911-gt3', '911-gt3', 4.573, (-1.34, 1.30), (.789, .797), (.363, .357), (.315, .255)),
        ('alpine-a110-s', 'a110-s', 4.181, (-1.24, 1.25), (.780, .778), (.340, .334), (.245, .215)),
        ('toyota-gr-supra-a90', 'supra-a90', 4.379, (-1.25, 1.26), (.800, .798), (.338, .337), (.275, .255)),
        ('ford-mustang-dark-horse', 'mustang-dh', 4.819, (-1.37, 1.43), (.825, .816), (.376, .375), (.315, .305)),
        ('chevrolet-corvette-c8', 'corvette-c8', 4.630, (-1.43, 1.26), (.825, .805), (.365, .350), (.305, .245)),
        ('mazda-mx5-nd', 'mx5-nd', 3.915, (-1.13, 1.19), (.755, .755), (.324, .323), (.205, .205)),
        ('lotus-emira-v6', 'emira-v6', 4.412, (-1.46, 1.24), (.795, .791), (.367, .360), (.295, .245)),
        ('ferrari-458-italia', '458-italia', 4.527, (-1.48, 1.21), (.820, .822), (.365, .356), (.295, .235)),
    )
    ready = tuple(model for model in generated if (args.archive / 'work' / (model[1] + '-textured.glb')).is_file())
    for name, file, length, axles, tracks, radii, widths in (*models, *ready):
        source = args.archive / 'work' / (file + '-textured.glb')
        wheels = [[axle, radius, track, radius] for axle, radius, track in zip(axles, radii, tracks)]
        record = exporter.export_car(args.destination, {
            'source': source, 'file': name + '.glb',
            'length': length, 'wheels': wheels, 'widths': widths, 'normalScale': .29,
            'trim': keep_supra_faces if file == 'supra-a90' else None,
        }, static_variant=True)
        records.append(record)
    (args.destination / 'rigs.json').write_text(json.dumps(records, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
