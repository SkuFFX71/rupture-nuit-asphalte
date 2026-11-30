// Saint-Germain-du-Bois, route de Pierre : OSM landmarks and IGN footprints
// from this repository (tile 2_-5). Branding redrawn locally; facade openings
// and station canopy/pump count are provisional until ground photos are verified.
import {gridHeight,localGridHeight} from './mapgen.js?v=0.5.21';
import {renderedHeight} from './roadkit-layout.js?v=0.5.15-rc1';

export const SGB_FUEL=[21394,-39236];
const A=.21, C=Math.cos(A), S=Math.sin(A);
const stationWorld=(u,v)=>[SGB_FUEL[0]+C*u+S*v,SGB_FUEL[1]-S*u+C*v];
export function sgbPaved(x,z){
 const dx=x-SGB_FUEL[0],dz=z-SGB_FUEL[1];
 return Math.abs(C*dx-S*dz)<=10&&Math.abs(S*dx+C*dz)<=7.5;
}
export function addSgb(region,tile,asphaltTexture){
 if(tile.x!==2||tile.z!==-5||tile.lod>2)return;
 const T=region.THREE,ox=tile.originX,oz=tile.originZ;
 const ground=renderedHeight(tile.terrain,region.config,tile.lod,
  (x,z)=>localGridHeight(tile.detail,x,z)??gridHeight(tile.elevation,region.config,x,z));
 const h=(x,z)=>ground(x-ox,z-oz);
 const blocks=[];
 function mat(color,extra={}){return new T.MeshStandardMaterial({color,roughness:.72,...extra});}
 function mesh(g,m,name,x,y,z,yaw=0,shadow=true){
  m.userData.localRoadside=true;
  const o=new T.Mesh(g,m);o.name=name;o.position.set(x,y,z);o.rotation.y=yaw;
  o.castShadow=shadow;o.receiveShadow=true;region.scene.add(o);tile.meshes.push(o);return o;
 }
 function box(x,z,y,w,hh,d,yaw,color,name,collide=false,extra={}){
  mesh(new T.BoxGeometry(w,hh,d),mat(color,extra),name,x,y,z,yaw);
  if(collide)blocks.push([x-ox,y,z-oz,w,hh,d,0,yaw,0]);
 }
 function sign(x,z,y,w,hh,yaw,kind){
  const canvas=document.createElement('canvas');canvas.width=1024;canvas.height=256;
  const ctx=canvas.getContext('2d');// Keep the sign legible from the front.
  ctx.fillStyle='#f8f8f4';ctx.fillRect(0,0,1024,256);
  ctx.textAlign='center';ctx.textBaseline='middle';
  if(kind==='brico'){
   ctx.fillStyle='#e62530';ctx.fillRect(0,0,1024,185);
   ctx.fillStyle='#fff';ctx.font='bold 86px Arial';ctx.fillText('Mr.Bricolage',512,95,960);
   ctx.fillStyle='#29352c';ctx.font='bold 49px Arial';ctx.fillText('RELAIS',512,222);
  }else{
   const isFuel=kind==='fuel',cx=isFuel?176:677,cy=124;
   ctx.fillStyle='#0077bb';ctx.font='bold 166px Arial';
   if(!isFuel)ctx.fillText('SUPER',320,127,585);
   ctx.beginPath();ctx.arc(cx,cy,101,0,Math.PI*2);ctx.fillStyle='#007cbf';ctx.fill();
   ctx.beginPath();ctx.arc(cx,cy,85,0,Math.PI*2);ctx.fillStyle='#fff';ctx.fill();
   ctx.fillStyle='#e31d2b';ctx.font='bold 156px Arial';ctx.fillText('U',cx,cy+3);
   if(isFuel){ctx.fillStyle='#0078b8';ctx.font='bold 90px Arial';ctx.fillText('STATION',622,128,680);}
   else{ctx.fillStyle='#0078b8';ctx.font='bold italic 33px Arial';ctx.fillText('Saint Germain',901,126,180);}
  }
  const tex=new T.CanvasTexture(canvas);tex.colorSpace=T.SRGBColorSpace;tex.anisotropy=4;
  return mesh(new T.PlaneGeometry(w,hh),mat(0xffffff,{map:tex,side:T.DoubleSide}),kind+' · enseigne',x,y,z,yaw,false);
 }
 // Facades applied to the mapped buildings, never a replacement rectangle.
 const specs=[
  {id:'127654144512',a:[21200.5,-39237.25],b:[21267.75,-39241.75],kind:'super'},
  {id:'127653701632',a:[21307,-39226.5],b:[21351,-39236.5],kind:'brico'}
 ];
 for(const s of specs){
  const b=tile.buildings.find(o=>o.id===s.id);if(!b)continue;
  const [ax,az]=s.a,[bx,bz]=s.b,L=Math.hypot(bx-ax,bz-az),dx=(bx-ax)/L,dz=(bz-az)/L;
  let nx=-dz,nz=dx;const cx=(ax+bx)/2,cz=(az+bz)/2;
  if(nx*(cx-b.x)+nz*(cz-b.z)<0){nx=-nx;nz=-nz;}
  const yaw=Math.atan2(nx,nz);
  const at=(u,v)=>[cx+dx*u+nx*v,cz+dz*u+nz*v];
  function put(u,v,y,w,hh,d,color,name,extra={}){
   const [x,z]=at(u,v);box(x,z,y,w,hh,d,yaw,color,s.kind+' · '+name,false,extra);
  }
  const base=h(cx,cz),top=Math.min(b.y+b.h-.3,base+5.9);
  // Upper band, glazed entrance and separate metal framing.
  const entranceW=s.kind==='super'?8.5:5.2;
  const signW=s.kind==='super'?11.5:7.8,signH=signW/4;
  const sy=Math.min(top-signH/2,base+4.4);
  const [sx,sz]=at(0,.15);
  sign(sx,sz,sy,signW,signH,yaw,s.kind);
  for(let u=-entranceW/2+.1;u<entranceW/2;u+=1.35){
   const [x,z]=at(u,.1),by=h(x,z);
   put(u,.10,by+1.23,1.28,2.4,.11,0x293d48,'vitrage',{metalness:.22,roughness:.19});
   put(u-.64,.19,by+1.23,.055,2.42,.12,0xc0c4c6,'montant aluminium',{metalness:.7});
  }
  put(0,.9,base+2.7,entranceW+.7,.18,1.8,0x606a71,'auvent',{metalness:.35});
 }
 // Station location is from landmark n286213265. Layout is an explicit estimate.
 // Terrain-following forecourt, not a floating flat rectangle.
 const P=[],UV=[],I=[],nx=20,nz=15;
 for(let j=0;j<=nz;j++)for(let i=0;i<=nx;i++){
  const u=-10+i,v=-7.5+j,[x,z]=stationWorld(u,v);
  P.push(x-ox,h(x,z)+.065,z-oz);UV.push(u/4,v/4);
 }
 for(let j=0;j<nz;j++)for(let i=0;i<nx;i++){const k=j*(nx+1)+i;I.push(k,k+nx+1,k+1,k+1,k+nx+1,k+nx+2);}
 const g=new T.BufferGeometry();g.setAttribute('position',new T.Float32BufferAttribute(P,3));
 g.setAttribute('uv',new T.Float32BufferAttribute(UV,2));g.setIndex(I);g.computeVertexNormals();
 const asphalt=asphaltTexture?.clone();if(asphalt){asphalt.wrapS=asphalt.wrapT=T.RepeatWrapping;asphalt.needsUpdate=true;}
 mesh(g,mat(asphalt?0x777777:0x454648,{map:asphalt||null,roughness:.95,side:T.DoubleSide}),'Station U · enrobé',ox,0,oz,0,false);
 const sh=(u,v)=>h(...stationWorld(u,v));
 function sb(u,v,y,w,hh,d,col,name,collision=false,extra={}){
  const [x,z]=stationWorld(u,v);box(x,z,y,w,hh,d,A,col,'Station U · '+name,collision,extra);
 }
 const roof=Math.max(sh(-6,-3),sh(6,3),sh(-6,3),sh(6,-3))+4.35;
 sb(0,0,roof,14,.32,7.2,0xe4e7e8,'auvent');
 for(const v of [-3.6,3.6]){
  sb(0,v,roof,14,.66,.14,0xf4f5f4,'bandeau');
  sb(0,v,roof+.24,14,.13,.16,0x087ab7,'liseré bleu');
  sb(0,v,roof-.25,14,.10,.16,0xd82530,'liseré rouge');
  const [x,z]=stationWorld(0,v+(v>0?.09:-.09));sign(x,z,roof,2.3,.57,A+(v<0?Math.PI:0),'fuel');
 }
 for(const u of [-5.5,5.5]){
  const y=sh(u,0)+.07;
  sb(u,0,(y+roof-.16)/2,.32,roof-.16-y,.32,0xc3c7c9,'poteau',true,{metalness:.55});
 }
 for(const u of [-3.4,0,3.4]){
  const y=sh(u,0)+.07;
  sb(u,0,y+.10,2.1,.20,1.05,0xb8b8b0,'îlot',true);
  sb(u,0,y+.91,.80,1.50,.62,0xf2f2ef,'distributeur',true);
  sb(u,0,y+1.06,.82,.50,.65,0x273b4d,'face');
  for(const v of [-.34,.34]){
   sb(u,v,y+1.18,.38,.20,.035,0x93aeb3,'écran',false,{emissive:0x234650,emissiveIntensity:.35});
   sb(u+.25,v,y+.81,.11,.38,.08,0x182028,'pistolet');
  }
  sb(u,0,roof-.22,2.0,.07,.27,0xfff6df,'luminaire',false,{emissive:0xfff4dd,emissiveIntensity:.65});
 }
 tile.sgbBlocks=blocks;
}
