"""Export the regional player cars as GLBs with four rigid wheel bones."""

import io
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import sys

import numpy as np
from PIL import Image


ROOT = Path(__file__).resolve().parents[2]
RIDE_HEIGHT = .73
WHEEL_NAMES = ('Wheel_FL', 'Wheel_FR', 'Wheel_RL', 'Wheel_RR')
COMPONENTS = {np.dtype('float32'): 5126, np.dtype('uint16'): 5123, np.dtype('uint32'): 5125}


def car_specs():
    models_uri = (ROOT / 'bfc/cars/models.js').as_uri()
    code = """const {models} = await import(process.argv[1]);
console.log(JSON.stringify(Object.entries(models).map(([id, model]) => ({
    id, file: model.url.pathname.split('/').pop(), wheels: model.wheels,
    widths: model.tyreWidths, normalScale: model.normalScale
}))));"""
    models = json.loads(subprocess.check_output(['node', '--input-type=module', '-e', code, models_uri]))
    html = (ROOT / 'bfc/index.html').read_text(encoding='utf-8')
    files = set()
    for spec in models:
        if spec['file'] in files:
            continue
        files.add(spec['file'])
        match = re.search(r'''["']?id["']?\s*:\s*["']'''+re.escape(spec['id'])+r'''["'][^\n]*?["']?length["']?\s*:\s*([\d.]+)''', html)
        if not match:
            raise ValueError(f"Missing catalogue length for {spec['id']}")
        spec['length'] = float(match[1])
        yield spec


class SourceGLB:
    def __init__(self, path):
        data = path.read_bytes()
        size = struct.unpack_from('<I', data, 12)[0]
        self.doc = json.loads(data[20:20+size])
        self.data = memoryview(data)[28+size:]

    def array(self, index, width):
        accessor = self.doc['accessors'][index]
        view = self.doc['bufferViews'][accessor['bufferView']]
        offset = view.get('byteOffset', 0) + accessor.get('byteOffset', 0)
        dtype = {5123: '<u2', 5125: '<u4', 5126: '<f4'}[accessor['componentType']]
        stride = np.dtype(dtype).itemsize
        return np.ndarray((accessor['count'], width), dtype, self.data, offset,
                          (view.get('byteStride', stride * width), stride))

    def texture(self, index):
        image = self.doc['images'][self.doc['textures'][index]['source']]
        view = self.doc['bufferViews'][image['bufferView']]
        offset = view.get('byteOffset', 0)
        return Image.open(io.BytesIO(self.data[offset:offset+view['byteLength']])).convert('RGB')


class RigGLB:
    def __init__(self, name):
        self.name = name
        self.data = bytearray()
        self.doc = {'asset': {'version': '2.0', 'generator': 'Rupture car rig exporter'},
                    'scene': 0, 'scenes': [{'nodes': [0, 5]}], 'nodes': [],
                    'accessors': [], 'buffers': [], 'bufferViews': [], 'images': [],
                    'textures': [], 'materials': [], 'skins': [], 'meshes': []}

    def view(self, data, target=None):
        self.data.extend(b'\0' * (-len(self.data) % 4))
        index = len(self.doc['bufferViews'])
        view = {'buffer': 0, 'byteOffset': len(self.data), 'byteLength': len(data)}
        if target:
            view['target'] = target
        self.doc['bufferViews'].append(view)
        self.data.extend(data)
        return index

    def array(self, values, kind, target=None, bounds=False):
        index = len(self.doc['accessors'])
        accessor = {'bufferView': self.view(values.tobytes(), target), 'type': kind,
                    'componentType': COMPONENTS[values.dtype], 'count': len(values)}
        if bounds:
            accessor.update(min=values.min(axis=0).tolist(), max=values.max(axis=0).tolist())
        self.doc['accessors'].append(accessor)
        return index

    def texture(self, image, name, mime='image/png'):
        output = io.BytesIO()
        image.save(output, format='PNG' if mime.endswith('png') else 'JPEG', quality=96, subsampling=0)
        index = len(self.doc['images'])
        self.doc['images'].append({'name': name, 'mimeType': mime, 'bufferView': self.view(output.getvalue())})
        self.doc['textures'].append({'source': index})
        return {'index': index}

    def material(self, name, pbr, **properties):
        index = len(self.doc['materials'])
        self.doc['materials'].append({'name': name, 'pbrMetallicRoughness': pbr, **properties})
        return index

    def primitive(self, positions, normals, uv, faces, joints, material):
        # Preserve UV seams and original winding while removing unused vertices.
        used, indices = np.unique(faces.ravel(), return_inverse=True)
        weights = np.zeros((len(used), 4), dtype='float32')
        weights[:, 0] = 1.
        attributes = {}
        for key, values, kind in (
            ('POSITION', positions[used], 'VEC3'), ('NORMAL', normals[used], 'VEC3'),
            ('TEXCOORD_0', uv[used], 'VEC2'), ('JOINTS_0', joints[used], 'VEC4'),
            ('WEIGHTS_0', weights, 'VEC4'),
        ):
            attributes[key] = self.array(values, kind, 34962, bounds=key == 'POSITION')
        return {'attributes': attributes, 'indices': self.array(indices.astype('uint32'), 'SCALAR', 34963),
                'material': material}

    def write(self, folder, centers, primitives):
        self.doc['nodes'] = [{'name': 'Chassis', 'children': [1, 2, 3, 4]}]
        bind = np.tile(np.identity(4, dtype='float32').ravel(), (5, 1))
        for index, (name, center) in enumerate(zip(WHEEL_NAMES, centers), start=1):
            self.doc['nodes'].append({'name': name, 'translation': center.tolist()})
            bind[index, 12:15] = -center
        self.doc['nodes'].append({'name': self.name, 'mesh': 0, 'skin': 0})
        self.doc['skins'].append({'skeleton': 0, 'joints': list(range(5)),
                                  'inverseBindMatrices': self.array(bind, 'MAT4')})
        self.doc['meshes'].append({'name': self.name, 'primitives': primitives})
        self.data.extend(b'\0' * (-len(self.data) % 4))
        self.doc['buffers'].append({'byteLength': len(self.data)})
        header = json.dumps(self.doc, separators=(',', ':')).encode()
        header += b' ' * (-len(header) % 4)
        output = folder / (self.name + '.glb')
        with output.open('wb') as stream:
            stream.write(struct.pack('<4sII', b'glTF', 2, 28 + len(header) + len(self.data)))
            stream.write(struct.pack('<I4s', len(header), b'JSON'))
            stream.write(header)
            stream.write(struct.pack('<I4s', len(self.data), b'BIN\0'))
            stream.write(self.data)
        return output


def ring(center, profile, segments=48):
    """Revolve an axial/radial profile around the wheel axle."""
    vertices, uv, faces = [], [], []
    for row, (axial, radius) in enumerate(profile):
        for segment in range(segments+1):
            angle = math.tau * segment / segments
            vertices.append(center + (math.cos(angle)*radius, math.sin(angle)*radius, axial))
            uv.append((segment/segments, row/(len(profile)-1)))
            if row and segment:
                hi = row*(segments+1)+segment
                lo = hi-segments-1
                faces.extend(((lo-1, lo, hi), (lo-1, hi, hi-1)))
    positions = np.array(vertices, dtype='float32')
    faces = np.array(faces, dtype='uint32')
    a, b, c = positions[faces].transpose(1, 0, 2)
    cross = np.cross(b-a, c-a)
    normals = np.zeros_like(positions)
    for column in range(3):
        np.add.at(normals, faces[:, column], cross)
    for row in range(len(profile)):
        start = row*(segments+1)
        end = start+segments
        normals[start] = normals[end] = normals[start]+normals[end]
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1.e-10)
    return positions, normals, np.array(uv, dtype='float32'), faces


def tyre_textures():
    along = np.arange(1024, dtype='float32')[None, :]/1024
    across = np.arange(256, dtype='float32')[:, None]/256
    tread = (across > .31) & (across < .69)
    channels = sum(np.exp(-((across-lane)/.009)**2) for lane in (.42, .48, .52, .58))
    sipes = np.exp(-((np.mod(along*69-np.abs(across-.5)*8, 1.)-.5)/.105)**2)
    profile = (channels*.7+sipes*.35)*tread
    grain = np.random.default_rng(16).normal(0, .06, (256, 1024))
    color = np.uint8(np.clip(38 + 8*(grain-profile), 14, 58))
    dy, dx = np.gradient(profile)
    normal = np.stack((dx*.85, -dy*.85, np.ones_like(dx)), axis=2)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    return Image.fromarray(color).convert('RGB'), Image.fromarray(np.uint8((normal+1.)*127.5))


def wheels(rig, positions, normals, uv, faces, centers, wheelspec, atlas, tyre, alloy):
    means = positions[faces].mean(axis=1)
    a, b, c = positions[faces].transpose(1, 0, 2)
    outward_area = np.cross(b-a, c-a)[:, 2] * .5
    body = np.ones(len(faces), dtype=bool)
    result = []
    for index, (center, (radius, width)) in enumerate(zip(centers, wheelspec), start=1):
        side = math.copysign(1, float(center[2]))
        d = means-center
        distance = np.hypot(d[:, 0], d[:, 1])
        well = (means[:, 2]*side > abs(center[2])-.165) & (distance < radius+.027)
        rim_faces = (d[:, 2]*side > .02) & (distance < radius*.78) & (outward_area*side > 0)
        body &= ~well
        have_rim = float((outward_area[rim_faces]*side).sum()) > math.pi*(radius*.78)**2*.48
        rim_radius = radius*.73
        shoulder = radius*.045
        half = width*.5
        profile = [(-half, rim_radius), (-half, radius*.86), (-half*.91, radius-shoulder),
                   (-half*.76, radius-shoulder*.25), (-half*.58, radius),
                   (half*.58, radius), (half*.76, radius-shoulder*.25),
                   (half*.91, radius-shoulder), (half, radius*.86), (half, rim_radius)]
        for shape, material in ((profile, tyre), ([(-half*.59, .003), (-half*.59, rim_radius),
                                                     (half*.59, rim_radius), (half*.59, .003)], alloy)):
            pos, nrm, tex, inds = ring(center, shape)
            joints = np.zeros((len(pos), 4), dtype='uint16')
            joints[:, 0] = index
            result.append(rig.primitive(pos, nrm, tex, inds, joints, material))
        if have_rim:
            joints = np.zeros((len(positions), 4), dtype='uint16')
            joints[:, 0] = index
            result.append(rig.primitive(positions, normals, uv, faces[rim_faces], joints, atlas))
        elif index == 1:
            print(f'{rig.name}: jante de secours sur au moins une roue')
    return body, result


def export_car(folder, spec, static_variant=False):
    source = SourceGLB(spec.get('source', ROOT / 'bfc/cars' / spec['file']))
    shape = source.doc['meshes'][0]['primitives'][0]
    attributes = shape['attributes']
    positions = source.array(attributes['POSITION'], 3).copy()
    normals = source.array(attributes['NORMAL'], 3).copy()
    uv = source.array(attributes['TEXCOORD_0'], 2)
    faces = source.array(shape['indices'], 1).reshape(-1, 3)
    low, high = positions.min(0), positions.max(0)
    scale = spec['length']/float(high[0]-low[0])
    # Rotate to face +X in Unreal, remaining in glTF coordinates (+Y up).
    positions -= (low+high)*.5
    positions[:, 1] += (high[1]-low[1])*.5
    positions *= np.array([-scale, scale, -scale], dtype='float32')
    positions[:, 1] -= RIDE_HEIGHT
    normals *= np.array([-1., 1., -1.], dtype='float32')
    trim = spec.get('trim')
    if trim is not None:
        faces = faces[trim(positions[faces])]

    name = Path(spec['file']).stem.replace('-', '_') + '_rig'
    rig = RigGLB(name)
    original_material = source.doc['materials'][shape['material']]
    pbr = original_material['pbrMetallicRoughness']
    color = source.texture(pbr['baseColorTexture']['index'])
    surface = np.array(source.texture(pbr['metallicRoughnessTexture']['index']))
    # The source atlas has over-bright, mirror-like patches. Preserve its detail
    # while reducing extreme metalness and giving the clearcoat a stable roughness.
    surface[:, :, 1] = np.clip(76 + surface[:, :, 1].astype(float)*.43, 76, 182)
    surface[:, :, 2] = np.minimum(surface[:, :, 2].astype(float)*.48, 132)
    normal = np.array(source.texture(original_material['normalTexture']['index']), dtype='float32')/127.5-1.
    normal[:, :, :2] *= .27 + spec['normalScale']*.45
    normal[:, :, 2] = np.sqrt(np.maximum(.001, 1.-np.sum(normal[:, :, :2]**2, axis=2)))
    normal_image = Image.fromarray(np.uint8(np.clip((normal+1.)*127.5, 0, 255)))
    body_pbr = {'baseColorTexture': rig.texture(color, 'Body_Color', 'image/jpeg'),
                'metallicRoughnessTexture': rig.texture(Image.fromarray(surface), 'Body_Roughness_Metal')}
    normal_texture = rig.texture(normal_image, 'Body_Normal')
    body_material = rig.material('Bodywork', body_pbr, normalTexture=normal_texture, doubleSided=True)
    rim_atlas = rig.material('Original_Alloy', body_pbr, doubleSided=True)
    tread_color, tread_normal = tyre_textures()
    tyre = rig.material('Tyre_Rubber', {'baseColorTexture': rig.texture(tread_color, 'Tyre_Color'),
                                        'metallicFactor': 0., 'roughnessFactor': .83},
                       normalTexture=rig.texture(tread_normal, 'Tyre_Normal'))
    alloy = rig.material('Brake_and_Barrel', {'baseColorFactor': [.09, .101, .116, 1.],
                                              'metallicFactor': .78, 'roughnessFactor': .43})

    centers, wheel_specs = [], []
    for axle_index in (1, 0):
        axle, _, half_track, radius = spec['wheels'][axle_index]
        for side in (-1, 1):
            centers.append(np.array([axle, radius-RIDE_HEIGHT, side*half_track], dtype='float32'))
            wheel_specs.append((radius, spec['widths'][axle_index]))
    keep, rotating = wheels(rig, positions, normals, uv, faces, centers, wheel_specs, rim_atlas, tyre, alloy)
    joints = np.zeros((len(positions), 4), dtype='uint16')
    body = rig.primitive(positions, normals, uv, faces[keep], joints, body_material)
    path = rig.write(folder, centers, [body, *rotating])
    if static_variant:
        write_static_variant(rig, folder, Path(spec['file']).stem)
    print(f'{path.name}: {int(keep.sum())} faces de carrosserie, {len(rotating)} sections de roues')
    return {'vehicle': Path(spec['file']).stem, 'file': path.name}


def write_static_variant(rig, folder, name):
    # Traffic uses the same source convention as the existing static car library.
    del rig.doc['skins']
    rig.doc['nodes'] = [{'name': name.replace('-', '_'), 'mesh': 0}]
    rig.doc['scenes'] = [{'nodes': [0]}]
    for primitive in rig.doc['meshes'][0]['primitives']:
        attrs = primitive['attributes']
        del attrs['JOINTS_0'], attrs['WEIGHTS_0']
        for key in ('POSITION', 'NORMAL'):
            accessor = rig.doc['accessors'][attrs[key]]
            view = rig.doc['bufferViews'][accessor['bufferView']]
            values = np.ndarray((accessor['count'], 3), dtype='float32',
                                buffer=rig.data, offset=view['byteOffset'])
            values *= [-1., 1., -1.]
            if key == 'POSITION':
                values[:, 1] += RIDE_HEIGHT
                accessor.update(min=values.min(axis=0).tolist(), max=values.max(axis=0).tolist())
    header = json.dumps(rig.doc, separators=(',', ':')).encode()
    header += b' ' * (-len(header) % 4)
    with (folder / (name + '.glb')).open('wb') as stream:
        stream.write(struct.pack('<4sII', b'glTF', 2, 28 + len(header) + len(rig.data)))
        stream.write(struct.pack('<I4s', len(header), b'JSON'))
        stream.write(header)
        stream.write(struct.pack('<I4s', len(rig.data), b'BIN\0'))
        stream.write(rig.data)


if __name__ == '__main__':
    destination = Path(sys.argv[1]).resolve()
    destination.mkdir(parents=True, exist_ok=True)
    records = [export_car(destination, model) for model in car_specs()]
    (destination / 'rigs.json').write_text(json.dumps(records, indent=2), encoding='utf-8')
