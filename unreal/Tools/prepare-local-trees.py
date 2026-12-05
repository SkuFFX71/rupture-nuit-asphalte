"""Prepare two reusable tree meshes and sample the pilot's existing woodland data."""
import hashlib
import json
import math
from pathlib import Path
import shutil
import sys
from urllib.request import Request, urlopen

import numpy as np
from PIL import Image


ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / 'bfc/data'


def get_textures(folder):
    manifest = folder / 'bark-source.json'
    if not manifest.exists():
        request = Request('https://api.polyhaven.com/files/bark_brown_01',
                          headers={'User-Agent': 'RupturePC/1.0 (interactive game asset import)'})
        with urlopen(request, timeout=30) as reply:
            manifest.write_bytes(reply.read())
    catalogue = json.loads(manifest.read_bytes())
    textures = []
    for channel in ('Diffuse', 'nor_gl', 'arm'):
        source = catalogue[channel]['2k']['jpg']
        name = f'Bark_{channel}.jpg'
        path = folder / name
        if not path.exists() or hashlib.md5(path.read_bytes()).hexdigest() != source['md5']:
            with urlopen(Request(source['url'], headers={'User-Agent': 'RupturePC/1.0'}), timeout=45) as reply:
                data = reply.read()
            if hashlib.md5(data).hexdigest() != source['md5']:
                raise ValueError(f'Corrupt download for {channel}')
            path.write_bytes(data)
        textures.append(name)
    shutil.copyfile(DATA / 'world-materials/foliage-cluster.png', folder / 'Tree_Leaves.png')
    return [*textures, 'Tree_Leaves.png']


class Geometry:
    def __init__(self):
        self.positions, self.normals, self.uv, self.indices = [], [], [], []

    def branch(self, start, end, lower, upper):
        start, end = np.array(start), np.array(end)
        direction = end-start
        height = np.linalg.norm(direction)
        along = direction/height
        u = np.cross(along, (0, 0, 1))
        u /= np.linalg.norm(u)
        v = np.cross(along, u)
        base = len(self.positions)
        sides = 10
        for i in range(sides+1):
            angle = i*math.tau/sides
            outward = math.cos(angle)*u+math.sin(angle)*v
            self.positions.extend((start+lower*outward, end+upper*outward))
            self.normals.extend((outward, outward))
            self.uv.extend(((i/sides, 0), (i/sides, -height)))
            if i:
                n = base+i*2
                self.indices.extend((n-2, n, n-1, n-1, n, n+1))

    def leaves(self, center, width, height, angle, rise):
        edge = np.array([math.cos(angle), 0., math.sin(angle)])*width*.5
        up = np.array([math.sin(angle)*rise, 1., -math.cos(angle)*rise])*height*.5
        center = np.array(center)
        normal = np.cross(edge, up)
        normal /= np.linalg.norm(normal)
        first = len(self.positions)
        self.positions.extend((center-edge-up, center+edge-up, center+edge+up, center-edge+up))
        self.normals.extend([normal]*4)
        self.uv.extend(((0, 1), (1, 1), (1, 0), (0, 0)))
        self.indices.extend(first+i for i in (0, 1, 2, 0, 2, 3))


def write_tree(folder, textures, name, upright):
    trunk, crown = Geometry(), Geometry()
    rng = np.random.default_rng(42+upright)
    spread = .77 if upright else 1.26
    trunk.branch((0, -.05, 0), (.10, 4.65, -.04), .22, .046)
    for branch in range(10):
        angle = branch*2.399963
        height = 2.15+branch*.27
        reach = spread*(1.60-branch*.079)
        end = (math.cos(angle)*reach, height+.92, math.sin(angle)*reach)
        trunk.branch((.04, height-.6, 0), end, .074-branch*.0044, .012)
        for i in range(12):
            offset = rng.normal(0, .51, 3)
            offset[1] *= .68
            width = rng.uniform(.91, 1.65)
            crown.leaves(np.array(end)+offset, width, width*.92, rng.uniform(0, math.tau), rng.uniform(-.75, .75))
    data = bytearray()
    doc = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}],
           'nodes': [{'name': name, 'mesh': 0}], 'meshes': [{'primitives': []}],
           'accessors': [], 'bufferViews': [], 'images': [{'uri': item} for item in textures],
           'textures': [{'source': i} for i in range(4)], 'materials': [
               {'name': 'Tree_Bark', 'pbrMetallicRoughness': {'baseColorTexture': {'index': 0},
                'metallicRoughnessTexture': {'index': 2}}, 'normalTexture': {'index': 1}},
               {'name': 'Tree_Leaves', 'alphaMode': 'MASK', 'alphaCutoff': .38, 'doubleSided': True,
                'pbrMetallicRoughness': {'baseColorTexture': {'index': 3}, 'baseColorFactor': [.64, .79, .55, 1.],
                                         'metallicFactor': 0., 'roughnessFactor': .89}},
           ]}
    for index, mesh in enumerate((trunk, crown)):
        accessors = []
        for values, dtype, kind in ((mesh.positions, '<f4', 'VEC3'), (mesh.normals, '<f4', 'VEC3'),
                                     (mesh.uv, '<f4', 'VEC2'), (mesh.indices, '<u4', 'SCALAR')):
            array = np.asarray(values, dtype=dtype)
            raw = array.tobytes()
            view = len(doc['bufferViews'])
            doc['bufferViews'].append({'buffer': 0, 'byteOffset': len(data), 'byteLength': len(raw)})
            accessors.append(len(doc['accessors']))
            accessor = {'bufferView': view, 'count': len(array), 'type': kind,
                        'componentType': 5125 if kind == 'SCALAR' else 5126}
            if values is mesh.positions:
                accessor.update(min=array.min(0).tolist(), max=array.max(0).tolist())
            doc['accessors'].append(accessor)
            data.extend(raw)
        p, n, uv, faces = accessors
        doc['meshes'][0]['primitives'].append({'attributes': {'POSITION': p, 'NORMAL': n, 'TEXCOORD_0': uv},
                                              'indices': faces, 'material': index})
    doc['buffers'] = [{'uri': name+'.bin', 'byteLength': len(data)}]
    (folder / (name+'.bin')).write_bytes(data)
    (folder / (name+'.gltf')).write_text(json.dumps(doc), encoding='utf-8')


def terrain_triangles(path):
    doc = json.loads(path.read_bytes())
    raw = (path.parent / doc['buffers'][0]['uri']).read_bytes()
    arrays = []
    for part in doc['meshes'][0]['primitives']:
        accessor = doc['accessors'][part['attributes']['POSITION']]
        offset = doc['bufferViews'][accessor['bufferView']]['byteOffset']
        pos = np.frombuffer(raw, '<f4', accessor['count']*3, offset).reshape(-1, 3, 3)
        arrays.append(pos)
    return np.concatenate(arrays)


def placement(folder, pilot):
    manifest = json.loads((pilot / 'manifest.json').read_bytes())
    source = json.loads((DATA / 'manifest.json').read_bytes())
    ox, oz = manifest['origin'][:2]
    rng = np.random.default_rng(72)
    result = []
    for tile in manifest['tiles']:
        tx, tz = tile['origin']
        key = tile['key'].replace('-', 'm')
        mask = np.frombuffer((pilot / (key+'-forest.bin')).read_bytes(), 'uint8').reshape(1000, 1000)
        path = next(pilot / asset['file'] for asset in manifest['assets']
                    if asset['tile'] == tile['key'] and asset['kind'] == 'terrain')
        tris = terrain_triangles(path)
        low, high = tris.min(1), tris.max(1)
        layers = json.loads((pilot / tile['layers']).read_text(encoding='utf-8'))
        roads = np.array(layers['roads']).reshape(-1, 5)[:, :4]/4.
        starts, deltas = roads[:, :2], roads[:, 2:]-roads[:, :2]
        denom = np.maximum(1.e-6, np.sum(deltas*deltas, axis=1))
        buildings = np.array([(b['x']-tx,b['z']-tz,max(b['w'],b['d'])/2.+2.)
                              for b in layers['buildings']])
        candidates = []
        for j in range(3, 999, 4):
            for i in range(3, 999, 4):
                x, z = (i+.5)*8, (j+.5)*8
                if mask[j, i] and (math.hypot(x+tx-ox,z+tz-oz)<1300 or
                                   math.hypot(x+tx-3428,z+tz+41850)<640):
                    candidates.append((x,z,float(rng.uniform(5.5,10.5)),bool(rng.random()<.28)))
        rng.shuffle(candidates)
        candidates = candidates[:240]
        candidates.extend((x,z,h,kind in ('upright','conifer')) for x,z,h,kind in
                          source.get('localGround',{}).get(tile['key'],{}).get('garden',{}).get('trees',[]))
        for x,z,height,upright in candidates:
            point = np.array([x,z])
            projection = np.clip(np.sum((point-starts)*deltas, axis=1)/denom,0.,1.)
            if np.min(np.linalg.norm(starts+projection[:,None]*deltas-point,axis=1))<5.5:
                continue
            if np.any(np.linalg.norm(buildings[:,:2]-point,axis=1)<buildings[:,2]):
                continue
            x,z = x+tx-ox,z+tz-oz
            nearby = (low[:,0]<=x)&(high[:,0]>=x)&(low[:,2]<=z)&(high[:,2]>=z)
            for a,b,c in tris[nearby].astype(float):
                u,v = (b-a)[[0,2]],(c-a)[[0,2]]
                matrix = np.column_stack((u,v))
                if abs(np.linalg.det(matrix))<1.e-6:
                    continue
                s,t = np.linalg.solve(matrix,np.array([x,z])-a[[0,2]])
                if min(s,t)>=-1.e-6 and s+t<=1.000001:
                    y = a[1]+s*(b[1]-a[1])+t*(c[1]-a[1])
                    result.append([x,z,y,height, bool(upright), float(rng.uniform(0,360))])
                    break
    (folder / 'locations.json').write_text(json.dumps(result), encoding='utf-8')
    print(f'{len(result)} trees placed from forest and garden data')


if __name__ == '__main__':
    pilot = Path(sys.argv[1]).resolve()
    output = pilot / 'trees'
    output.mkdir(parents=True, exist_ok=True)
    grass = np.asarray(Image.open(pilot/'textures/grass_rough.jpg').convert('RGB')).copy()
    grass[:,:,1] = np.round(186.+.24*grass[:,:,1]).astype('uint8')
    grass[:,:,2] = 0
    Image.fromarray(grass).save(output/'Grass_Dry_MetalRough.png')
    maps = get_textures(output)
    write_tree(output, maps, 'Tree_Broadleaf', False)
    write_tree(output, maps, 'Tree_Upright', True)
    placement(output, pilot)
