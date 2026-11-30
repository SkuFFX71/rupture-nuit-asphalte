import {chromium} from 'playwright';
import assert from 'node:assert/strict';
const browser=await chromium.launch({headless:true,args:['--use-angle=swiftshader','--enable-unsafe-swiftshader']});
try {
 const page=await browser.newPage();const errors=[];page.on('pageerror',e=>errors.push(e.message));page.on('console',m=>{if(m.type()==='error'&&/THREE|shader|WebGLProgram/i.test(m.text()))errors.push(m.text())});
 await page.goto('http://127.0.0.1:8768/bfc/world-engine/road-audit.html');
 await page.waitForFunction(()=>document.getElementById('status').textContent.includes('tuiles routières'));
 const result=await page.evaluate(async()=>{
  const read=async n=>{const r=await fetch('/bfc/data/'+n);if(!r.ok)throw Error(n);return r.json()};
  const [config,bm,rm,tm,sm]=await Promise.all([read('manifest.json'),read('buildings/manifest.json'),read('roofs/manifest.json'),read('traffic/manifest.json'),read('roadside/manifest.json')]);
  const key='0_-5',request={id:1,x:0,z:-5,lod:2,config:{grid:config.grid,scale:config.scale,tileSize:config.tileSize},buildingConfig:{pad:bm.pad,scale:bm.scale,models:bm.models?.[key],worldAuto:true},hasRoofs:Object.hasOwn(rm.tiles,key),hasTraffic:Boolean(tm.tiles[key]),hasRoadside:Boolean(sm.tiles[key])};
  const tile=await new Promise((resolve,reject)=>{const w=new Worker('/bfc/worker.js?v=1.4-world-engine',{type:'module'});const timer=setTimeout(()=>{w.terminate();reject(Error('tile worker timeout'))},90000);w.onmessage=e=>{clearTimeout(timer);w.terminate();if(e.data.error)reject(Error(e.data.error));else resolve(e.data)};w.onerror=e=>{clearTimeout(timer);w.terminate();reject(Error(e.message))};w.postMessage(request)});
  const THREE=await import('/node_modules/three/build/three.module.js');
  const {roadMaterial}=await import('/bfc/region.js?v=1.1');
  const {regionalBuildingMaterial,RegionBuildingDetails}=await import('/bfc/building-details.js?v=1.8');
  const {wallTop}=await import('/bfc/world-architecture.js?v=1.8');
  const {foliageGeometry,foliageMaterial,leafTexture}=await import('/bfc/world-nature.js?v=1.3');
  const {installWorldLighting}=await import('/bfc/world-lighting.js?v=1.3');
  const {WorldReflections,reflectiveMaterials}=await import('/bfc/world-reflections.js?v=1.6');
  const {WorldAtmosphere}=await import('/bfc/world-atmosphere.js?v=1.7');
  const {contactGeometry,WorldContactShadows}=await import('/bfc/world-contact.js?v=1.5');
  const {applyWorldGroundDetail}=await import('/bfc/world-materials.js?v=1.3.1');
  const {buildRoadMesh}=await import('/bfc/mapgen.js?v=1.1');
  const {unpackBuildings,buildingMesh}=await import('/bfc/building-mesh.js?v=1.4');
  const road=buildRoadMesh(new Uint32Array([0,8,64,8,4|(60<<8),0,32,64,32,4|(60<<8)|(1<<16),0,56,64,56,4|(60<<8)|(2<<16)]),()=>0,{grid:4,tileSize:16,scale:4},1);
  function geometry(d){const g=new THREE.BufferGeometry();for(const [key,name,n] of [['positions','position',3],['normals','normal',3],['colors','color',3],['uv','uv',2],['line','roadMark',1],['surface','roadSurface',1],['window','facadeWall',1],['surfaceVariant','worldSurfaceData',2]])if(d[key])g.setAttribute(name,new THREE.BufferAttribute(d[key],n));g.setIndex(new THREE.BufferAttribute(d.indices,1));return g}
  const renderer=new THREE.WebGLRenderer({antialias:false,preserveDrawingBuffer:true});renderer.setSize(256,256);const scene=new THREE.Scene();scene.background=new THREE.Color(0x263039);scene.add(new THREE.HemisphereLight(0xffffff,0x64645b,2.1));const sun=new THREE.DirectionalLight(0xffffff,1.8);sun.position.set(12,30,10);scene.add(sun);const lightState=installWorldLighting(THREE,scene);const legacy=new THREE.Mesh(new THREE.SphereGeometry(1),new THREE.MeshBasicMaterial());scene.add(legacy);const atmosphere=new WorldAtmosphere(THREE,scene,lightState,{getLegacySky:()=>legacy});const leaves=foliageGeometry(THREE,{cards:72});const leafMesh=new THREE.Mesh(leaves,foliageMaterial(THREE));leafMesh.position.set(4,4,8);leafMesh.scale.setScalar(3);scene.add(leafMesh);
  const white=new THREE.DataTexture(new Uint8Array([230,230,230,255]),1,1);white.needsUpdate=true;
  const terrain=new THREE.Mesh(new THREE.PlaneGeometry(45,45).rotateX(-Math.PI/2),applyWorldGroundDetail(new THREE.MeshStandardMaterial({map:white,color:0x85986b,roughness:.98})));terrain.position.set(8,-.04,8);scene.add(terrain);
  const rmtrl=roadMaterial(THREE,white,true);const mesh=new THREE.Mesh(geometry(road),rmtrl);scene.add(mesh);
  const b=tile.buildings.find(b=>b.worldGeneratedRoof&&b.worldFacade);if(!b)throw Error('No automatic building');
  const shape=buildingMesh([b],b.x,b.z);const material=regionalBuildingMaterial(THREE);const building=new THREE.Mesh(geometry(shape),material);building.position.set(8,-b.y,20);scene.add(building);
  const sample={x:8,z:20,w:10,d:8,h:6,rings:[0],polygon:[-5,-4,5,-4,5,4,-5,4]};const cg=contactGeometry([sample],()=>0);if(!cg.indices.length||cg.alpha.length!==cg.positions.length/3||!cg.positions.every(Number.isFinite))throw Error('Invalid contact geometry');const shadow=new WorldContactShadows(THREE,scene,{buildingRevision:1,nearbyBuildings:()=>[sample],height:()=>0});shadow.update(8,20);if(!shadow.mesh.visible)throw Error('Missing contact shading');
  const facadeSample={...sample,id:'12346',type:0,y:0,roofBase:0,roofRise:1,worldFacade:{family:'stone',variant:1,source:'estimated'},roofProfile:[0,[-5000,-4000,400,5000,-4000,400,5000,4000,400,-5000,4000,400,5000,0,600,-5000,0,600],[],[0,1,1,4,4,2,2,3,3,5,5,0]]};
  if(Math.abs(wallTop(facadeSample,5,-2)-5)>.001||wallTop(facadeSample,0,-4)!==4)throw Error('Wall top interpolation failed');
  const details=new RegionBuildingDetails(THREE,scene,{buildingRevision:1,nearbyBuildings:()=>[facadeSample],height:()=>0,nearest:()=>({point:{x:8,z:6}})});
  details.update(8,20);
  const detailCounts=Object.fromEntries(Object.entries(details.batches).map(([k,v])=>[k,v.count]));
  for(const key of ['plinth','gutter','downpipe','lintel','shutter','glass','door'])if(!detailCounts[key])throw Error('Missing architectural detail '+key);
  const cam=new THREE.PerspectiveCamera(54,1,.1,500);cam.position.set(30,40,42);cam.lookAt(8,0,11);
  renderer.render(scene,cam);const expectedLeaf=(await fetch('/bfc/data/world-materials/foliage-cluster.png',{method:'HEAD'})).ok;
  if(expectedLeaf){const start=performance.now();while(!leafTexture(THREE).userData.worldLeafSource.includes('LeafSet023')&&performance.now()-start<10000)await new Promise(r=>setTimeout(r,80));if(!leafTexture(THREE).userData.worldLeafSource.includes('LeafSet023'))throw Error('Imported foliage texture did not load')}
  const atlasStart=performance.now();while(!material.userData.worldPbr.ready.value&&performance.now()-atlasStart<10000)await new Promise(r=>setTimeout(r,80));if(!material.userData.worldPbr.ready.value)throw Error('PBR atlas not loaded');await new Promise(r=>setTimeout(r,300));renderer.render(scene,cam);
  const calls=renderer.info.render.calls;const clearSun=atmosphere.sunIntensity;atmosphere.setPreset('overcast');if(!(sun.intensity<clearSun*.5&&scene.fog.isFogExp2))throw Error('Overcast lighting failed');renderer.render(scene,cam);atmosphere.setPreset('clear');renderer.render(scene,cam);atmosphere.setPreset('cloudy');if(legacy.visible||atmosphere.frames<3)throw Error('Sky replacement failed');
  const testCar=new THREE.Group(),paint=new THREE.MeshPhysicalMaterial({color:0x264f88,roughness:.22,metalness:.5,clearcoat:.6}),rubber=new THREE.MeshStandardMaterial({name:'tire',roughness:.95});
  testCar.add(new THREE.Mesh(new THREE.BoxGeometry(2,1,4),paint),new THREE.Mesh(new THREE.BoxGeometry(1,1,1),rubber));testCar.position.set(8,1,10);scene.add(testCar);
  const probe=new WorldReflections(THREE,scene,{resolution:32});const originalEnv=scene.environment;const reflected=probe.update(renderer,testCar,1,{force:true});
  if(!reflected||probe.captures!==1||!paint.envMap?.isCubeTexture||rubber.envMap||!testCar.visible||scene.environment!==originalEnv)throw Error('Local reflection integration failed');
  if(probe.update(renderer,testCar,1))throw Error('Reflection refresh throttle failed');
  renderer.render(scene,cam);const reflectionCount=probe.previous.size;probe.dispose();if(paint.envMap)throw Error('Reflection cleanup failed');
  const gl=renderer.getContext(),err=gl.getError();const leafSource=leafTexture(THREE).userData.worldLeafSource;document.body.append(renderer.domElement);
  const out={count:tile.buildings.length,generated:tile.buildings.filter(b=>b.worldGeneratedRoof).length,styles:tile.buildings.filter(b=>b.worldFacade).length,roadVertices:tile.road.positions.length/3,roadSurfaceLength:tile.road.surface.length,signs:tile.traffic?.signs?.length||0,expectedSigns:tm.tiles[key][1],calls,err,leafSource,leafVertices:leaves.attributes.position.count,environment:!!lightState.env,atmosphereFrames:atmosphere.frames,preset:atmosphere.preset,detailCounts,reflectionCount,contactVertices:cg.positions.length/3,atlasColumns:material.userData.worldPbr.layout.value.x,atlasRows:material.userData.worldPbr.layout.value.y,materialCount:new Set(tile.buildingParts.flatMap(p=>Array.from(p.geometry.surfaceVariant).filter((_,i)=>i%2===0))).size};
  atmosphere.dispose();if(!legacy.visible||scene.fog)throw Error('Atmosphere cleanup failed');renderer.dispose();return out;
 });
 assert.ok(result.count>0&&result.generated>0&&result.styles>0);assert.equal(result.roadVertices,result.roadSurfaceLength);assert.equal(result.signs,result.expectedSigns);assert.ok(result.calls>=5);assert.equal(result.leafVertices,72*4);assert.ok(result.environment);assert.ok(result.atmosphereFrames>=3);assert.equal(result.preset,'cloudy');assert.equal(result.reflectionCount,1);assert.ok(result.detailCounts.downpipe>0&&result.detailCounts.plinth>0);assert.ok(result.contactVertices>0&&result.contactVertices<=18000);assert.ok(result.materialCount>=6);assert.equal(result.atlasColumns,4);assert.equal(result.atlasRows,3);assert.equal(result.err,0);assert.deepEqual(errors,[]);
 console.log('Real tile worker, mapped signs, foliage, radiance and WebGL shaders:',JSON.stringify(result));
 await page.screenshot({path:'world-render-test.png',fullPage:true});
}finally{await browser.close()}
