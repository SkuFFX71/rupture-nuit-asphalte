"""Rig the existing Père 2026 Meshy GLB for use in Rupture using Blender."""

import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector


# Joint positions in the original model's adult proportions. Z is height, -Y is forward.
JOINTS = {
    'Pelvis': ((.071,.004,.96),(.042,.018,1.12),None),
    'Spine': ((.042,.018,1.12),(.033,-.001,1.47),'Pelvis'),
    'Head': ((.034,-.006,1.52),(.042,-.034,1.84),'Spine'),
    'UpperArm.N': ((-.114,.045,1.48),(-.169,.151,1.20),'Spine'),
    'Forearm.N': ((-.169,.151,1.20),(-.211,.092,.94),'UpperArm.N'),
    'Hand.N': ((-.211,.092,.94),(-.234,.064,.85),'Forearm.N'),
    'UpperArm.P': ((.181,-.054,1.48),(.282,-.046,1.21),'Spine'),
    'Forearm.P': ((.282,-.046,1.21),(.285,-.134,.96),'UpperArm.P'),
    'Hand.P': ((.285,-.134,.96),(.267,-.177,.875),'Forearm.P'),
    'Thigh.N': ((-.055,.052,.94),(-.071,.030,.568),'Pelvis'),
    'Shin.N': ((-.071,.030,.568),(-.062,.052,.14),'Thigh.N'),
    'Foot.N': ((-.062,.052,.14),(-.166,-.104,.043),'Shin.N'),
    'Thigh.P': ((.135,-.031,.94),(.181,-.046,.568),'Pelvis'),
    'Shin.P': ((.181,-.046,.568),(.243,-.081,.14),'Thigh.P'),
    'Foot.P': ((.243,-.081,.14),(.269,-.228,.043),'Shin.P'),
}


def smooth(a, b, x):
    t = max(0, min(1, (x-a)/(b-a)))
    return t*t*(3-2*t)


def arm_share(point):
    x, y, z = point
    if z < .74 or z > 1.57:
        return 0
    if x < .04:
        boundary = -.145 if z < 1.20 else -.105
        return 1-smooth(boundary-.038, boundary+.014, x)
    # The bag and shoulder strap should follow the torso, even beside the wrist.
    boundary = .275 if z < 1.12 else .193 if z < 1.39 else .145
    bag = 1-smooth(-.119,-.070,y) if z < 1.122 else 0
    return smooth(boundary-.026,boundary+.021,x)*(1-bag*.72*(1-smooth(.278,.32,x)))


def weights(point):
    x, _, z = point
    side = 'N' if x < .067 else 'P'
    arm = arm_share(point)
    f = smooth(.165,.24,z)
    k = smooth(.48,.675,z)
    leg = 1-smooth(.82,1.005,z)
    spine = smooth(1.04,1.33,z)
    head = smooth(1.49,1.64,z)
    elbow = smooth(1.105,1.285,z)
    wrist = smooth(.88,1.014,z)
    return {
        f'Foot.{side}': (1-arm)*leg*(1-f),
        f'Shin.{side}': (1-arm)*leg*f*(1-k),
        f'Thigh.{side}': (1-arm)*leg*f*k,
        'Pelvis': (1-arm)*(1-leg)*(1-spine),
        'Spine': (1-arm)*(1-leg)*spine*(1-head),
        'Head': (1-arm)*(1-leg)*spine*head,
        f'UpperArm.{side}': arm*elbow,
        f'Forearm.{side}': arm*(1-elbow)*wrist,
        f'Hand.{side}': arm*(1-elbow)*(1-wrist),
    }


def prepare(source, target):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(source))
    mesh, = [obj for obj in bpy.context.scene.objects if obj.type=='MESH']
    bpy.context.view_layer.objects.active = mesh
    mesh.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    base = min(v.co.z for v in mesh.data.vertices)
    for v in mesh.data.vertices:
        v.co.z -= base
    bpy.ops.object.select_all(action='DESELECT')

    skeleton = bpy.data.armatures.new('Père 2026')
    rig = bpy.data.objects.new('Pere2026',skeleton)
    bpy.context.collection.objects.link(rig)
    bpy.context.view_layer.objects.active = rig
    rig.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    for name, (head,tail,parent) in JOINTS.items():
        bone = skeleton.edit_bones.new(name)
        bone.head, bone.tail = head,tail
        if parent:
            bone.parent = skeleton.edit_bones[parent]
        bone.align_roll(Vector((0,-1,0)))
    bpy.ops.object.mode_set(mode='OBJECT')

    # Keep the supplied UVs, colors, normals and roughness while reducing download size.
    for image in bpy.data.images:
        if image.type=='IMAGE' and max(image.size)>1024:
            width,height=image.size
            scale=1024/max(width,height)
            image.scale(round(width*scale), round(height*scale))
            image.pack()

    bpy.ops.object.select_all(action='DESELECT')
    bpy.context.view_layer.objects.active = mesh
    mesh.select_set(True)
    reduce = mesh.modifiers.new('Géométrie navigateur','DECIMATE')
    reduce.ratio = .46
    bpy.ops.object.modifier_apply(modifier=reduce.name)

    mesh.name='Pere2026_Meshy'
    groups={name:mesh.vertex_groups.new(name=name) for name in JOINTS}
    for v in mesh.data.vertices:
        influence=sorted(weights(v.co).items(),key=lambda item:item[1],reverse=True)[:4]
        total=sum(value for _,value in influence if value>.0001)
        for name,value in influence:
            if value>.0001:
                groups[name].add([v.index],value/total,'REPLACE')
    skin=mesh.modifiers.new('Ossature de marche','ARMATURE')
    skin.object=rig
    mesh.parent=rig
    bpy.context.view_layer.update()
    assert len(skeleton.bones)==15 and all(v.groups for v in mesh.data.vertices)
    assert math.isclose(min(v.co.z for v in mesh.data.vertices),0,abs_tol=.015)
    print('Rig',len(skeleton.bones),'joints',len(mesh.data.polygons),'faces',len(mesh.data.vertices),'vertices')
    print('Texture sizes',[(image.name,tuple(image.size)) for image in bpy.data.images])
    target.parent.mkdir(parents=True,exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(target),export_format='GLB',export_animations=False)


if __name__ == '__main__':
    prepare(*(Path(arg).resolve() for arg in sys.argv[sys.argv.index('--')+1:]))
