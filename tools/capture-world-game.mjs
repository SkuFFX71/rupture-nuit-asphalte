import fs from 'node:fs';
import {chromium} from 'playwright';
const out='world-game-captures';fs.mkdirSync(out,{recursive:true});
const browser=await chromium.launch({headless:true,args:['--use-angle=swiftshader','--enable-unsafe-swiftshader']});
const page=await browser.newPage({viewport:{width:1280,height:800},deviceScaleFactor:1});
const errors=[];page.on('pageerror',e=>errors.push(e.message));page.on('console',m=>{if(m.type()==='error')console.log(m.text().slice(0,200));if(/WebGLProgram|GL_INVALID|INVALID_VALUE/.test(m.text()))errors.push(m.text().slice(0,1000))});
try {
 await page.addInitScript(()=>localStorage.setItem('rupture-bfc-career-v1',JSON.stringify({version:1,cash:1000,selected:'bmw-116i',cars:['bmw-116i'],results:{ouverture:{place:1,time:66,purse:1100}},parts:{},paints:{},properties:{}})));
 await page.goto('http://127.0.0.1:8768/bfc/?worldengine=1&v=2.0&quality=high&createur=1',{timeout:90000,waitUntil:'domcontentloaded'});
 await page.locator('#play').click({timeout:90000});
 await page.waitForFunction(()=>status==='racing'&&Boolean(detailedVehicle),{},{timeout:120000});
 await page.locator('#world-atlas').click({timeout:30000});
 const sites=[
 {file:'01-carrefour-contact.png',weather:'clear',name:'Carrefour Contact',x:3582,z:-39740,tx:3550,tz:-39770,tile:'0_-5',alt:5,back:22},
 {file:'02-centre-village.png',name:'Centre de L’Abergement-Sainte-Colombe',x:3277,z:-40012,tx:3265,tz:-39982,tile:'0_-6',alt:7,back:25},
 {file:'03-super-u.png',weather:'overcast',name:'Super U Saint-Germain-du-Bois',x:21234,z:-39215,tx:21234,tz:-39239,tile:'2_-5',alt:6,back:34,facade:[[21200.5,-39237.25],[21267.75,-39241.75]],buildingId:'127654144512'}
 ];
 for(const s of sites){
  await page.evaluate(async s=>{status='racing';await jumpBfc({x:s.x,z:s.z,name:s.name});placeOnTerrain({x:s.x,z:s.z},Math.atan2(s.tx-s.x,s.tz-s.z))},s);
  await page.waitForFunction(k=>status==='racing'&&bfcRegion.tiles.has(k),s.tile,{timeout:120000});
  await page.evaluate(()=>{status='roadkit-capture';bfcRegion.update(player.x,player.z,true)});
  await page.waitForTimeout(3000);
  await page.waitForFunction(()=>bfcRegion.buildingMaterial?.userData?.worldPbr?.ready?.value===1&&bfcRegion.buildingMaterial.userData.worldPbr.layout.value.x===4,{},{timeout:20000});
  const capture=await page.evaluate(async s=>{
   let dx=s.tx-s.x,dz=s.tz-s.z,l=Math.hypot(dx,dz)||1,ex=s.x-dx/l*s.back,ez=s.z-dz/l*s.back;
   if(s.facade){const [a,b]=s.facade,building=bfcRegion.tiles.get(s.tile)?.buildings?.find(v=>v.id===s.buildingId);if(building){const cx=(a[0]+b[0])/2,cz=(a[1]+b[1])/2,length=Math.hypot(b[0]-a[0],b[1]-a[1]);let nx=-(b[1]-a[1])/length,nz=(b[0]-a[0])/length;if(nx*(cx-building.x)+nz*(cz-building.z)<0){nx=-nx;nz=-nz}ex=cx+nx*55;ez=cz+nz*55;s.tx=cx;s.tz=cz;}}
   const ground=bfcHeight(s.x,s.z);camera.position.set(ex,Math.max(ground,bfcHeight(ex,ez))+s.alt,ez);camera.lookAt(s.tx,bfcHeight(s.tx,s.tz)+2.5,s.tz);
   const sky=worldState.sky;if(sky)sky.position.copy(camera.position);
   const old=car.root.visible;car.root.visible=true;
   if(bfcRegion.quality?.level!=='high')throw Error('Quality preset missing');
   const atmosphere=bfcRegion.atmosphere;if(!atmosphere?.mesh.visible)throw Error('New atmosphere missing');
   atmosphere.setPreset(s.weather||'cloudy');
   const probe=bfcRegion.reflections;if(!probe?.enabled)throw Error('Reflection module missing from actual game');
   if(!probe.update(renderer,car.root,bfcRegion.buildingRevision,{force:true}))throw Error('No reflected vehicle material in actual game');
   for(let i=0;i<5;i++){await new Promise(r=>requestAnimationFrame(r));renderer.render(bfcScene,camera)}
   const highTriangles=renderer.info.render.triangles;
   bfcRegion.quality.setMode('low');bfcRegion.update(player.x,player.z,true);renderer.render(bfcScene,camera);const lowTriangles=renderer.info.render.triangles;
   bfcRegion.quality.setMode('high');bfcRegion.update(player.x,player.z,true);renderer.render(bfcScene,camera);
   if(!Number.isFinite(lowTriangles)||lowTriangles>highTriangles*1.1)throw Error('Unexpected low quality rendering budget');
   const tile=bfcRegion.tiles.get(s.tile),shot=renderer.domElement.toDataURL('image/png').split(',')[1],count=tile?.buildings?.length||0,generated=tile?.buildings?.filter(b=>b.worldGeneratedRoof).length||0;
   car.root.visible=old;return {shot,count,generated,calls:renderer.info.render.calls,triangles:renderer.info.render.triangles,glError:renderer.getContext().getError(),environment:!!bfcScene.environment,reflectionMaterials:probe.previous.size,reflectionCaptures:probe.captures,weather:atmosphere.preset,atmosphereFrames:atmosphere.frames,quality:bfcRegion.quality.level,highTriangles,lowTriangles,details:Object.fromEntries(Object.entries(bfcRegion.buildingView.batches).map(([k,v])=>[k,v.count]))};
  },s);
  if(!capture.shot||!capture.count||!capture.calls)throw Error('Empty game capture '+s.name);if(capture.glError!==0)throw Error('WebGL '+capture.glError+' at '+s.name);
  fs.writeFileSync(out+'/'+s.file,Buffer.from(capture.shot,'base64'));
  console.log(s.name,JSON.stringify({count:capture.count,generated:capture.generated,calls:capture.calls,triangles:capture.triangles,glError:capture.glError,environment:capture.environment,reflectionMaterials:capture.reflectionMaterials,reflectionCaptures:capture.reflectionCaptures,weather:capture.weather,atmosphereFrames:capture.atmosphereFrames,quality:capture.quality,highTriangles:capture.highTriangles,lowTriangles:capture.lowTriangles,details:capture.details}));
 }
 fs.writeFileSync(out+'/report.json',JSON.stringify({source:'Actual Rupture game WebGL canvas, worldengine=1, v2.0',errors},null,2));if(errors.length)throw Error(errors.join('\n'));
} catch(e){await page.screenshot({path:out+'/diagnostic.png'}).catch(()=>{});throw e} finally{await browser.close()}
