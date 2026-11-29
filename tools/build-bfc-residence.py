"""Build a measured BFC residence with Blender: blender -b -P this.py -- geometry.json model.glb."""
from collections import defaultdict
import json
from math import atan2, cos, hypot, pi, sin, sqrt
from pathlib import Path
import sys

import bpy
import numpy as np


def solid(name, color, roughness, metallic=0):
    mat=bpy.data.materials.new(name)
    mat.diffuse_color=(*color,1)
    mat.use_nodes=True
    shader=mat.node_tree.nodes.get('Principled BSDF')
    shader.inputs['Base Color'].default_value=(*color,1)
    shader.inputs['Roughness'].default_value=roughness
    shader.inputs['Metallic'].default_value=metallic
    return mat


def pbr(name, tile, tints=None):
    size=512
    rng=np.random.default_rng(32 if tile else 11)
    y,x=np.indices((size,size),dtype=np.float32)/size
    cols,rows=(10,8) if tile else (8,16)
    row=(y*rows).astype(int)
    u=x*cols+(row%2)*.5
    col=u.astype(int)%cols
    u=u%1
    v=y*rows%1
    seam=np.minimum(np.minimum(u,1-u),np.minimum(v,1-v))
    relief=np.clip((seam-(.020 if tile else .047))*(35 if tile else 24),0,1)
    grain=rng.normal(0,.013,(size,size))+.011*np.sin(x*510)*np.cos(y*378)
    variance=rng.uniform(.86,1.13,(rows,cols))[row,col]
    if tile:
        relief=(relief*.35+.65)*(.55+.44*np.sin(u*pi)**1.1)-.11*(v>.89)
        surface=np.array([.59,.40,.33])
        joints=np.array([.35,.23,.19])
        rough=.82+.11*(1-relief)+grain
        height=relief*.11+grain*.055
    else:
        surface=np.array([.56,.32,.24])
        joints=np.array([.54,.47,.37])
        rough=.85+.09*(1-relief)+grain
        height=relief*.085+grain*.095
    if tints:
        surface,joints=map(np.array,tints)
    rgb=joints+(surface*variance[:,:,None]-joints)*relief[:,:,None]+grain[:,:,None]
    nx=(np.roll(height,1,axis=1)-np.roll(height,-1,axis=1))*5
    ny=(np.roll(height,1,axis=0)-np.roll(height,-1,axis=0))*5
    normal=np.stack((nx,ny,np.ones_like(nx)),axis=-1)
    normal=.5+.5*normal/np.linalg.norm(normal,axis=2)[:,:,None]
    mat=solid(name,(.32,.12,.065),.85)
    nodes,links=mat.node_tree.nodes,mat.node_tree.links
    shader=nodes.get('Principled BSDF')
    def image(label, pixels, non_color):
        data=bpy.data.images.new(f'{name} {label}',width=size,height=size,alpha=False)
        if non_color:
            data.colorspace_settings.name='Non-Color'
        rgba=np.dstack((np.clip(pixels,0,1),np.ones((size,size)))).astype(np.float32)
        data.pixels.foreach_set(rgba.ravel())
        data.pack()
        node=nodes.new('ShaderNodeTexImage')
        node.image=data
        return node
    links.new(image('albédo',rgb,False).outputs['Color'],shader.inputs['Base Color'])
    links.new(image('rugosité',np.repeat(rough[:,:,None],3,axis=2),True).outputs['Color'],shader.inputs['Roughness'])
    bump=nodes.new('ShaderNodeNormalMap')
    bump.inputs['Strength'].default_value=.65
    links.new(image('normales',normal,True).outputs['Color'],bump.inputs['Color'])
    links.new(bump.outputs['Normal'],shader.inputs['Normal'])
    return mat


class Mesh:
    def __init__(self, name, mat):
        self.name,self.mat=name,mat
        self.vertices,self.faces,self.uv=[],[],[]

    def face(self, vertices, texture=None):
        first=len(self.vertices)
        self.vertices.extend((x,-z,y) for x,y,z in vertices)
        self.faces.append(tuple(range(first,first+len(vertices))))
        self.uv.extend(texture or [(0,0)]*len(vertices))

    def finish(self):
        if not self.faces:
            return
        data=bpy.data.meshes.new(self.name)
        data.from_pydata(self.vertices,[],self.faces)
        data.update()
        uv=data.uv_layers.new(name='UV')
        uv.uv.foreach_set('vector',np.asarray(self.uv,dtype=np.float32).ravel())
        obj=bpy.data.objects.new(self.name,data)
        bpy.context.collection.objects.link(obj)
        data.materials.append(self.mat)


def inside(x,z,outline):
    result=False
    for (ax,az),(bx,bz) in zip(outline,outline[1:]+outline[:1]):
        if (az>z)!=(bz>z) and x<(bx-ax)*(z-az)/(bz-az)+ax:
            result=not result
    return result


def bar(mesh, start, end, radius, sides=7):
    from mathutils import Vector
    a,b=Vector(start),Vector(end)
    axis=(b-a).normalized()
    side=axis.cross(Vector((0,1,0)))
    if side.length<.001:
        side=axis.cross(Vector((1,0,0)))
    side.normalize()
    up=axis.cross(side)
    if (b-a).length<.01:
        return
    ring=[radius*(cos(2*pi*i/sides)*side+sin(2*pi*i/sides)*up) for i in range(sides)]
    for p,q in zip(ring,ring[1:]+ring[:1]):
        mesh.face([a+p,b+p,b+q,a+q])
    mesh.face([a+p for p in ring])
    mesh.face([b+p for p in reversed(ring)])


def plaque(mesh, center, tangent, normal, w, h, depth, outset):
    x,y,z=center
    dx,dz=tangent
    nx,nz=normal
    quad=lambda p:[(x+dx*s+nx*p,y+t,z+dz*s+nz*p) for s,t in [(-w/2,-h/2),(w/2,-h/2),(w/2,h/2),(-w/2,h/2)]]
    outer,inner=quad(outset),quad(outset-depth)
    mesh.face(outer)
    for i in range(4):
        j=(i+1)%4
        mesh.face([outer[j],outer[i],inner[i],inner[j]])


def build_piece(piece, main, meshes):
    roof,brick,ridge,metal,frame,glass,stone,wood=meshes
    _,vertices,faces,boundary=piece['profile']
    ox,oz=piece['offset']
    outline=[(x+ox,z+oz) for x,z in piece['outline']]
    points=[(ox+x*.001,piece['altitude']+y*.01,oz+z*.001) for x,z,y in zip(vertices[::3],vertices[1::3],vertices[2::3])]
    triangles=list(zip(faces[::3],faces[1::3],faces[2::3]))
    edges=defaultdict(list)
    for triangle,panel in zip(triangles,piece['panels']):
        gx,gz,_=piece['slopes'][panel]
        run=hypot(gx,gz)
        dx,dz=gx/run,gz/run
        scale=sqrt(1+run**2)
        xyz=[points[i] for i in reversed(triangle)]
        roof.face(xyz,[((-dz*x+dx*z)/(10*.26),(dx*x+dz*z)*scale/(8*.34)) for x,_,z in xyz])
        for a,b in zip(triangle,triangle[1:]+triangle[:1]):
            other=next(i for i in triangle if i not in (a,b))
            edges[tuple(sorted((a,b)))].append((panel,other))
    for (a,b),sides in edges.items():
        if len(sides)!=2 or sides[0][0]==sides[1][0]:
            continue
        p,q=points[a],points[b]
        mid_y=(p[1]+q[1])*.5
        if all(points[i][1]<mid_y+.025 for _,i in sides):
            bar(ridge,(p[0],p[1]+.025,p[2]),(q[0],q[1]+.025,q[2]),.085)
    for a,b in zip(boundary[::2],boundary[1::2]):
        p,q=points[a],points[b]
        dx,dz=q[0]-p[0],q[2]-p[2]
        length=hypot(dx,dz)
        if length<.006:
            continue
        dx,dz=dx/length,dz/length
        nx,nz=-dz,dx
        mx,mz=(p[0]+q[0])*.5,(p[2]+q[2])*.5
        if inside(mx+nx*.025,mz+nz*.025,outline):
            p,q=q,p
            dx,dz,nx,nz=-dx,-dz,-nx,-nz
        low=piece['base']
        a=(p[0],low,p[2]); b=(q[0],low,q[2])
        u=(p[0]*dx+p[2]*dz)/(8*.235)
        v=u+length/(8*.235)
        brick.face([a,b,q,p],[(u,low/1.12),(v,low/1.12),(v,q[1]/1.12),(u,p[1]/1.12)])
        if abs(p[1]-q[1])<.18 and length>.45:
            bar(metal,(p[0]+nx*.064,p[1]-.035,p[2]+nz*.064),(q[0]+nx*.064,q[1]-.035,q[2]+nz*.064),.058)
    if not main:
        for a,b in zip(outline,outline[1:]+outline[:1]):
            if hypot(a[0]-b[0],a[1]-b[1])<7 or min(a[1],b[1])<4.8:
                continue
            x,z=(a[0]+b[0])*.5,(a[1]+b[1])*.5
            dx,dz=b[0]-a[0],b[1]-a[1]
            norm=hypot(dx,dz)
            dx,dz=dx/norm,dz/norm
            nx,nz=-dz,dx
            if inside(x+nx*.03,z+nz*.03,outline): dx,dz,nx,nz=-dx,-dz,-nx,-nz
            plaque(wood,(x,1.05,z),(dx,dz),(nx,nz),2.54,2.10,.08,.032)
        return
    for a,b in zip(outline,outline[1:]+outline[:1]):
        dx,dz=b[0]-a[0],b[1]-a[1]
        length=hypot(dx,dz)
        if length<4.4:
            continue
        dx,dz=dx/length,dz/length
        nx,nz=-dz,dx
        mx,mz=(a[0]+b[0])/2,(a[1]+b[1])/2
        if inside(mx+nx*.03,mz+nz*.03,outline): dx,dz,nx,nz=-dx,-dz,-nx,-nz
        axis=(dx,dz); normal=(nx,nz)
        for slot in range(1,int(length/3.45)+1):
            dist=length*slot/(int(length/3.45)+1)
            weight=dist/length
            x,z=a[0]+(b[0]-a[0])*weight,a[1]+(b[1]-a[1])*weight
            if z>4.1 and x<2.9:
                continue
            if z<0 and slot==1 and length>9:
                plaque(wood,(x,1.12,z),axis,normal,1.04,2.22,.10,.058)
                plaque(stone,(x,.035,z),axis,normal,1.18,.10,.18,.16)
                continue
            plaque(frame,(x,1.68,z),axis,normal,1.18,1.35,.10,.042)
            plaque(glass,(x,1.68,z),axis,normal,1.02,1.20,.04,.056)
            plaque(frame,(x,1.68,z),axis,normal,.042,1.25,.03,.076)
            plaque(stone,(x,1.005,z),axis,normal,1.23,.10,.16,.13)


def main():
    source,dest=map(Path,sys.argv[sys.argv.index('--')+1:])
    config=json.loads(source.read_text(encoding='utf8'))
    bpy.ops.wm.read_factory_settings(use_empty=True)
    meshes=[Mesh('Couverture de terre cuite',pbr('Tuiles de terre cuite',True)),
            Mesh('Murs de brique apparente',pbr('Briques et joints',False)),
            Mesh('Faîtages',solid('Argile des faîtages',(.30,.105,.060),.80)),
            Mesh('Gouttières',solid('Zinc patiné',(.25,.27,.28),.48,.52)),
            Mesh('Châssis',solid('Châssis écrus',(.57,.53,.45),.60)),
            Mesh('Vitrages',solid('Verre extérieur',(.071,.102,.108),.21,.30)),
            Mesh('Appuis',solid('Pierre calcaire',(.44,.41,.35),.81)),
            Mesh('Portes',solid('Bois sombre',(.104,.079,.051),.73))]
    for id,piece in config['pieces'].items():
        build_piece(piece,id==config['main'],meshes)
    for mesh in meshes:
        mesh.finish()
    dest.parent.mkdir(parents=True,exist_ok=True)
    bpy.context.preferences.filepaths.save_version=0
    bpy.ops.wm.save_as_mainfile(filepath=str(dest.with_suffix('.blend').resolve()))
    bpy.ops.export_scene.gltf(filepath=str(dest.resolve()),export_format='GLB',export_apply=True)


if __name__=='__main__':
    main()
