// Offline conversion of native BFC worker output to glTF. Node 22.
import fs from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath,pathToFileURL} from 'node:url';
import {execFileSync} from 'node:child_process';
const root=fileURLToPath(new URL('../..',import.meta.url)),data=path.join(root,'bfc','data');
const args=process.argv.slice(2),arg=(k,d)=>args.includes(k)?args[args.indexOf(k)+1]:d;
const out=path.resolve(arg('--out',path.join(root,'unreal','Generated','Pilot')));
const keys=arg('--tiles','0_-5,0_-6').split(','),origin=arg('--origin','3277,-40012,190').split(',').map(Number),resolution=arg('--resolution','2K');
if(keys.length>12||new Set(keys).size!==keys.length||keys.some(k=>!/^(-?\d+)_(-?\d+)$/.test(k))||origin.length!==3||!origin.every(Number.isFinite))throw Error('Invalid tile list or origin');
const read=async n=>{try{return JSON.parse(await fs.readFile(path.join(data,n),'utf8'))}catch(e){if(e.code==='ENOENT')return {};throw e}};
const [cfg,bm,rm,tm,sm,fm,hm,km,br,pm]=await Promise.all(['manifest.json','buildings/manifest.json','roofs/manifest.json','traffic/manifest.json','roadside/manifest.json','forest/manifest.json','hedges/manifest.json','roadkit/manifest.json','bridges/manifest.json','parcels/manifest.json'].map(read));
for(const k of keys)if(!Object.hasOwn(cfg.tiles,k))throw Error('Unknown tile '+k);
await fs.mkdir(path.join(out,'meshes'),{recursive:true});
execFileSync(arg('--python',process.platform==='win32'?'python':'python3'),[path.join(root,'unreal','Tools','prepare-materials.py'),'--source',data,'--out',out,'--tiles',keys.join(','),'--resolution',resolution,...(args.includes('--cache')?['--cache',path.resolve(arg('--cache'))]:[])],{stdio:'inherit'});
const textures=JSON.parse(await fs.readFile(path.join(out,'materials.json'),'utf8'));
const manifest={version:1,crs:'EPSG:2154',sourceOrigin:cfg.origin,origin,units:'metres',axes:'glTF X east, Y elevation, Z south (right-handed, not mirrored)',resolution,tiles:[],assets:[],customModels:[]};
globalThis.fetch=async input=>{
 const url=new URL(typeof input==='string'?input:input.url??input.href);if(url.protocol!=='file:')throw Error('Only local files allowed');url.search='';url.hash='';
 const f=fileURLToPath(url);if(!f.startsWith(path.join(root,'bfc')+path.sep))throw Error('Unexpected file '+f);
 try{return new Response(await fs.readFile(f))}catch(e){if(e.code==='ENOENT')return new Response(null,{status:404});throw e}
};
globalThis.self={location:pathToFileURL(path.join(root,'bfc','worker.js')),postMessage:null};
await import('../../bfc/worker.js');
const {gridHeight,localGridHeight}=await import('../../bfc/mapgen.js');
function getTile(k){
 const [x,z]=k.split('_').map(Number),ground=cfg.localGround?.[k],parcel=pm.tiles?.[k];
 return new Promise((resolve,reject)=>{
  self.postMessage=v=>v.error?reject(Error(k+': '+v.error)):resolve(v);
  self.onmessage({data:{id:1,x,z,lod:1,config:{grid:cfg.grid,scale:cfg.scale,tileSize:cfg.tileSize},
   buildingConfig:bm.tiles?.[k]?{pad:bm.pad,scale:bm.scale,worldAuto:true,models:bm.models?.[k]}:null,
   hasRoadside:!!sm.tiles?.[k],hasHedges:!!hm.tiles?.[k],forestSide:fm.tiles?.[k]?fm.side:0,hasWater:!!cfg.waterTiles?.[k],
   hasRoofs:Object.hasOwn(rm.tiles||{},k),hasRoadKit:!!km.sizes?.[k],hasTraffic:!!tm.tiles?.[k],hasBridges:!!br.tiles?.[k],
   parcelTile:parcel?{...parcel,cell:pm.cell}:null,localGround:!!ground?.asset,localRelief:ground?.relief}});
 });
}
function add(groups,g,materialFor,uvFor){
 if(!g?.indices?.length)return;
 for(let i=0;i<g.indices.length;i+=3){
  const ids=[g.indices[i],g.indices[i+1],g.indices[i+2]],key=materialFor(ids);
  const a=ids.map(v=>Array.from(g.positions.slice(v*3,v*3+3))),u=a[1].map((x,j)=>x-a[0][j]),v=a[2].map((x,j)=>x-a[0][j]);
  const cross=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]],length=Math.hypot(...cross);
  if(length<1e-8)continue;
  const group=groups[key]??={p:[],n:[],uv:[]};
  for(const id of ids){group.p.push(...g.positions.subarray(id*3,id*3+3));const n=g.normals?.length?Array.from(g.normals.subarray(id*3,id*3+3)):cross.map(x=>x/length);const len=Math.hypot(...n);group.n.push(...(len>1e-8?n.map(x=>x/len):cross.map(x=>x/length)));group.uv.push(...uvFor(g,id,key));}
 }
}
async function exportMesh(name,groups,offset){
 const gl={asset:{version:'2.0',generator:'Rupture Unreal Bridge'},scene:0,scenes:[{nodes:[0]}],nodes:[{name,mesh:0}],meshes:[{name,primitives:[]}],materials:[],images:[],textures:[],samplers:[{wrapS:10497,wrapT:10497}],accessors:[],bufferViews:[],buffers:[]};
 const chunks=[];let byteLength=0,triangles=0,vertices=0;
 const accessor=(arr,type,componentType,target,min,max)=>{
  const raw=Buffer.from(arr.buffer,arr.byteOffset,arr.byteLength),i=gl.bufferViews.length;
  gl.bufferViews.push({buffer:0,byteOffset:byteLength,byteLength:raw.length,target});chunks.push(raw);byteLength+=raw.length;
  const index=gl.accessors.length;gl.accessors.push({bufferView:i,componentType,count:arr.length/({SCALAR:1,VEC2:2,VEC3:3}[type]),type,...(min?{min,max}:{})});return index;
 };
 const texture=uri=>{let i=gl.images.findIndex(x=>x.uri===uri);if(i<0){i=gl.images.length;gl.images.push({uri});gl.textures.push({sampler:0,source:i})}return i};
 const material=key=>{
  const id=gl.materials.findIndex(m=>m.name===key);if(id>=0)return id;
  const s=textures[key];if(!s)throw Error('Missing material '+key);
  const pbr={baseColorFactor:s.factor||[1,1,1,1],metallicFactor:s.metal??0,roughnessFactor:s.roughness??.88};
  if(s.color)pbr.baseColorTexture={index:texture('../'+s.color)};
  if(s.rough){pbr.metallicRoughnessTexture={index:texture('../'+s.rough)};pbr.roughnessFactor=1}
  const m={name:key,pbrMetallicRoughness:pbr,doubleSided:true};if(s.normal)m.normalTexture={index:texture('../'+s.normal),scale:.65};
  gl.materials.push(m);return gl.materials.length-1;
 };
 for(const [key,g] of Object.entries(groups)){
  if(!g.p.length)continue;
  // BFC data is x = east, z = north. glTF is right-handed with Y up, so north must be -Z.
  // Writing north as +Z mirrored the whole map in Unreal; negate Z and reverse winding.
  const p=Float32Array.from(g.p,(v,i)=>i%3===2?-(v+offset[2]):v+offset[i%3]),n=Float32Array.from(g.n,(v,i)=>i%3===2?-v:v),uv=Float32Array.from(g.uv);
  for(let t=0;t<p.length;t+=9)for(const arr of [p,n])for(let j=0;j<3;j++){const a=t+3+j,b=t+6+j;[arr[a],arr[b]]=[arr[b],arr[a]]}
  for(let t=0;t<uv.length;t+=6)for(let j=0;j<2;j++){const a=t+2+j,b=t+4+j;[uv[a],uv[b]]=[uv[b],uv[a]]}
  const min=[Infinity,Infinity,Infinity],max=[-Infinity,-Infinity,-Infinity];
  for(let i=0;i<p.length;i++){if(!Number.isFinite(p[i]))throw Error('Nonfinite coordinate');min[i%3]=Math.min(min[i%3],p[i]);max[i%3]=Math.max(max[i%3],p[i])}
  if(!n.every(Number.isFinite)||!uv.every(Number.isFinite))throw Error('Nonfinite attribute');
  const ind=Uint32Array.from({length:p.length/3},(_,i)=>i);
  gl.meshes[0].primitives.push({attributes:{POSITION:accessor(p,'VEC3',5126,34962,min,max),NORMAL:accessor(n,'VEC3',5126,34962),TEXCOORD_0:accessor(uv,'VEC2',5126,34962)},indices:accessor(ind,'SCALAR',5125,34963,[0],[ind.length-1]),material:material(key),mode:4});vertices+=ind.length;triangles+=ind.length/3;
 }
 if(!triangles)return null;
 gl.buffers.push({uri:name+'.bin',byteLength});
 const file='meshes/'+name+'.gltf';await fs.writeFile(path.join(out,'meshes',name+'.bin'),Buffer.concat(chunks));await fs.writeFile(path.join(out,file),JSON.stringify(gl));
 const info={file,name,triangles,vertices};manifest.assets.push(info);return info;
}
const uv=(g,i,key)=>{let u=g.uv?.[i*2]??0,v=g.uv?.[i*2+1]??0;const code=Number(key.slice(4));let sx=1,sy=1;if([2,6].includes(code)){sx=2.2;sy=2.1}if([3,7].includes(code)){sx=1.75;sy=1.55}return [u*sx,-v*sy]};
const worldUV=(g,i)=>[g.positions[i*3]/2,-g.positions[i*3+2]/2];
for(const k of keys){
 const tile=await getTile(k),[x,z]=k.split('_').map(Number),ox=x*cfg.tileSize,oz=z*cfg.tileSize,offset=[ox-origin[0],-origin[2],oz-origin[1]];
 const label=k.replaceAll('-','m'),bounds=cfg.localGround?.[k]?.bounds,terrain={},roads={},buildings={},water={},bridge={};
 add(terrain,tile.terrain,ids=>bounds&&textures['ortho_'+label]&&ids.every(i=>{const x=tile.terrain.positions[i*3],z=tile.terrain.positions[i*3+2];return x>=bounds[0]&&z>=bounds[1]&&z<=bounds[3]&&x<=bounds[2]})?'ortho_'+label:'grass',(g,i,key)=>key.startsWith('ortho_')?[(g.positions[i*3]-bounds[0])/(bounds[2]-bounds[0]),(g.positions[i*3+2]-bounds[1])/(bounds[3]-bounds[1])]:worldUV(g,i));
 add(roads,tile.road,ids=>['asphalt','gravel','grass'][tile.road.surface[ids[0]]]||'asphalt',worldUV);
 for(const part of [...tile.buildingParts,...tile.buildingDetails])add(buildings,part.geometry,ids=>{const code=part.geometry.surfaceVariant[ids[0]*2];return code===-2?'metal':code>=0?'pbr_'+code:'trim'},uv);
 add(water,tile.water,()=> 'water',worldUV);add(bridge,tile.bridges?.asphalt,()=> 'asphalt',worldUV);
 for(const [kind,groups] of Object.entries({terrain,roads,buildings,water,bridge})){const a=await exportMesh(kind+'_'+label,groups,offset);if(a){a.tile=k;a.kind=kind;a.collision=kind!=='water'}}
 for(const detail of tile.buildingDetails){
  const src=detail.asset.split('?')[0];if(!src.startsWith('data/building-models/'))throw Error('Unexpected custom asset');
  const file='models/'+path.basename(src);await fs.mkdir(path.join(out,'models'),{recursive:true});await fs.copyFile(path.join(root,'bfc',src),path.join(out,file));
  manifest.customModels.push({file,tile:k,position:[detail.x-origin[0],detail.y-origin[2],-(detail.z-origin[1])],fallback:true});
 }
 const layers={roads:Array.from(tile.roads),traffic:tile.traffic,roadside:tile.roadside,roadKit:tile.roadKit,hedges:tile.hedges,forest:tile.forest?{side:fm.side,cell:fm.cell}:null,parcels:tile.parcels?{width:tile.parcels.width,height:tile.parcels.height,origin:tile.parcels.origin,cell:tile.parcels.cell}:null,buildings:tile.buildings.map(b=>({id:b.id,x:b.x,z:b.z,y:b.y,h:b.h,w:b.w,d:b.d,polygon:b.polygon,rings:b.rings,worldFacade:b.worldFacade,customExterior:b.customExterior,roofSource:b.roofProfile?.[0]}))};
 await fs.writeFile(path.join(out,label+'-layers.json'),JSON.stringify(layers));
 if(tile.forest)await fs.writeFile(path.join(out,label+'-forest.bin'),tile.forest);if(tile.parcels)await fs.writeFile(path.join(out,label+'-parcels.bin'),tile.parcels.mask);
 manifest.tiles.push({key:k,origin:[ox,oz],buildings:tile.buildings.length,measured:tile.buildings.filter(b=>b.roofProfile?.[0]===1).length,roadSegments:tile.roads.length/5,signs:tile.traffic?.signs?.length||0,layers:label+'-layers.json'});
 if(k===Math.floor(origin[0]/cfg.tileSize)+'_'+Math.floor(origin[1]/cfg.tileSize))manifest.spawn=[0,(localGridHeight(tile.detail,origin[0]-ox,origin[1]-oz)??gridHeight(tile.elevation,cfg,origin[0]-ox,origin[1]-oz))-origin[2]+3,0];
 console.log('Export',k,JSON.stringify(manifest.tiles.at(-1)));
}
await fs.writeFile(path.join(out,'manifest.json'),JSON.stringify(manifest,null,2));console.log('Export complete',manifest.assets.length,'meshes',out);
if(args.includes('--gameplay')){const python=arg('--python',process.platform==='win32'?'python':'python3');for(const script of ['prepare-vehicles.py','traffic-routes.py'])execFileSync(python,[path.join(root,'unreal','Tools',script),out],{stdio:'inherit'});execFileSync(process.execPath,[path.join(root,'unreal','Tools','normalize-traffic.mjs'),out],{stdio:'inherit'});}
