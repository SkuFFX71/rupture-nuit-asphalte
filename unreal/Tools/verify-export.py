import json, pathlib, sys
from PIL import Image
root=pathlib.Path(sys.argv[1]);m=json.loads((root/'manifest.json').read_text())
assert m['assets'] and m['tiles'] and all(t['buildings']>=0 and t['roadSegments']>=0 for t in m['tiles'])
assert set(t['key'] for t in m['tiles'])==set(a['tile'] for a in m['assets'] if a['kind']=='terrain')
# Not mirrored: glTF is right-handed with Y up, so with X east the north must be -Z.
assert 'Z south' in m['axes'],'Export axes must be X east, Y up, Z south (Z north mirrors the map)'
import struct
def check_winding(a):
    f=root/a['file'];g=json.loads(f.read_text());raw=(f.parent/g['buffers'][0]['uri']).read_bytes()
    up=total=0
    for p in g['meshes'][0]['primitives']:
        acc=g['accessors'][p['attributes']['POSITION']];view=g['bufferViews'][acc['bufferView']]
        pts=struct.unpack_from(f"<{acc['count']*3}f",raw,view['byteOffset'])
        for t in range(0,len(pts),9):
            ax,ay,az,bx,by,bz,cx,cy,cz=pts[t:t+9]
            ny=(bz-az)*(cx-ax)-(bx-ax)*(cz-az)
            if abs(ny)>1e-6:total+=1;up+=ny>0
    return up,total
for a in m['assets']:
    if a['kind']=='terrain':
        up,total=check_winding(a);assert total and up/total>.99,('Terrain faces must wind upward after the axis conversion',a['file'],up,total)
for a in m['assets']:
    f=root/a['file'];g=json.loads(f.read_text());raw=(f.parent/g['buffers'][0]['uri']).read_bytes()
    assert len(raw)==g['buffers'][0]['byteLength']
    for v in g['bufferViews']:assert v['byteOffset']%4==0 and v['byteOffset']+v['byteLength']<=len(raw)
    for p in g['meshes'][0]['primitives']:
        attrs=p['attributes'];pos=g['accessors'][attrs['POSITION']];idx=g['accessors'][p['indices']]
        assert pos['count']==idx['count'] and pos['count']%3==0 and idx['max'][0]<pos['count']
        assert all(g['accessors'][attrs[k]]['count']==pos['count'] for k in ('NORMAL','TEXCOORD_0'))
    for i in g['images']:assert (f.parent/i['uri']).is_file()
if m['resolution']!='1K':
    minimum=int(m['resolution'][0])*1024
    for k,v in json.loads((root/'materials.json').read_text()).items():
        if k.startswith('pbr_') or k in ('asphalt','gravel','grass'):
            for channel in ('color','normal','rough'):
                with Image.open(root/v[channel]) as im:assert min(im.size)>=minimum,(k,channel,im.size)
print(json.dumps({'tiles':m['tiles'],'meshes':len(m['assets']),'triangles':sum(a['triangles'] for a in m['assets']),'resolution':m['resolution'],'verified':True},ensure_ascii=False))
