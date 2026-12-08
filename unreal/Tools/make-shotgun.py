"""Pump-action shotgun (Remington 870 style) as glTF: metres, X = barrel, Y = up, Z = side.

Origin is where the right hand holds the pistol grip, like the weapons of Unreal's template
(attached to the mannequin's HandGrip_R socket). Materials: gun metal, black polymer, walnut.
Usage: python make-shotgun.py OUT.glb
"""
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np

parts = {}


def add(material, verts, normals, tris):
    p = parts.setdefault(material, [[], [], []])
    base = sum(len(v) for v in p[0])
    p[0].append(np.asarray(verts, np.float32))
    p[1].append(np.asarray(normals, np.float32))
    p[2].append(np.asarray(tris, np.uint32) + base)


def poly_solid(material, rings):
    """Closed solid from a list of rings (same vertex count): side faces, flat caps."""
    rings = [np.asarray(r, float) for r in rings]
    n = len(rings[0])
    for a, b in zip(rings, rings[1:]):
        for i in range(n):
            j = (i + 1) % n
            q = [a[i], a[j], b[j], b[i]]
            nrm = np.cross(q[1] - q[0], q[3] - q[0])
            ln = np.linalg.norm(nrm)
            if ln < 1e-12:
                continue
            nrm /= ln
            add(material, q, [nrm] * 4, [[0, 1, 2], [0, 2, 3]])
    for ring, sign in ((rings[0], -1), (rings[-1], 1)):
        c = ring.mean(0)
        nrm = np.cross(ring[1] - ring[0], ring[2] - ring[0])
        nrm /= np.linalg.norm(nrm) or 1
        if np.dot(nrm, ring.mean(0) - np.mean([r.mean(0) for r in rings], 0)) < 0:
            nrm = -nrm
        verts = [c] + list(ring)
        tris = [[0, i + 1, (i + 1) % n + 1] for i in range(n)]
        add(material, verts, [nrm] * (n + 1), tris)


def tube(material, x0, x1, y, z, r, seg=18):
    """Cylinder along X with smooth normals."""
    a = np.linspace(0, 2 * math.pi, seg, endpoint=False)
    ring = np.stack([np.zeros(seg), np.cos(a) * r, np.sin(a) * r], 1)
    verts, normals, tris = [], [], []
    for x in (x0, x1):
        verts += list(ring + [x, y, z])
        normals += list(ring / r)
    for i in range(seg):
        j = (i + 1) % seg
        tris += [[i, j, seg + j], [i, seg + j, seg + i]]
    add(material, verts, normals, tris)
    for x, s in ((x0, -1), (x1, 1)):
        c = [x, y, z]
        add(material, [c] + list(ring + [x, y, z]), [[s, 0, 0]] * (seg + 1),
            [[0, i + 1, (i + 1) % seg + 1] for i in range(seg)])


def box(material, x0, x1, y0, y1, w):
    z = w / 2
    poly_solid(material, [[[x0, y0, -z], [x0, y1, -z], [x0, y1, z], [x0, y0, z]],
                          [[x1, y0, -z], [x1, y1, -z], [x1, y1, z], [x1, y0, z]]])


def profile(material, pts, w):
    """Extrude a side profile (x, y points, convex) across the width."""
    z = w / 2
    poly_solid(material, [[[x, y, -z] for x, y in pts], [[x, y, z] for x, y in pts]] and
               [[[x, y, -z] for x, y in pts], [[x, y, z] for x, y in pts]])


def build():
    # Receiver (y 0 = top of the grip), barrel and magazine tube in front of it.
    box('metal', -0.05, 0.16, 0.0, 0.07, 0.044)
    box('metal', -0.03, 0.14, 0.07, 0.078, 0.03)          # top rib of the receiver
    tube('metal', 0.16, 0.71, 0.052, 0, 0.0115)           # barrel
    tube('metal', 0.16, 0.63, 0.020, 0, 0.0105)           # magazine tube
    tube('metal', 0.625, 0.66, 0.020, 0, 0.013)           # magazine cap
    box('metal', 0.60, 0.64, 0.020, 0.052, 0.012)         # barrel ring
    tube('metal', 0.70, 0.706, 0.067, 0, 0.0025)          # front bead
    box('metal', 0.16, 0.71, 0.0625, 0.066, 0.006)        # vent rib
    # Pump: black ribbed fore-end around the magazine tube.
    for k in range(9):
        x = 0.23 + k * 0.02
        tube('polymer', x, x + 0.014, 0.024, 0, 0.024)
        tube('polymer', x + 0.014, x + 0.02, 0.024, 0, 0.021)
    # Trigger guard and trigger.
    box('metal', -0.03, 0.06, -0.012, 0.0, 0.012)
    box('metal', -0.03, -0.022, -0.04, -0.012, 0.012)
    box('metal', 0.052, 0.06, -0.04, -0.012, 0.012)
    box('metal', -0.03, 0.06, -0.046, -0.04, 0.012)
    box('metal', 0.012, 0.02, -0.032, -0.006, 0.005)
    # Walnut stock and pistol grip.
    profile('wood', [(-0.05, 0.065), (-0.05, -0.005), (-0.42, -0.115), (-0.43, -0.11), (-0.43, 0.035)], 0.04)
    profile('wood', [(-0.035, 0.0), (-0.10, -0.12), (-0.135, -0.11), (-0.08, 0.02)], 0.036)
    box('polymer', -0.445, -0.43, -0.115, 0.04, 0.042)    # recoil pad


def write(path):
    mats = {'metal': ([0.05, 0.05, 0.055, 1], 0.85, 0.32),
            'polymer': ([0.02, 0.02, 0.022, 1], 0.0, 0.55),
            'wood': ([0.30, 0.13, 0.05, 1], 0.0, 0.5)}
    names = list(parts)
    blob = bytearray()
    views, accs, prims = [], [], []

    def view(data, target):
        while len(blob) % 4:
            blob.append(0)
        views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(data), 'target': target})
        blob.extend(data)
        return len(views) - 1

    for m, name in enumerate(names):
        v, n, t = (np.concatenate(x) for x in parts[name])
        v = v + np.array([0.075, 0.045, 0.0], np.float32)  # hand on the pistol grip at the origin
        accs.append({'bufferView': view(v.astype(np.float32).tobytes(), 34962), 'componentType': 5126, 'count': len(v),
                     'type': 'VEC3', 'min': v.min(0).tolist(), 'max': v.max(0).tolist()})
        accs.append({'bufferView': view(n.astype(np.float32).tobytes(), 34962), 'componentType': 5126, 'count': len(n), 'type': 'VEC3'})
        accs.append({'bufferView': view(t.astype(np.uint32).ravel().tobytes(), 34963), 'componentType': 5125, 'count': t.size, 'type': 'SCALAR'})
        prims.append({'attributes': {'POSITION': 3 * m, 'NORMAL': 3 * m + 1}, 'indices': 3 * m + 2, 'material': m})
    gltf = {'asset': {'version': '2.0', 'generator': 'Rupture make-shotgun.py'}, 'scene': 0,
            'scenes': [{'nodes': [0]}], 'nodes': [{'name': 'SM_Shotgun', 'mesh': 0}],
            'meshes': [{'name': 'SM_Shotgun', 'primitives': prims}],
            'materials': [{'name': n.capitalize(), 'pbrMetallicRoughness': {'baseColorFactor': mats[n][0],
                           'metallicFactor': mats[n][1], 'roughnessFactor': mats[n][2]}} for n in names],
            'buffers': [{'byteLength': len(blob)}], 'bufferViews': views, 'accessors': accs}
    js = json.dumps(gltf, separators=(',', ':')).encode()
    js += b' ' * ((4 - len(js) % 4) % 4)
    while len(blob) % 4:
        blob.append(0)
    Path(path).write_bytes(struct.pack('<III', 0x46546C67, 2, 28 + len(js) + len(blob)) + struct.pack('<I', len(js)) +
                           b'JSON' + js + struct.pack('<I', len(blob)) + b'BIN\0' + bytes(blob))


if __name__ == '__main__':
    build()
    write(sys.argv[1] if len(sys.argv) > 1 else 'shotgun.glb')
    print('triangles', sum(sum(len(t) for t in p[2]) for p in parts.values()))
