"""Export a street-sized batch from the surveyed footprints and roof profiles."""
from importlib.util import module_from_spec, spec_from_file_location
import json
from math import cos, hypot, pi, sin
from pathlib import Path
import sys

import bpy

helper_path=Path(__file__).with_name('build-bfc-residence.py')
sys.dont_write_bytecode=True
spec=spec_from_file_location('bfc_residence',helper_path)
helper=module_from_spec(spec)
spec.loader.exec_module(helper)
Mesh,bar,inside,pbr,plaque,solid=(getattr(helper,name) for name in ('Mesh','bar','inside','pbr','plaque','solid'))


def bearing(a,b,rings):
    dx,dz=b[0]-a[0],b[1]-a[1]
    length=hypot(dx,dz)
    if length<.015:
        return None
    dx,dz=dx/length,dz/length
    nx,nz=-dz,dx
    x,z=(a[0]+b[0])*.5+nx*.03,(a[1]+b[1])*.5+nz*.03
    inner=inside(x,z,rings[0]) and not any(inside(x,z,hole) for hole in rings[1:])
    return (length,-dx,-dz,-nx,-nz) if inner else (length,dx,dz,nx,nz)


def building(piece, roofs, walls, details):
    roof=roofs[piece['roof']]
    metal,frames,glass,stone,doors,shutters=details
    id=int(piece['id'])
    kind=piece['kind']
    wall=walls[4] if kind==3 and id%3==0 else walls[id%len(walls[:4])]
    ox,oz=piece['offset']
    floor=piece['altitude']
    outline=[[(x+ox,z+oz) for x,z in points] for points in piece['rings']]
    _,coords,faces,perimeter=piece['profile']
    vertices=[(ox+x*.001,floor+y*.01,oz+z*.001) for x,z,y in zip(coords[::3],coords[1::3],coords[2::3])]
    edges=((b[0]-a[0],b[1]-a[1]) for a,b in zip(outline[0],outline[0][1:]+outline[0][:1]))
    edge=max(edges,key=lambda e:hypot(*e))
    dx,dz=edge[0]/hypot(*edge),edge[1]/hypot(*edge)
    for a,b,c in zip(faces[::3],faces[1::3],faces[2::3]):
        p,q,r=vertices[a],vertices[b],vertices[c]
        if (q[0]-p[0])*(r[2]-p[2])-(q[2]-p[2])*(r[0]-p[0])>0:
            q,r=r,q
        xyz=[p,q,r]
        roof.face(xyz,[((dx*(x-ox)+dz*(z-oz))/2.6,(-dz*(x-ox)+dx*(z-oz))/2.42) for x,_,z in xyz])
    for a,b in zip(perimeter[::2],perimeter[1::2]):
        p,q=vertices[a],vertices[b]
        side=bearing((p[0],p[2]),(q[0],q[2]),outline)
        if side is None:
            continue
        length,dx,dz,nx,nz=side
        if (q[0]-p[0])*dx+(q[2]-p[2])*dz<0:
            p,q=q,p
        low=piece['base']
        wall.face([(p[0],low,p[2]),(q[0],low,q[2]),q,p])
        if kind in (0,1) and length>.45 and abs(p[1]-q[1])<.15:
            bar(metal,(p[0]+nx*.057,p[1],p[2]+nz*.057),(q[0]+nx*.057,q[1],q[2]+nz*.057),.042,5)

    for a,b in zip(outline[0],outline[0][1:]+outline[0][:1]):
        side=bearing(a,b,outline)
        if side is None:
            continue
        length,dx,dz,nx,nz=side
        if length<3.35:
            continue
        facing=nx*piece['front'][0]+nz*piece['front'][1]>max(3,.60*hypot(*piece['front']))
        if kind not in (0,1) and not facing:
            continue
        residential=kind in (0,1)
        count=max(1,min(6,int(length/(3.45 if residential else 5.5))))
        for slot in range(count):
            t=(slot+1)/(count+1)
            x,z=a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t
            top=min(vertices,key=lambda v:(v[0]-x)**2+(v[2]-z)**2)[1]
            axis=(dx,dz); normal=(nx,nz)
            if top-floor<1.72:
                continue
            if facing and slot==0 and (not residential or count>=2):
                height=min(2.15,top-floor-.1)
                width=1.04 if residential else min(3.45,length*.55)
                plaque(doors,(x,floor+height*.5,z),axis,normal,width,height,.065,.047)
                if residential:
                    plaque(stone,(x,floor+.035,z),axis,normal,width+.12,.11,.16,.13)
                continue
            if not residential:
                continue
            for level in ([1.55,3.81] if top-floor>5.15 else [min(1.55,top-floor-.48)]):
                width=.86+.11*(id%3)
                height=1.04 if top-floor>2.5 else .78
                plaque(frames,(x,floor+level,z),axis,normal,width+.09,height+.09,.06,.043)
                plaque(glass,(x,floor+level,z),axis,normal,width-.052,height-.052,.04,.054)
                plaque(frames,(x,floor+level,z),axis,normal,.042,height-.02,.03,.060)
                if id%3==1:
                    for sign in (-1,1):
                        side_x,side_z=sign*(width*.5+.26)*dx,sign*(width*.5+.26)*dz
                        plaque(shutters,(x+side_x,floor+level,z+side_z),axis,normal,.39,height+.055,.045,.041)
                plaque(stone,(x,floor+level-height*.5-.09,z),axis,normal,width+.18,.095,.14,.12)


def hedge(mesh,x,y,z,wide,height,length,yaw,seed):
    across=(cos(yaw),-sin(yaw)); along=(sin(yaw),cos(yaw))
    count=max(2,round(length/.68))
    for segment in range(count):
        pos=(segment+.5)*length/count-length*.5
        cx,cz=x+along[0]*pos,z+along[1]*pos
        peak=height*(.87+.13*sin((segment+seed)*2.22))
        tiers=[]
        for level,spread in ((.10,.64),(.49,1),(.86,.71),(1,.18)):
            ring=[]
            for i in range(6):
                rad=(i+level*.44)*pi/3
                u=cos(rad)*wide*.56*spread
                v=sin(rad)*length/count*.73*spread
                ring.append((cx+across[0]*u+along[0]*v,y+level*peak,cz+across[1]*u+along[1]*v))
            tiers.append(ring)
        for lower,upper in zip(tiers,tiers[1:]):
            for i in range(6):
                j=(i+1)%6
                mesh.face([lower[i],upper[i],upper[j],lower[j]])
        mesh.face(list(reversed(tiers[-1])))


def main():
    source,dest=map(Path,sys.argv[sys.argv.index('--')+1:])
    config=json.loads(source.read_text(encoding='utf8'))
    bpy.ops.wm.read_factory_settings(use_empty=True)
    roofs={'tile':Mesh('Toits de terre cuite',pbr('Terre cuite des toits',True)),
           'slate':Mesh('Toits sombres',pbr('Toitures sombres',True,[(.39,.39,.36),(.23,.23,.23)])),
           'metal':Mesh('Couvertures grises',solid('Tole vieillie',(.42,.43,.42),.67,.25))}
    walls=[Mesh('Façades '+str(i+1),solid('Parois '+str(i+1),color,.9)) for i,color in enumerate([
        (.48,.42,.32),(.57,.51,.40),(.53,.46,.35),(.45,.43,.39),(.33,.31,.25)])]
    details=[Mesh(name,solid(name,tone,r)) for name,tone,r in [
        ('Zinc',(.32,.34,.35),.54),('Châssis',(.65,.61,.51),.60),('Vitres',(.060,.087,.095),.26),
        ('Appuis',(.48,.45,.38),.78),('Portes',(.145,.111,.076),.78),('Volets',(.19,.237,.182),.78)]]
    hedges=[Mesh('Haies '+str(i+1),solid('Feuillage '+str(i+1),color,.94)) for i,color in enumerate([
        (.127,.209,.061),(.111,.180,.060),(.151,.231,.078)])]
    for piece in config['pieces']:
        building(piece,roofs,walls,details)
    for i,item in enumerate(config['hedges']):
        hedge(hedges[i%len(hedges)],*item,i)
    for mesh in [*roofs.values(),*walls,*details,*hedges]:
        mesh.finish()
    bpy.context.preferences.filepaths.save_version=0
    bpy.ops.wm.save_as_mainfile(filepath=str(dest.with_suffix('.blend').resolve()))
    bpy.ops.export_scene.gltf(filepath=str(dest.resolve()),export_format='GLB',export_apply=True)


if __name__=='__main__':
    main()
