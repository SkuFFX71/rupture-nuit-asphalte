"""Texture and align the user's Meshy 6 Lite house for the Boullerand building tile."""

import importlib.util
from pathlib import Path
import sys

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree


spec=importlib.util.spec_from_file_location('residence',Path(__file__).with_name('build-bfc-residence.py'))
residence=importlib.util.module_from_spec(spec)
spec.loader.exec_module(residence)


def surface_materials():
    return [
        residence.pbr('Briques apparentes',False,((.59,.34,.235),(.48,.36,.29))),
        residence.pbr('Tuiles brunes en terre cuite',True,((.43,.31,.275),(.29,.21,.18))),
        residence.solid('Bandeaux vert gris',(.21,.225,.155),.73),
        residence.solid('Vitrages teintés',(.071,.116,.125),.23,.23),
        residence.solid('Menuiseries blanches',(.65,.65,.59),.47),
        residence.solid('Seuil et dallage',(.31,.28,.24),.90),
    ]


def map_point(x,y,z):
    return (-.990*x-.141*y,-.141*x+.990*y,z)


def glazing(apertures,materials):
    for slot,inner in [(3,True),(4,False)]:
        vertices=[]
        faces=[]
        for x,z,width,height,y in apertures:
            l,r=x-width/2,x+width/2
            b,t=z-height/2,z+height/2
            inset=.048
            panels=[(l+inset,r-inset,b+inset,t-inset)] if inner else [
                (l,l+inset,b,t),(r-inset,r,b,t),(l+inset,r-inset,b,b+inset),(l+inset,r-inset,t-inset,t),
                (x-inset/2,x+inset/2,b+inset,t-inset),
            ]
            for x1,x2,z1,z2 in panels:
                d=y-(.007 if inner else .016)
                a=len(vertices)
                vertices.extend(map_point(a,d,b) for a,b in [(x1,z1),(x2,z1),(x2,z2),(x1,z2)])
                faces.append((a,a+1,a+2,a+3))
        name=materials[slot].name
        data=bpy.data.meshes.new(name);data.from_pydata(vertices,[],faces);data.update()
        obj=bpy.data.objects.new(name,data);bpy.context.collection.objects.link(obj)
        data.materials.append(materials[slot])


def build(source,target):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(source))
    asset,=[o for o in bpy.context.scene.objects if o.type=='MESH']
    data=asset.data
    data.transform(asset.matrix_world)
    asset.matrix_world.identity()
    lo=Vector(tuple(min(v.co[i] for v in data.vertices) for i in range(3)))
    hi=Vector(tuple(max(v.co[i] for v in data.vertices) for i in range(3)))
    size=hi-lo
    assert min(size)>.4 and len(data.polygons)>25000
    print('Source Meshy',len(data.polygons),'faces',flush=True)
    # The long porch and two left-hand doors face the model's original +Y.
    for v in data.vertices:
        x,y,z=v.co
        v.co=(8.04-(x-lo.x)*17.72/size.x, -9.05+(hi.y-y)*17.5/size.y, -.44+(z-lo.z)*7.74/size.z)
    data.update()
    bpy.context.view_layer.objects.active=asset
    asset.select_set(True)
    reduction=asset.modifiers.new('Maillage navigateur','DECIMATE')
    reduction.ratio=.30
    bpy.ops.object.modifier_apply(modifier=reduction.name)
    data=asset.data
    data.update()

    materials=surface_materials()
    for material in materials:
        data.materials.append(material)
    uv=data.uv_layers.new(name='Projection métrique')
    tree=BVHTree.FromPolygons([v.co.copy() for v in data.vertices],[tuple(p.vertices) for p in data.polygons])
    apertures=[]
    # Positions and sizes of the visible recesses in this particular Meshy export.
    for x,z,width,height in [(-7.66,1.03,1.46,2.05),(-4.77,1.08,1.48,2.10),(-1.54,1.12,1.25,2.12),
                             (1.72,1.52,1.36,1.12),(5.76,1.50,1.29,1.11)]:
        samples=[]
        for dx in (-.4,0,.4):
            for dz in (-.35,0,.35):
                point,normal,*_=tree.ray_cast(Vector((x+dx*width,-13,z+dz*height)),Vector((0,1,0)),11)
                if point is not None and normal.y<-.42:
                    samples.append(point.y)
        if samples:
            apertures.append((x,z,width,height,sorted(samples)[min(1,len(samples)-1)]))
    for p in data.polygons:
        n=p.normal
        x,y,z=p.center
        slot=0
        if n.z>.33 and z>2.24:
            slot=1
        elif abs(n.z)<.48 and 2.36<z<2.63 and y<-8.45:
            slot=2
        elif abs(n.z)>.52 and z<.24 or z<-.10:
            slot=5
        p.material_index=slot
        p.use_smooth=False
        for li in p.loop_indices:
            a,b,c=data.vertices[data.loops[li].vertex_index].co
            if slot==1:
                uv.data[li].uv=(a/2.42,b/2.0)
            elif abs(n.x)>abs(n.y):
                uv.data[li].uv=(b/3.70,c/3.86)
            else:
                uv.data[li].uv=(a/3.70,c/3.86)

    # North-facing facade in the surveyed local tile, relative to the existing house anchor.
    for v in data.vertices:
        v.co=map_point(*v.co)
    data.update()
    glazing(apertures,materials)
    asset.name='Maison de Boullerand · Meshy 6 Lite'
    asset['source']='Meshy 6 Lite, CC BY 4.0. Calage et matériaux Blender pour Rupture.'
    print('Export',len(data.polygons),'faces','apertures',len(apertures),flush=True)
    target.parent.mkdir(parents=True,exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(target),export_format='GLB',export_apply=True,export_extras=True)


if __name__=='__main__':
    build(*(Path(arg).resolve() for arg in sys.argv[sys.argv.index('--')+1:]))
