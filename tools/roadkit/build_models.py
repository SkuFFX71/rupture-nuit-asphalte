"""Build original metre-scale French roadside equipment in Blender 4.x.

    blender -b -t 4 -P tools/roadkit/build_models.py -- bfc/roadkit
"""
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector


PALETTE = {
    'galva':((.61,.65,.69),.91,.41), 'aluminium':((.76,.79,.82),.84,.29),
    'inox':((.56,.59,.61),.88,.31), 'beton':((.49,.47,.43),0,.84),
    'asphalte':((.088,.094,.104),0,.91), 'bois':((.31,.205,.116),0,.79),
    'noir':((.02,.025,.032),0,.58), 'blanc':((.85,.87,.85),0,.38),
    'rouge':((.62,.018,.026),0,.36), 'bleu':((.023,.10,.39),0,.32),
    'vert':((.036,.29,.12),0,.37), 'jaune':((.98,.66,.019),0,.38),
    'orange':((.85,.248,.025),0,.42), 'verre':((.21,.43,.52),.06,.21),
}
MAT = {}
COUNTS = {}
ROOT = None
LOD = 0


def material(name, rgb, metal, roughness):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*rgb,1)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    bsdf = nodes.get('Principled BSDF')
    bsdf.inputs['Base Color'].default_value = (*rgb,1)
    bsdf.inputs['Metallic'].default_value = metal
    bsdf.inputs['Roughness'].default_value = roughness
    if name in ('galva','beton','asphalte','bois','aluminium'):
        # Original seamless microtexture. Shared by all GLB primitives of this material.
        size = 64
        image = bpy.data.images.new(f'{name}-albedo',width=size,height=size,alpha=False)
        pixels = []
        for j in range(size):
            for i in range(size):
                seed = ((i*907633)^(j*247597)^(i*j*9691)) % 256
                scale = .91+.12*seed/255+.048*math.sin(i*math.tau/size*5+j*math.tau/size*3)
                if name=='bois':
                    scale += .075*math.cos((j+.5*math.sin(i*math.tau/size))*math.tau/size*11)
                pixels.extend([min(1,c*scale) for c in rgb]+[1])
        image.pixels.foreach_set(pixels)
        image.pack()
        tex = nodes.new('ShaderNodeTexImage'); tex.image = image
        mat.node_tree.links.new(tex.outputs['Color'],bsdf.inputs['Base Color'])
        normal_image = bpy.data.images.new(f'{name}-normal',width=size,height=size,alpha=False)
        normal_image.colorspace_settings.name = 'Non-Color'
        direction = []
        for j in range(size):
            for i in range(size):
                direction.extend((.5+.053*math.cos(i*math.tau/size*17+j*math.tau/size*3),
                                  .5+.053*math.sin(j*math.tau/size*19+i*math.tau/size*7),.994,1))
        normal_image.pixels.foreach_set(direction)
        normal_image.pack()
        normal = nodes.new('ShaderNodeNormalMap')
        normal.inputs['Strength'].default_value = .35
        sample = nodes.new('ShaderNodeTexImage');sample.image = normal_image
        mat.node_tree.links.new(sample.outputs['Color'],normal.inputs['Color'])
        mat.node_tree.links.new(normal.outputs['Normal'],bsdf.inputs['Normal'])
    return mat


def point(p):
    x,y,z = p
    return x,-z,y


def mesh(name, vertices, faces, mat):
    shape = bpy.data.meshes.new(name)
    shape.from_pydata([point(p) for p in vertices],[],faces)
    shape.update()
    layer=shape.uv_layers.new(name='UVMap')
    for polygon in shape.polygons:
        axis = max(range(3),key=lambda i:abs(polygon.normal[i]))
        basis = [(1,2),(0,2),(0,1)][axis]
        for loop in polygon.loop_indices:
            xyz = shape.vertices[shape.loops[loop].vertex_index].co
            layer.data[loop].uv = (xyz[basis[0]],xyz[basis[1]])
    item=bpy.data.objects.new(name,shape)
    bpy.context.collection.objects.link(item)
    item.parent=ROOT
    item.data.materials.append(MAT[mat])
    COUNTS[ROOT.name]+=sum(len(poly.vertices)-2 for poly in shape.polygons)
    return item


def extrusion(name, section, z0, z1, mat):
    n=len(section)
    vertices = [(x,y,z) for z in (z0,z1) for x,y in section]
    faces = [tuple(reversed(range(n))),tuple(range(n,n*2))]
    faces += [(i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n)]
    a=mesh(name,vertices,faces,mat)
    return a


def block(name,x,y,z,w,h,d,mat):
    return extrusion(name,[(x-w/2,y-h/2),(x+w/2,y-h/2),(x+w/2,y+h/2),(x-w/2,y+h/2)],z-d/2,z+d/2,mat)


def column(name,x,z,levels,mat,sides=None):
    count = sides or (16,9,5)[LOD]
    vertex = [(x+radius*math.sin(math.tau*i/count),y,z+radius*math.cos(math.tau*i/count)) for y,radius in levels for i in range(count)]
    faces = [tuple(reversed(range(count)))]
    for k in range(len(levels)-1):
        for i in range(count):
            a=k*count+i;b=k*count+(i+1)%count
            faces.append((a,b,b+count,a+count))
    faces.append(tuple(range(len(vertex)-count,len(vertex))))
    return mesh(name,vertex,faces,mat)


def tube(name,a,b,r,mat,sides=None):
    vec=Vector(b)-Vector(a)
    if vec.length < .001:
        return
    direction=vec.normalized()
    tangent=direction.cross(Vector((0,0,1)))
    if tangent.length<.01:
        tangent=direction.cross(Vector((1,0,0)))
    tangent.normalize()
    cross=direction.cross(tangent)
    count=sides or (12,8,5)[LOD]
    rim=[(tangent*math.cos(i*math.tau/count)+cross*math.sin(i*math.tau/count))*r for i in range(count)]
    verts=[tuple(Vector(at)+d) for at in (a,b) for d in rim]
    faces=[tuple(reversed(range(count))),tuple(range(count,count*2))]
    faces.extend((i,(i+1)%count,(i+1)%count+count,i+count) for i in range(count))
    mesh(name,verts,faces,mat)


def rect(x,y,w,h,clip=.04):
    a,b=w/2,h/2
    d=min(clip,a*.4,b*.4)
    return [(x-a+d,y-b),(x+a-d,y-b),(x+a,y-b+d),(x+a,y+b-d),
            (x+a-d,y+b),(x-a+d,y+b),(x-a,y+b-d),(x-a,y-b+d)]


def ring(x,y,r,n,phase=0):
    return [(x+math.cos(phase+i*math.tau/n)*r,y+math.sin(phase+i*math.tau/n)*r) for i in range(n)]


def label(words,x,y,z,height,mat):
    text=bpy.data.curves.new(words,'FONT')
    text.body=words;text.align_x='CENTER';text.align_y='CENTER';text.size=height
    text.resolution_u=4 if LOD==0 else 2
    obj=bpy.data.objects.new(words,text);bpy.context.collection.objects.link(obj)
    obj.rotation_euler.x=math.pi/2;obj.location=point((x,y,z));obj.parent=ROOT
    obj.data.materials.append(MAT[mat])
    COUNTS[ROOT.name]+=len(words)*24


def foundation(x,z=.0):
    block('Socle',x,.065,z,.35,.13,.36,'beton')


def post(x,height,z=0):
    if LOD<2:
        foundation(x,z)
    column('Montant galvanisé',x,z,[(0,.048),(height,.048)],'galva')


def face(name,outline,inside,face_color,trim='blanc'):
    extrusion(name+' — tôle',outline,-.027,.014,'aluminium')
    extrusion(name+' — liseré',outline,.014,.019,trim)
    extrusion(name+' — face',inside,.019,.023,face_color)


def fasteners(x,y,z=.027):
    if LOD==0:
        for offset in (-.018,.018):
            tube('Boulon six pans',(x+offset,y,z-.018),(x+offset,y,z+.009),.009,'inox',6)


def directional(name):
    widths={'d20':1.6,'d21':2.2,'d30':2.3,'d40':3.0,'d60':2.8,'sign_twin':3.2,'service_board':2.3,'town_in':1.85,'town_out':1.85}
    w=widths[name];h=.65 if name in ('d20','d21','town_in','town_out') else 1.05
    y=1.67+h/2
    supports=[0] if w<=2.3 else [-w*.29,w*.29]
    for x in supports:
        post(x,y+h*.42,-.075);fasteners(x,y)
        if LOD==0:
            block('Bride arrière',x,y,-.05,.21,.16,.048,'galva')
    outer=rect(0,y,w,h)
    inner=rect(0,y,w-.072,h-.072)
    if name in ('d20','d21'):
        outer=[(-w/2,y-h/2),(w*.36,y-h/2),(w/2,y),(w*.36,y+h/2),(-w/2,y+h/2)]
        inner=[(-w/2+.036,y-h/2+.036),(w*.35,y-h/2+.036),(w/2-.061,y),(w*.35,y+h/2-.036),(-w/2+.036,y+h/2-.036)]
    colour='bleu' if name in ('d40','d60','service_board') else 'vert' if name=='d30' else 'blanc'
    face(name,outer,inner,colour,'rouge' if name=='town_in' else 'noir' if colour=='blanc' else 'blanc')
    if name=='town_out':
        tube('Barre oblique',(-.78,y-.23,.028),(.78,y+.23,.028),.019,'rouge',4)
    if LOD==0 and name not in ('town_in','town_out'):
        for x in (-w*.34,w*.34):
            block('Profil de renfort arrière',x,y,-.046,.035,h*.88,.05,'aluminium')


def regulatory(name):
    y=2.08
    post(0,y+.17,-.075)
    sides=(36,20,10)[LOD]
    if name in ('zone_30','zone_end_30'):
        end=name=='zone_end_30'
        face(name,rect(0,y,.73,1.02),rect(0,y,.69,.98),'blanc','noir')
        label('FIN DE ZONE' if end else 'ZONE',0,y+.32,.029,.105,'noir')
        extrusion('Cercle',ring(0,y-.086,.262,sides),.024,.027,'noir' if end else 'rouge')
        extrusion('Disque',ring(0,y-.086,.203,sides),.027,.029,'blanc')
        label('30',0,y-.086,.032,.236,'noir')
        if end:
            tube('Fin de zone',(-.19,y-.27,.036),(.19,y+.098,.036),.027,'noir',4)
    elif name.startswith('end_speed_') or name=='restrictions_end':
        face(name,ring(0,y,.41,sides),ring(0,y,.382,sides),'blanc','noir')
        if name.startswith('end_speed_'):
            label(name.removeprefix('end_speed_'),0,y,.028,.32,'noir')
        tube('Fin de prescription',(-.24,y-.24,.035),(.24,y+.24,.035),.036,'noir',4)
    elif name.startswith('speed_') or name in ('no_entry','roundabout'):
        shade='rouge' if name=='no_entry' else 'bleu' if name=='roundabout' else 'blanc'
        face(name,ring(0,y,.41,sides),ring(0,y,.339,sides),shade,'rouge' if name!='roundabout' else 'blanc')
        if name.startswith('speed_'):
            label(name.split('_')[1],0,y,.028,.38,'noir')
        elif name=='no_entry':
            extrusion('Trait blanc',rect(0,y,.51,.10,.015),.025,.031,'blanc')
        else:
            for i in range(3):
                ang=i*math.tau/3
                a=(math.cos(ang)*.155,y+math.sin(ang)*.155,.03)
                b=(math.cos(ang+.58)*.155,y+math.sin(ang+.58)*.155,.03)
                tube('Flèche circulaire',a,b,.028,'blanc',5)
                extrusion('Pointe',[(b[0]-.036,b[1]-.034),(b[0]+.05,b[1]),(b[0]-.036,b[1]+.034)],.028,.033,'blanc')
    elif name=='stop':
        face(name,ring(0,y,.47,8,math.pi/8),ring(0,y,.435,8,math.pi/8),'rouge')
        label('STOP',0,y,.028,.26,'blanc')
    elif name in ('yield','bend_left','bend_right','work_warning'):
        phase=-math.pi/2 if name=='yield' else math.pi/2
        face(name,ring(0,y,.55,3,phase),ring(0,y,.42,3,phase),'blanc' if name!='work_warning' else 'jaune','rouge')
        if name.startswith('bend_'):
            s=-1 if name=='bend_left' else 1
            extrusion('Virage',[(s*x,y+h) for x,h in [(-.025,-.21),(.045,-.21),(.045,-.10),(.16,.015),(.16,.10),(.093,.10),(.093,.02),(-.025,-.065)]],.025,.031,'noir')
        if name=='work_warning':
            label('!',0,y-.12,.027,.28,'noir')
    elif name=='priority':
        face(name,ring(0,y,.45,4),ring(0,y,.33,4),'jaune')
    elif name in ('motorway','motorway_end'):
        face(name,rect(0,y,1,.95),rect(0,y,.93,.88),'bleu')
        for side in (-1,1):
            extrusion('Chaussée',[(side*x,y+h) for x,h in [(.12,.24),(.19,.24),(.31,-.31),(.10,-.31)]],.023,.029,'blanc')
        extrusion('Passage supérieur',rect(0,y+.065,.68,.075,.012),.023,.031,'blanc')
        if name=='motorway_end':
            tube('Fin autoroute',(-.42,y-.35,.035),(.42,y+.35,.035),.051,'rouge',4)
    elif name=='exit':
        face(name,rect(0,y,1.15,.49),rect(0,y,1.07,.41),'noir')
        label('↗',0,y,.029,.31,'blanc')
    else:
        letter=name[-1].upper()
        bg={'A':'rouge','N':'rouge','D':'jaune','E':'vert'}[letter]
        face(name,rect(0,y,.88,.39),rect(0,y,.81,.32),bg)
        label(letter,0,y,.028,.24,'noir' if bg=='jaune' else 'blanc')


def steel_rail(name):
    # Cross section in the x/y plane, long axis z. The sheet is closed at both ends.
    profile=[(-.035,.49),(.031,.505),(.086,.545),(.084,.590),(.006,.630),(-.016,.653),(.006,.677),(.084,.719),(.086,.763),(.031,.80),(-.035,.815)]
    if LOD==2:
        profile=profile[::2]
    thick=.009 if name=='grc' else .006
    shape=profile+[(x-thick,y) for x,y in reversed(profile)]
    z0,z1=-2,2
    if name=='w_end':
        z0=0
    if name=='w_transition':
        z1=3
    if name=='wood_steel':
        block('Lisse bois arrondie',.035,.66,0,.18,.23,4,'bois')
    else:
        extrusion('Tôle profil W',shape,z0,z1,'galva')
        if name=='w_double':
            extrusion('Tôle profil W opposée',[(-x-.25,y) for x,y in reversed(shape)],z0,z1,'galva')
        if name=='w_end':
            extrusion('Tête recourbée',[(-.23,.54),(.085,.54),(.12,.62),(.10,.754),(-.23,.754)],-.13,.025,'galva')
    post_depth=.38 if name in ('gs2','grc') else .18
    for z in (-1,1) if name!='w_end' else (.35,1.43):
        block('Poteau de retenue',-.18,.34,z,.12,.68,.105,'galva' if name!='wood_steel' else 'bois')
        if LOD<2:
            block('Entretoise',-.095,.652,z,post_depth,.093,.15,'galva')
        if LOD==0:
            for y in (.563,.737):
                tube('Tête de boulon',(.07,y,z),(.103,y,z),.012,'inox',6)
    if LOD==0 and name!='w_end':
        extrusion('Recouvrement du joint',[(x+.009,y) for x,y in shape],1.83,1.94,'galva')


def concrete(name):
    double=name=='concrete_dba'
    cross=[(-.325,0),(.325,0),(.325,.065),(.213,.28),(.113,.82),(.065,.86),(-.115,.86)]
    if double:
        cross=cross[:-1]+[(-.065,.86),(-.113,.82),(-.213,.28),(-.325,.065)]
    else:
        cross.extend([(-.145,.82),(-.186,.035)])
    extrusion('Profil en béton',cross,-1.99,1.99,'beton')
    if name=='concrete_link':
        block('Rail de connexion',0,.662,2.12,.11,.115,.32,'galva')
    if LOD==0:
        for z in (-1.97,1.97):
            block('Bride de jonction',.138,.55,z,.035,.14,.15,'galva')


def gantry(name):
    w=12.6 if name not in ('sign_cantilever','toll_gantry') else 6.4
    h=5.72 if name!='toll_gantry' else 5.5
    legs=(-w*.5,w*.5) if name!='sign_cantilever' else (-w*.5,)
    for x in legs:
        block('Massif',x,.19,0,.83,.38,.9,'beton')
        block('Mât',x,h/2,0,.24,h,.25,'galva')
        if LOD<2:
            block('Platine',x,.385,0,.43,.07,.43,'inox')
    for y in (h,h+.64):
        block('Membrure de portique',0,y,0,w+.22,.13,.16,'galva')
    for i in range(1 if LOD==2 else round(w)):
        n=1 if LOD==2 else round(w)
        a=-w*.5+w*i/n;b=-w*.5+w*(i+1)/n
        tube('Diagonale', (a,h,0),(b,h+.64,0),.054,'galva',6)
        if LOD==0:
            tube('Contreventement',(a,h+.64,0),(b,h,0),.022,'galva',5)
    if name!='toll_gantry':
        y=h+.31
        face('Panneau',rect(0,y,3.65,1.16),rect(0,y,3.56,1.07),'noir' if name=='vms' else 'bleu')
        if name=='vms' and LOD==0:
            for i in range(14):
                for j in range(4):
                    tube('Cellule LED',(-1.46+i*.21,y-.2+j*.15,.025),(-1.46+i*.21,y-.2+j*.15,.029),.024,'noir',6)


def marker(name):
    if name=='cone':
        block('Semelle',0,.022,0,.37,.044,.37,'noir')
        column('Cône moulé',0,0,[(.04,.16),(.12,.136),(.46,.049),(.51,.036)],'orange')
        column('Manchon rétroréfléchissant',0,0,[(.24,.105),(.33,.082)],'blanc')
    elif name in ('j11','j12','j14a','j14b','bollard'):
        y=.72 if name in ('j11','j12','bollard') else 1.05
        rad=.084 if y<1 else .21
        bg='blanc' if name in ('j11','bollard') else 'vert' if name.startswith('j14') else 'bleu'
        column('Corps arrondi',0,0,[(0,rad*1.09),(.06,rad),(.92*y,rad),(y,rad*.83)],bg)
        if name!='bollard':
            column('Bande haute',0,0,[(y*.65,rad+.005),(y*.77,rad+.005)],'blanc')
            if name.startswith('j14'):
                extrusion('Chevron', [(-rad*.75,y*.49),(0,y*.34),(rad*.75,y*.49),(rad*.75,y*.58),(0,y*.44),(-rad*.75,y*.58)],rad,rad+.005,'blanc')
        else:
            column('Anneau',0,0,[(.55,rad+.008),(.59,rad+.008)],'aluminium')
    elif name in ('j4','j5','reflector','km_marker'):
        h={'j4':.44,'j5':.64,'reflector':.13,'km_marker':.59}[name]
        width={'j4':1.30,'j5':.47,'reflector':.092,'km_marker':.42}[name]
        post(0,1.25 if name=='j4' else .86,-.05)
        y=.91 if name=='j4' else .67
        face(name,rect(0,y,width,h),rect(0,y,width*.94,h*.89),'bleu' if name=='j4' else 'blanc')
        if name in ('j4','j5'):
            for x in ([-.4,0,.4] if name=='j4' else [0]):
                extrusion('Chevron',[(x-.12,y+.15),(x+.03,y),(x-.12,y-.15),(x+.005,y-.15),(x+.155,y),(x+.005,y+.15)],.024,.031,'blanc' if name=='j4' else 'bleu')
        if name=='km_marker':
            extrusion('Cartouche',rect(0,y+.18,.36,.13),.024,.029,'rouge')
    else:
        for i in range(4):
            z=i*.56
            block('Cassette absorbeur',0,.41,z,.63+i*.06,.77,.51,'jaune' if i in (0,2) else 'galva')
        for x in (-.34,.34):
            block('Glissière latérale',x,.38,.81,.09,.16,2.31,'galva')
        extrusion('Marquage frontal',[(-.32,.22),(.30,.55),(.30,.69),(-.32,.35)],-.265,-.257,'noir')


def infrastructure(name):
    if name in ('fence','urban_rail','bridge_parapet','roadwork_barrier'):
        h=1.9 if name=='fence' else 1.08
        for x in (-1.25,1.25):
            block('Montant',x,h*.51,0,.072,h*1.02,.070,'galva')
            if LOD<2:
                block('Platine',x,.028,0,.15,.056,.17,'aluminium')
        for y in (.14,h):
            block('Lisse',0,y,0,2.51,.067,.060,'rouge' if name=='roadwork_barrier' else 'galva')
        for i in range(7 if LOD==0 else 3):
            x=-1+i*(2/(6 if LOD==0 else 2))
            tube('Barreau',(x,.13,0),(x,h,0),.012 if name=='fence' else .021,'galva',5)
            if name=='fence' and LOD==0:
                tube('Fil oblique',(x,.15,.018),(min(x+.34,1.25),h,.018),.008,'galva',4)
    elif name.startswith('screen_'):
        h=2.6
        slot={'screen_concrete':'beton','screen_wood':'bois','screen_glass':'verre'}[name]
        for x in (-1.48,1.48):
            block('Poteau écran',x,1.47,0,.16,2.94,.17,'galva')
        block('Longrine',0,.19,0,3,.38,.31,'beton')
        rows=5 if name=='screen_wood' and LOD<2 else 2
        for i in range(rows):
            block('Panneau acoustique',0,.39+(i+.5)*h/rows,0,2.88,h/rows-.027,.09,slot)
    elif name in ('lamp','camera'):
        h=7.6 if name=='lamp' else 4.6
        foundation(0)
        column('Mât conique',0,0,[(0,.127),(.23,.119),(h,.044)],'galva')
        tube('Crosse',(0,h-.25,0),(.45,h+.04,0),.044,'aluminium')
        tube('Bras',(.45,h+.04,0),(1.22,h+.045,0),.035,'aluminium')
        if name=='lamp':
            block('Capot lampe',1.26,h+.02,0,.67,.105,.29,'aluminium')
            block('Diffuseur',1.24,h-.04,0,.54,.035,.19,'blanc')
        else:
            block('Caméra',1.13,h-.13,0,.34,.25,.24,'blanc')
            tube('Objectif',(1.13,h-.13,.112),(1.13,h-.13,.145),.077,'verre')
    elif name in ('traffic_light','toll_light'):
        y=2.31 if name=='traffic_light' else 1.75
        post(0,y+.42,-.06)
        block('Boîtier feu',0,y,0,.29,.76,.18,'noir')
        lamps=('rouge','orange','vert') if name=='traffic_light' else ('rouge','vert')
        for i,colour in enumerate(lamps):
            at=y+.24-.235*i
            tube('Verre de feu',(0,at,.08),(0,at,.117),.086,colour)
            if LOD<2:
                block('Visière',0,at+.089,.145,.22,.024,.22,'noir')
    elif name=='call_box':
        foundation(0)
        post(0,.83,-.04)
        block('Borne orange',0,1.11,0,.38,.59,.23,'orange')
        block('Couvercle de téléphone',0,1.13,.128,.225,.35,.038,'noir')
        block('Plaque',0,1.398,.128,.26,.107,.04,'blanc')
        label('SOS',0,1.397,.153,.085,'noir')
    elif name in ('drain','bridge_joint','crosswalk','kerb','island','toll_island'):
        if name=='crosswalk':
            block('Chaussée',0,.021,0,6.2,.042,3.9,'asphalte')
            for i in range(7):
                block('Bande',-2.7+i*.9,.043,0,.55,.006,3.6,'blanc')
        elif name in ('kerb','island','toll_island'):
            width=.19 if name=='kerb' else 1.22
            extrusion('Bordure chanfreinée',[(-width/2,0),(width/2,0),(width/2,.10),(width/2-.047,.165),(-width/2,.165)],-1.60,1.60,'beton')
            if name!='kerb':
                column('Nez arrondi',0,-1.60,[(0,width/2),(.165,width/2)],'beton')
        else:
            w=.42 if name=='drain' else 6.2
            block('Cadre',0,.034,0,w,.068,.33,'inox')
            for i in range(14 if LOD==0 else 6):
                steps=13 if LOD==0 else 5
                block('Barrette',w*(i/steps-.5)*.91,.071,0,w/(steps*2.15),.025,.28,'galva')
    elif name in ('toll_booth','toll_canopy','toll_barrier'):
        if name=='toll_booth':
            block('Plateforme',0,.135,0,1.65,.27,2.8,'beton')
            for x in (-.61,.61):
                block('Soubassement',x,.64,0,.10,.72,2.38,'aluminium')
                block('Vitrage',x,1.52,0,.075,1.08,2.33,'verre')
            for z in (-1.16,1.16):
                block('Paroi de cabine',0,1.18,z,1.19,1.8,.11,'aluminium')
            block('Couverture',0,2.16,0,1.56,.25,2.70,'aluminium')
        elif name=='toll_canopy':
            for x in (-4.5,4.5):
                for z in (-2.75,2.75):
                    block('Pile auvent',x,2.8,z,.28,5.6,.30,'galva')
            extrusion('Auvent en pente',[(-5.5,5.6),(5.5,5.6),(5.5,5.86),(-5.5,6.20)],-3.7,3.7,'aluminium')
            if LOD<2:
                for x in (-3,0,3):block('Rail d’éclairage',x,5.56,0,.10,.055,5.7,'blanc')
        else:
            block('Armoire motorisée',-1.78,.48,0,.38,.96,.45,'orange')
            block('Lisse levante',0,.89,0,3.2,.11,.075,'blanc')
            for x in (-1.27,-.49,.31,1.11):
                block('Bande rouge',x,.89,.045,.25,.11,.020,'rouge')
    elif name=='picnic':
        block('Plateau',0,.77,0,1.87,.09,.78,'bois')
        for z in (-.64,.64):
            block('Assise',0,.50,z,1.87,.079,.28,'bois')
            for x in (-.68,.68):tube('Pied',(x,.05,z),(x,.72,z*.45),.064,'bois',6)
    elif name=='bin':
        column('Corbeille',0,0,[(.03,.19),(.11,.20),(.76,.217),(.81,.198)],'galva')
        column('Couvercle',0,0,[(.79,.23),(.84,.237),(.89,.168)],'noir')


def main():
    global ROOT,LOD
    out=Path(sys.argv[sys.argv.index('--')+1]).resolve()
    out.mkdir(parents=True,exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    MAT.update({name:material(name,*values) for name,values in PALETTE.items()})
    families={
        directional:'d20 d21 d30 d40 d60 sign_twin service_board town_in town_out',
        regulatory:'stop yield no_entry priority bend_left bend_right roundabout motorway motorway_end shield_a shield_n shield_d shield_e exit work_warning zone_30 zone_end_30 restrictions_end speed_20 speed_30 speed_40 speed_50 speed_70 speed_80 speed_90 speed_110 speed_130 end_speed_20 end_speed_30 end_speed_40 end_speed_50 end_speed_70 end_speed_80 end_speed_90 end_speed_110 end_speed_130',
        gantry:'sign_gantry sign_cantilever toll_gantry vms',
        steel_rail:'gs4 gs2 grc w_double w_end w_transition wood_steel',
        concrete:'concrete_gba concrete_dba concrete_link',
        marker:'cone j4 j5 j11 j12 j14a j14b reflector km_marker crash_cushion bollard',
        infrastructure:'fence urban_rail bridge_parapet roadwork_barrier screen_concrete screen_wood screen_glass lamp camera traffic_light toll_light call_box drain bridge_joint crosswalk kerb island toll_island toll_booth toll_barrier toll_canopy picnic bin',
    }
    variants={}
    for factory,names in families.items():
        for name in names.split():
            variants[name]=[]
            for LOD in range(3):
                node=f'{name}__lod{LOD}'
                ROOT=bpy.data.objects.new(node,None);bpy.context.collection.objects.link(ROOT)
                COUNTS[node]=0
                factory(name)
                variants[name].append(node)
    bpy.ops.wm.save_as_mainfile(filepath=str(out/'roadkit.blend'),compress=True)
    bpy.ops.export_scene.gltf(filepath=str(out/'roadkit.glb'),export_format='GLB',export_apply=True,
        export_yup=True,export_texcoords=True,export_normals=True,export_materials='EXPORT',export_cameras=False,export_lights=False)
    manifest={'unit':'m','up':'+Y','forward':'+Z','variants':variants,'triangleEstimate':COUNTS}
    (out/'catalog.json').write_text(json.dumps(manifest,separators=(',',':')),encoding='utf-8')
    print(f'{len(variants)} familles, {len(COUNTS)} variantes de détail',flush=True)


if __name__=='__main__':
    main()
