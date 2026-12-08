"""Low-poly crop plants for the fields (glTF, metres, Y up): wheat, maize, sunflower, rapeseed.

Each model is one instance on a field grid, so a wheat model is a whole tuft of stems.
Usage: python make-crop-plants.py OUT_FOLDER
"""
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np

RNG = np.random.default_rng(71)


class Mesh:
    def __init__(self):
        self.parts = {}  # material -> (positions, normals, indices)

    def tri(self, material, a, b, c):
        p, n, i = self.parts.setdefault(material, ([], [], []))
        a, b, c = map(np.asarray, (a, b, c))
        normal = np.cross(b - a, c - a)
        length = np.linalg.norm(normal)
        if length < 1e-9:
            return
        normal = normal / length
        base = len(p)
        p += [a, b, c]
        n += [normal] * 3
        i += [base, base + 1, base + 2]

    def quad(self, material, a, b, c, d):
        self.tri(material, a, b, c)
        self.tri(material, a, c, d)

    def ribbon(self, material, points, width, side):
        """A leaf or blade: a strip along points, 'side' gives the width direction."""
        side = np.asarray(side, float)
        for k in range(len(points) - 1):
            t0, t1 = k / (len(points) - 1), (k + 1) / (len(points) - 1)
            w0, w1 = width * math.sin(math.pi * min(.95, t0 * .9 + .08)), width * math.sin(math.pi * min(.95, t1 * .9 + .08))
            p0, p1 = np.asarray(points[k]), np.asarray(points[k + 1])
            self.quad(material, p0 - side * w0, p1 - side * w1, p1 + side * w1, p0 + side * w0)

    def stalk(self, material, bottom, top, radius, sides=5):
        bottom, top = np.asarray(bottom, float), np.asarray(top, float)
        for k in range(sides):
            a0, a1 = 2 * math.pi * k / sides, 2 * math.pi * (k + 1) / sides
            o0 = np.array([math.cos(a0), 0, math.sin(a0)]) * radius
            o1 = np.array([math.cos(a1), 0, math.sin(a1)]) * radius
            self.quad(material, bottom + o0, bottom + o1, top + o1 * .7, top + o0 * .7)

    def box(self, material, centre, half):
        c, h = np.asarray(centre, float), np.asarray(half, float)
        corners = [c + h * np.array([x, y, z]) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
        for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)):
            self.quad(material, *(corners[i] for i in f))


def wheat():
    m = Mesh()
    for _ in range(26):
        r, a = .38 * math.sqrt(RNG.random()), RNG.random() * 2 * math.pi
        x, z = r * math.cos(a), r * math.sin(a)
        h = RNG.uniform(.78, .95)
        lean = RNG.normal(0, .05, 2)
        top = np.array([x + lean[0], h, z + lean[1]])
        side = np.array([math.cos(a + 1.3), 0, math.sin(a + 1.3)])
        m.ribbon('Straw', [np.array([x, 0, z]), (np.array([x, 0, z]) + top) / 2, top], .007, side)
        d = (top - np.array([x, 0, z])) / np.linalg.norm(top - np.array([x, 0, z]))
        ear = top + d * .07
        for s in (side, np.cross(side, d)):
            m.ribbon('Ear', [top, (top + ear) / 2, ear], .012, s)
    for _ in range(10):  # low leaves
        r, a = .3 * math.sqrt(RNG.random()), RNG.random() * 2 * math.pi
        base = np.array([r * math.cos(a), 0, r * math.sin(a)])
        out = np.array([math.cos(a), 0, math.sin(a)])
        m.ribbon('Straw', [base, base + out * .12 + [0, .25, 0], base + out * .25 + [0, .35, 0]], .01, np.cross(out, [0, 1, 0]))
    return m, {'Straw': [.62, .5, .2], 'Ear': [.72, .56, .22]}


def maize():
    m = Mesh()
    m.stalk('Stalk', [0, 0, 0], [0, 2.25, 0], .022)
    for k in range(9):
        h = .35 + k * .2
        a = k * 2.4 + RNG.uniform(-.3, .3)
        out = np.array([math.cos(a), 0, math.sin(a)])
        length = .75 - abs(k - 4) * .05
        pts = [np.array([0, h, 0]) + out * t * length + np.array([0, .35 * t - .55 * t * t, 0]) * length for t in np.linspace(0, 1, 5)]
        m.ribbon('Leaf', pts, .045, np.cross(out, [0, 1, 0]))
    m.box('Cob', [.04, 1.05, 0], [.035, .11, .035])
    for k in range(6):  # tassel
        a = k * math.pi / 3
        out = np.array([math.cos(a), 0, math.sin(a)])
        m.ribbon('Tassel', [np.array([0, 2.25, 0]), np.array([0, 2.25, 0]) + out * .12 + [0, .12, 0], np.array([0, 2.25, 0]) + out * .22 + [0, .05, 0]], .006, np.cross(out, [0, 1, 0]))
    return m, {'Stalk': [.16, .3, .06], 'Leaf': [.13, .27, .05], 'Cob': [.42, .42, .15], 'Tassel': [.55, .45, .2]}


def sunflower():
    m = Mesh()
    m.stalk('Stalk', [0, 0, 0], [0, 1.7, 0], .025)
    for k in range(7):
        h = .3 + k * .19
        a = k * 2.3
        out = np.array([math.cos(a), 0, math.sin(a)])
        size = .26 - k * .015
        pts = [np.array([0, h, 0]) + out * t * size * 1.4 + np.array([0, .15 * t - .2 * t * t, 0]) for t in np.linspace(0, 1, 4)]
        m.ribbon('Leaf', pts, size * .45, np.cross(out, [0, 1, 0]))
    # Head facing +X, tilted down a little.
    centre = np.array([.06, 1.72, 0])
    facing = np.array([math.cos(.35), -math.sin(.35), 0])
    u = np.array([0, 0, 1.])
    v = np.cross(facing, u)
    ring = [centre + (u * math.cos(t) + v * math.sin(t)) * .14 for t in np.linspace(0, 2 * math.pi, 14)]
    for k in range(13):
        m.tri('Disc', centre + facing * .02, ring[k], ring[k + 1])
        m.tri('Disc', centre - facing * .03, ring[k + 1], ring[k])
    for k in range(22):
        t = 2 * math.pi * k / 22
        d = u * math.cos(t) + v * math.sin(t)
        base = centre + d * .13
        m.ribbon('Petal', [base, base + d * .06 + facing * .01, base + d * .11], .025, np.cross(d, facing))
    return m, {'Stalk': [.18, .3, .07], 'Leaf': [.15, .3, .06], 'Disc': [.12, .07, .03], 'Petal': [.95, .7, .03]}


def rapeseed():
    m = Mesh()
    for _ in range(9):
        a, r = RNG.random() * 2 * math.pi, .15 * RNG.random()
        base = np.array([r * math.cos(a), 0, r * math.sin(a)])
        top = base + [RNG.normal(0, .08), RNG.uniform(1.0, 1.3), RNG.normal(0, .08)]
        m.stalk('Stalk', base, top, .008, 4)
        for _ in range(7):
            p = top + RNG.normal(0, .05, 3) * [1, .6, 1]
            m.box('Flower', p, [.035, .025, .035])
    for k in range(6):
        a = k * 1.05
        out = np.array([math.cos(a), 0, math.sin(a)])
        m.ribbon('Leaf', [np.array([0, .05, 0]), out * .18 + [0, .3, 0], out * .3 + [0, .25, 0]], .06, np.cross(out, [0, 1, 0]))
    return m, {'Stalk': [.25, .35, .1], 'Leaf': [.2, .34, .1], 'Flower': [.95, .82, .05]}


def write_glb(path, mesh, colours):
    gl = {'asset': {'version': '2.0', 'generator': 'Rupture crops'}, 'scene': 0, 'scenes': [{'nodes': [0]}],
          'nodes': [{'name': path.stem, 'mesh': 0}], 'meshes': [{'name': path.stem, 'primitives': []}],
          'materials': [], 'accessors': [], 'bufferViews': [], 'buffers': []}
    blob = bytearray()

    def view(data, target):
        while len(blob) % 4:
            blob.append(0)
        gl['bufferViews'].append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(data), 'target': target})
        blob.extend(data)
        return len(gl['bufferViews']) - 1

    for name, (p, n, i) in mesh.parts.items():
        P, N, I = np.asarray(p, np.float32), np.asarray(n, np.float32), np.asarray(i, np.uint32)
        acc = len(gl['accessors'])
        gl['accessors'] += [
            {'bufferView': view(P.tobytes(), 34962), 'componentType': 5126, 'count': len(P), 'type': 'VEC3', 'min': P.min(0).tolist(), 'max': P.max(0).tolist()},
            {'bufferView': view(N.tobytes(), 34962), 'componentType': 5126, 'count': len(N), 'type': 'VEC3'},
            {'bufferView': view(I.tobytes(), 34963), 'componentType': 5125, 'count': len(I), 'type': 'SCALAR'}]
        gl['materials'].append({'name': name, 'doubleSided': True,
                                'pbrMetallicRoughness': {'baseColorFactor': colours[name] + [1], 'metallicFactor': 0, 'roughnessFactor': .8}})
        gl['meshes'][0]['primitives'].append({'attributes': {'POSITION': acc, 'NORMAL': acc + 1}, 'indices': acc + 2,
                                              'material': len(gl['materials']) - 1})
    gl['buffers'].append({'byteLength': len(blob)})
    js = json.dumps(gl, separators=(',', ':')).encode()
    js += b' ' * ((4 - len(js) % 4) % 4)
    while len(blob) % 4:
        blob.append(0)
    path.write_bytes(struct.pack('<III', 0x46546C67, 2, 28 + len(js) + len(blob)) + struct.pack('<I', len(js)) + b'JSON' + js
                     + struct.pack('<I', len(blob)) + b'BIN\0' + bytes(blob))
    return sum(len(i) for _, _, i in mesh.parts.values()) // 3


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for name, build in (('SM_Wheat', wheat), ('SM_Maize', maize), ('SM_Sunflower', sunflower), ('SM_Rapeseed', rapeseed)):
        mesh, colours = build()
        print(name, write_glb(out / f'{name}.glb', mesh, colours), 'triangles')


if __name__ == '__main__':
    main()
