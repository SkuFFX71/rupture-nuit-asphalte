"""Reproduce the A6 pilot comparison and check game integrations in Chromium."""
from pathlib import Path
import argparse
import base64
import gzip
import json
import math
import struct

from playwright.sync_api import sync_playwright

parser=argparse.ArgumentParser()
parser.add_argument('--before',default='http://127.0.0.1:8774/')
parser.add_argument('--after',default='http://127.0.0.1:8775/')
parser.add_argument('--output',type=Path,required=True)
parser.add_argument('--checks-only',action='store_true')
args=parser.parse_args()
data=Path(__file__).resolve().parents[2]/'bfc'/'data'
tile='-2_-5'
sector=json.loads(gzip.decompress((data/'roadkit'/f'{tile}.json.gz').read_bytes()))
ox,oz=-16000,-40000
raw=gzip.decompress((data/'tiles'/f'{tile}.bin.gz').read_bytes())
rows=list(struct.iter_unpack('<4H4B',raw[8+2*129**2:]))
def approach(sector,rows,origin,ref,sign):
    tx,tz=sign[0]-35*math.sin(sign[2]),sign[1]-35*math.cos(sign[2])

    def nearest(lane):
        i,_,_,flow,*_=lane
        a,b,c,d,*_=rows[i]
        x,z=(a+c)/8,(b+d)/8
        yaw=math.atan2((c-a)*flow,(d-b)*flow)
        return math.hypot(x-tx,z-tz)+(1-math.cos(yaw-sign[2]))*100, x+origin[0],z+origin[1],yaw

    return min(nearest(lane) for lane in sector['lanes'] if lane[6]==ref and not lane[7])[1:]


x,z,yaw=approach(sector,rows,(ox,oz),'A6',sector['signs'][0])
junction_tile='3_0'
junction=json.loads(gzip.decompress((data/'roadkit'/f'{junction_tile}.json.gz').read_bytes()))
junction_raw=gzip.decompress((data/'tiles'/f'{junction_tile}.bin.gz').read_bytes())
junction_rows=list(struct.iter_unpack('<4H4B',junction_raw[8+2*129**2:]))
junction_sign=next(sign for sign in junction['signs'] if sign[5]=='A39')
junction_pose=approach(junction,junction_rows,(24000,0),'A39',junction_sign)
args.output.mkdir(parents=True,exist_ok=True)

CAPTURE='''async ([x,z,yaw,night,cockpit])=>{
  const scene=bfcScene;
  const lookX=Math.sin(yaw),lookZ=Math.cos(yaw),rightX=Math.cos(yaw),rightZ=-Math.sin(yaw);
  const ground=bfcHeight(x,z);
  if(cockpit){camera.position.set(x+lookX*.8,ground+1.62,z+lookZ*.8);}
  else{camera.position.set(x-lookX*8+rightX*2.3,ground+3.3,z-lookZ*8+rightZ*2.3);}
  camera.lookAt(x+lookX*110,ground+1.2,z+lookZ*110);
  const old=scene.background,lights=scene.children.filter(node=>node.isLight).map(node=>[node,node.intensity]);
  let beam;
  if(night){
    scene.background=new THREE.Color(0x111b28);
    lights.forEach(([node,level])=>node.intensity=level*.19);
    beam=new THREE.SpotLight(0xe4edff,2600,200,.38,.50,1.45);
    beam.position.set(x,ground+1.05,z);
    beam.target.position.set(x+lookX*100,ground+.35,z+lookZ*100);
    scene.add(beam,beam.target);
  }
  const sky=worldState.sky,hidden=sky.visible;
  if(night)sky.visible=false;
  else sky.position.copy(camera.position);
  const carVisible=car.root.visible;
  car.root.visible=!cockpit;
  const times=[],frames=[];
  let calls=0, triangles=0;
  for(let n=0;n<8;n++){
    const frame=await new Promise(resolve=>requestAnimationFrame(resolve));
    frames.push(frame);
    const start=performance.now();renderer.render(scene,camera);
    times.push(performance.now()-start);
    calls=renderer.info.render.calls;triangles=renderer.info.render.triangles;
  }
  const shot=renderer.domElement.toDataURL('image/png').split(',')[1];
  if(beam){beam.removeFromParent();beam.target.removeFromParent();beam.dispose();}
  scene.background=old;lights.forEach(([node,level])=>node.intensity=level);sky.visible=hidden;car.root.visible=carVisible;
  times.sort((a,b)=>a-b);
  const frameTimes=frames.slice(1).map((frame,i)=>frame-frames[i]).sort((a,b)=>a-b);
  return {shot,calls,triangles,cpuMs:+times[4].toFixed(1),softwareFps:+(1000/frameTimes[3]).toFixed(1)};
}'''

GALLERY='''async([index,ids])=>{
  const scene=new THREE.Scene();scene.background=new THREE.Color(0x242b30);
  scene.add(new THREE.HemisphereLight(0xf4f0e7,0x7e92a5,2.2));
  const sun=new THREE.DirectionalLight(0xffebcc,2.1);sun.position.set(-8,13,15);scene.add(sun);
  const columns=7,rows=Math.ceil(ids.length/columns);
  const angle=new THREE.Euler(.53,-.56,0,'XYZ');
  for(const [i,id] of ids.entries()){
    const panel=new THREE.Group();panel.position.set((i%columns+.5)*3,-(Math.floor(i/columns)+.5)*2.65,0);scene.add(panel);
    const copy=bfcRegion.roadKitView.raw.getObjectByName(id+'__lod0').clone(true);
    const section=new THREE.Group();section.add(copy);section.rotation.copy(angle);section.updateMatrixWorld(true);
    const box=new THREE.Box3().setFromObject(section),size=box.getSize(new THREE.Vector3()),center=box.getCenter(new THREE.Vector3());
    const scale=1.88/Math.max(.02,size.x,size.y);section.scale.setScalar(scale);section.position.set(-center.x*scale,.15-center.y*scale,0);
    panel.add(section);
    const canvas=document.createElement('canvas');canvas.width=512;canvas.height=64;
    const ctx=canvas.getContext('2d');ctx.fillStyle='#dce5ec';ctx.font='bold 36px system-ui';ctx.textAlign='center';ctx.fillText(id.replaceAll('_',' '),256,48);
    const tex=new THREE.CanvasTexture(canvas);tex.colorSpace=THREE.SRGBColorSpace;
    const label=new THREE.Mesh(new THREE.PlaneGeometry(2.72,.34),new THREE.MeshBasicMaterial({map:tex,transparent:true}));
    label.position.set(0,-1.031,2.3);panel.add(label);
  }
  const width=columns*3,height=rows*2.65;
  const view=new THREE.OrthographicCamera(0,width,height,0,.1,200);
  view.position.set(0,-height,100);
  renderer.render(scene,view);
  return renderer.domElement.toDataURL('image/png').split(',')[1];
}'''

VERIFY='''async([x,z,yaw])=>{
  const {sweeps}=await import('./roadkit-rails.js');
  const route=bfcRegion;
  const tile=route.tiles.get('-2_-5');
  const lanes=tile.meshes.find(m=>m.geometry.getAttribute('roadLayout'));
  const installed=!!route.roadKitView.raw;
  const mesh=tile.meshes.find(m=>m.name==='Glissière profil W');
  const realistic=mesh?.geometry.attributes.position.count||0;
  let intrusions=0;
  for(const [a,b,c,d] of tile.roadKit.rails){
    const road=route.nearest(tile.originX+(a+c)*.5,tile.originZ+(b+d)*.5,20,true);
    if(road.gap<.35)intrusions++;
  }
  const S=sweeps(THREE,[[0,0,0,8,0],[0,8,1.5,16,0],[12,0,12,8,1]],(a,b)=>b*.03,1);
  const rapier=detailedRapier;
  const world=new rapier.World({x:0,y:0,z:0});
  const box=rapier.ColliderDesc.cuboid;
  for(const [x,y,z,w,h,d,,yaw,pitch] of S.blocks){
    const q=new THREE.Quaternion().setFromEuler(new THREE.Euler(pitch,yaw,0,'YXZ'));
    world.createCollider(box(w*.5,h*.5,d*.5).setTranslation(x,y,z).setRotation(q));
  }
  world.step();
  const solid=(end,y)=>{
    const hit=world.castRay(new rapier.Ray({x:end-3,y,z:3},{x:1,y:0,z:0}),4,true);
    return !!hit;
  };
  const metal=solid(0,.68),concrete=solid(12,.42);world.free();
  for(const m of S.meshes){m.geometry.dispose();m.material.dispose();}
  status='racing';
  const off=[19,24,-25,-36,33,44,-46].map(distance=>({x:x+Math.cos(yaw)*distance,z:z-Math.sin(yaw)*distance}))
    .find(point=>(route.nearest(point.x,point.z,50,true)?.gap??0)>2);
  if(!off)throw new Error('A6: no recovery test position outside the carriageway');
  placeOnTerrain(off,yaw);
  const keysBefore=route.nearest(player.x,player.z,40,true).gap;
  press('KeyR');
  const keyboard=route.nearest(player.x,player.z,40,true).gap<0;
  placeOnTerrain(off,yaw);
  const buttons=Array.from({length:17},()=>({pressed:false,value:0}));
  const pad={connected:true,index:0,id:'RoadKit regression pad',mapping:'standard',axes:[0,0,0,0],buttons};
  Object.defineProperty(navigator,'getGamepads',{configurable:true,value:()=>[pad]});
  pollGamepad();
  buttons[3]={pressed:true,value:1};
  pollGamepad();
  const controller=route.nearest(player.x,player.z,40,true).gap<0;
  buttons[3]={pressed:false,value:0};
  pollGamepad();
  buttons[15]={pressed:true,value:1};
  pollGamepad();
  const exit=!!bfcWalker;
  buttons[15]={pressed:false,value:0};
  pollGamepad();
  buttons[15]={pressed:true,value:1};
  pollGamepad();
  const enter=!bfcWalker;
  return {lanes:tile.roadKit.lanes,installed,realistic,geometry:!!lanes,intrusions,metal,concrete,keyboard,controller,keysBefore,exit,enter};
}'''


def write_image(name,body):
    (args.output/f'{name}.png').write_bytes(base64.b64decode(body))


def start(browser,url,pose,tile_id,name):
    page=browser.new_page(viewport={'width':1150,'height':740})
    page.add_init_script("""localStorage.setItem('rupture-bfc-career-v1',JSON.stringify({version:1,cash:1000,selected:'bmw-116i',cars:['bmw-116i'],results:{ouverture:{place:1,time:66,purse:1100}},parts:{},paints:{},properties:{}}))""")
    page.goto(url,timeout=90000)
    page.locator('#play').click()
    page.wait_for_function("status==='racing'&&Boolean(detailedVehicle)",timeout=90000)
    page.locator('#world-atlas').click()
    page.evaluate('async ([x,z,yaw,name])=>{await jumpBfc({x,z,name});placeOnTerrain({x,z},yaw);}',[*pose,name])
    page.wait_for_function("(id)=>status==='racing'&&bfcRegion.tiles.has(id)",arg=tile_id,timeout=90000)
    page.evaluate("status='roadkit-capture';bfcRegion.update(player.x,player.z,true)")
    return page


with sync_playwright() as pw:
    with pw.chromium.launch(executable_path=r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe',
                            args=['--use-angle=swiftshader','--enable-unsafe-swiftshader']) as browser:
        report={}
        for name,url in (('avant',args.before),('apres',args.after)):
            if name=='avant' and args.checks_only:
                continue
            page=start(browser,url,(x,z,yaw),tile,'A6 — Chalon')
            errors=[]
            page.on('pageerror',lambda error:errors.append(str(error)))
            page.on('console',lambda msg:errors.append(msg.text) if msg.type=='error' and 'THREE' in msg.text else None)
            if name=='apres':
                page.wait_for_function('bfcRegion.roadKitView?.raw&&bfcRegion.tiles.get("-2_-5")?.roadKit?.lanes',timeout=90000)
            for illumination,night in (('jour',False),('nuit',True)):
                for camera,cockpit in (('exterieur',False),('cockpit',True)):
                    if args.checks_only:
                        continue
                    result=page.evaluate(CAPTURE,[x,z,yaw,night,cockpit]);key=f'a6-{name}-{illumination}-{camera}'
                    write_image(key,result.pop('shot'));report[key]=result
            if name=='apres':
                models=json.loads((data.parent/'roadkit/catalog.json').read_text(encoding='utf8'))['variants']
                model_ids=list(models)
                for start_index in range(0,len(model_ids),28):
                    if args.checks_only:
                        continue
                    image=page.evaluate(GALLERY,[start_index,model_ids[start_index:start_index+28]])
                    write_image(f'catalogue-{start_index//28+1}',image)
                state=page.evaluate(VERIFY,[x,z,yaw]);report['integration']=state;print(state,flush=True)
                assert state['lanes']>100 and state['geometry'] and state['installed'] and state['realistic']>100,state
                assert state['intrusions']==0 and state['keysBefore']>2 and all(state[k] for k in ('metal','concrete','keyboard','controller','exit','enter')),state
            assert not errors,errors
            page.close()
            print(name,{k:v for k,v in report.items() if name in k},flush=True)
        page=start(browser,args.after,junction_pose,junction_tile,'A36 / A39 — Dole')
        page.wait_for_function('bfcRegion.roadKitView?.raw&&bfcRegion.tiles.get("3_0")?.roadKit?.lanes',timeout=90000)
        sign_labels=page.evaluate("bfcRegion.tiles.get('3_0').roadKit.signs.map(row=>[row[5],row[6]])")
        assert {'A36','A39'}<={ref for ref,_ in sign_labels},sign_labels
        report['a36-a39-destinations']=sign_labels
        for camera,cockpit in (('exterieur',False),('cockpit',True)):
            result=page.evaluate(CAPTURE,[*junction_pose,False,cockpit]);key=f'a36-a39-jour-{camera}'
            write_image(key,result.pop('shot'));report[key]=result
        page.close()
        (args.output/'mesures.json').write_text(json.dumps(report,indent=2),encoding='utf8')
