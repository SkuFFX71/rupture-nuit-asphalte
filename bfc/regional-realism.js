// Procedural regional details from geolocated landmarks, not random buildings.
// Canopies are approximate and omitted when an existing building or road conflicts.
import {gridHeight,localGridHeight} from './mapgen.js?v=0.5.21';
import {renderedHeight} from './roadkit-layout.js?v=0.5.15-rc1';
const TOWN="L'Abergement-Sainte-Colombe";
// Public geocoded records: UAI 0710642M, Data ES E001I710020003, Wikidata cemetery inventory.
export const EXTRA_PLACES=[
 ['aberg-ecole',3257,-39920,'school','École primaire',TOWN,''],
 ['aberg-stade',4441,-39863,'sport','Stade municipal',TOWN,''],
 ['aberg-cimetiere',3001,-40089,'cemetery','Cimetière',TOWN,'']
];
export function stationCandidate(p){
 return p.type==='fuel'&&Math.hypot(p.x-3585,p.z+39754)>30&&p.town!=='Saint-Germain-du-Bois';
}
export function addRegionalRealism(region,tile){
 if(tile.lod>2||!region.landmarks)return;
 const T=region.THREE,ox=tile.originX,oz=tile.originZ,size=region.size;
 const h=renderedHeight(tile.terrain,region.config,tile.lod,
  (x,z)=>localGridHeight(tile.detail,x,z)??gridHeight(tile.elevation,region.config,x,z));
 const height=(x,z)=>h(x-ox,z-oz),groups=new Map(),blocks=[];
 function box(x,z,y,w,hh,d,yaw,color,name,collision=false){
  const k=name+color;
  if(!groups.has(k))groups.set(k,{name,color,p:[],n:[]});
  const dst=groups.get(k),raw=new T.BoxGeometry(w,hh,d),g=raw.toNonIndexed();raw.dispose();
  g.rotateY(yaw);g.translate(x-ox,y,z-oz);
  for(const a of g.attributes.position.array)dst.p.push(a);
  for(const a of g.attributes.normal.array)dst.n.push(a);
  g.dispose();if(collision)blocks.push([x-ox,y,z-oz,w,hh,d,0,yaw,0]);
 }
 const points=region.landmarks.nearby(ox+size/2,oz+size/2,size*Math.SQRT1_2)
  .filter(p=>p.x>=ox&&p.x<ox+size&&p.z>=oz&&p.z<oz+size);
 const accepted=[];
 for(const p of points.filter(stationCandidate).slice(0,180)){
  if(accepted.some(q=>Math.hypot(q.x-p.x,q.z-p.z)<25))continue;
  const road=region.nearest(p.x,p.z,55,true);
  if(!road.point||road.gap<2.8)continue;
  const buildings=region.nearbyBuildings(p.x,p.z,16);
  const blocked=(x,z,m)=>buildings.some(b=>Math.abs(x-b.x)<b.w/2+m&&Math.abs(z-b.z)<b.d/2+m);
  if(blocked(p.x,p.z,4))continue;
  const yaw=road.yaw,s=Math.sin(yaw),c=Math.cos(yaw);
  const at=(u,v)=>[p.x+c*u+s*v,p.z-s*u+c*v];
  if([[-3,-4.5],[-3,4.5],[3,-4.5],[3,4.5],[0,0]].some(([u,v])=>{
   const [x,z]=at(u,v);return region.nearest(x,z,10,true).gap<.5||blocked(x,z,1);
  }))continue;
  accepted.push(p);
  const brand=(p.name||'').toLowerCase();
  const color=/total|esso|avia/.test(brand)?0xc83535:/carrefour|leclerc|intermarch/.test(brand)?0x234f9e:/shell/.test(brand)?0xe8b82d:0x426b4c;
  const roof=height(p.x,p.z)+4.3;
  box(p.x,p.z,roof,6.1,.28,9.3,yaw,0xe6e4db,'Stations · auvents',true);
  for(const u of [-3,3]){
   const [x,z]=at(u,0);box(x,z,roof,.12,.40,9.35,yaw,color,'Stations · bandeaux');
  }
  for(const v of [-2.9,2.9]){
   const [x,z]=at(0,v),y=height(x,z);
   box(x,z,(y+roof)/2,.23,roof-y,.23,yaw,0x93989b,'Stations · poteaux',true);
   const [px,pz]=at(.75,v),py=height(px,pz);
   box(px,pz,py+.84,.65,1.52,.62,yaw,0xecebe6,'Stations · pompes',true);
   box(px,pz,py+1.18,.67,.40,.64,yaw,0x313d43,'Stations · écrans');
  }
 }
 for(const p of points.filter(p=>EXTRA_PLACES.some(q=>q[0]===p.id))){
  const nearest=region.nearest(p.x,p.z,90,true);
  let x=p.x,z=p.z,yaw=nearest.point?nearest.yaw:0;
  if(nearest.point&&nearest.gap<1){
   x=nearest.point.x+Math.cos(yaw)*((nearest.width||4)/2+1.1);
   z=nearest.point.z-Math.sin(yaw)*((nearest.width||4)/2+1.1);
  }
  const y=height(x,z);
  box(x,z,y+.85,.08,1.7,.08,0,0x777e81,'Repères · poteaux');
  const canvas=document.createElement('canvas');canvas.width=512;canvas.height=128;
  const ctx=canvas.getContext('2d');ctx.translate(512,0);ctx.scale(-1,1);
  ctx.fillStyle='#f8f6e9';ctx.fillRect(0,0,512,128);
  ctx.strokeStyle='#334a5b';ctx.lineWidth=8;ctx.strokeRect(4,4,504,120);
  ctx.fillStyle='#263a49';ctx.font='bold 46px sans-serif';ctx.textAlign='center';ctx.textBaseline='middle';ctx.fillText(p.name,256,64,470);
  const tex=new T.CanvasTexture(canvas);tex.colorSpace=T.SRGBColorSpace;
  const mat=new T.MeshStandardMaterial({map:tex,roughness:.8,side:T.DoubleSide});
  mat.userData.localRoadside=true;
  const mesh=new T.Mesh(new T.PlaneGeometry(1.9,.48),mat);mesh.position.set(x,y+1.65,z);mesh.rotation.y=yaw;mesh.name=p.name;
  region.scene.add(mesh);tile.meshes.push(mesh);
 }
 for(const b of groups.values()){
  const geo=new T.BufferGeometry();geo.setAttribute('position',new T.Float32BufferAttribute(b.p,3));geo.setAttribute('normal',new T.Float32BufferAttribute(b.n,3));
  const mat=new T.MeshStandardMaterial({color:b.color,roughness:.8});mat.userData.localRoadside=true;
  const mesh=new T.Mesh(geo,mat);mesh.name=b.name;mesh.position.set(ox,0,oz);mesh.castShadow=true;mesh.receiveShadow=true;
  region.scene.add(mesh);tile.meshes.push(mesh);
 }
 tile.regionalRealismBlocks=blocks;
}
