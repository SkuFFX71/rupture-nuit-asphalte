// Centre-bourg de L'Abergement-Sainte-Colombe.
// Existing IGN footprints and OSM access roads; identity inferred from the
// municipal photos and published location map. Parking markings estimated.
// https://www.abergement-sainte-colombe.fr/mairie-0/
// https://www.abergement-sainte-colombe.fr/salle-polyvalente/
import {gridHeight,localGridHeight} from './mapgen.js?v=0.5.21';
import {renderedHeight} from './roadkit-layout.js?v=0.5.15-rc1';

export const CIVIC_PLACES=[
 ['aberg-mairie',3277,-40012,'townhall','Mairie','L\'Abergement-Sainte-Colombe',''],
 ['aberg-salle',3265,-39982,'community','Salle polyvalente','L\'Abergement-Sainte-Colombe','']
];
// Public forecourt between the hall and the mapped access south of it.
// Keep the road south of z=-39998 free and avoid the adjacent buildings.
export const COURT=[[3227,-39995.5],[3246,-39995.5],[3254,-39987],[3246,-39975],[3230,-39972.5]];
export function civicPaved(x,z){
 let inside=false;
 for(let i=0,j=COURT.length-1;i<COURT.length;j=i++){
  const [a,b]=COURT[j],[c,d]=COURT[i];
  if((b>z)!==(d>z)&&x<(c-a)*(z-b)/(d-b)+a)inside=!inside;
 }
 return inside;
}
export function addCivic(region,tile,asphaltTexture){
 if(tile.x!==0||![-5,-6].includes(tile.z)||tile.lod>2)return;
 const T=region.THREE,ox=tile.originX,oz=tile.originZ;
 const ground=renderedHeight(tile.terrain,region.config,tile.lod,
  (x,z)=>localGridHeight(tile.detail,x,z)??gridHeight(tile.elevation,region.config,x,z));
 const h=(x,z)=>ground(x-ox,z-oz);
 const material=(color,extra={})=>new T.MeshStandardMaterial({color,roughness:.83,...extra});
 function mesh(g,m,name,x=0,y=0,z=0,yaw=0){
  m.userData.localRoadside=true;
  const obj=new T.Mesh(g,m);obj.name=name;obj.position.set(x,y,z);obj.rotation.y=yaw;
  obj.receiveShadow=true;obj.castShadow=true;region.scene.add(obj);tile.meshes.push(obj);return obj;
 }
 const blocks=[];
 function box(x,z,y,w,hh,d,yaw,color,name,collide=false){
  mesh(new T.BoxGeometry(w,hh,d),material(color),name,x,y,z,yaw);
  if(collide)blocks.push([x-ox,y,z-oz,w,hh,d,0,yaw,0]);
 }
 // Plane on sampled terrain, exact clipped convex polygon.
 function groundPoly(poly,color,name,offset,map=null){
  const pos=[],uv=[],indices=[];
  const shape=poly.map(([x,z])=>new T.Vector2(x,z));
  const tris=T.ShapeUtils.triangulateShape(shape,[]);
  for(const [x,z] of poly){pos.push(x-ox,h(x,z)+offset,z-oz);uv.push(x/4,z/4);}
  for(const tri of tris)indices.push(...tri);
  const g=new T.BufferGeometry();g.setAttribute('position',new T.Float32BufferAttribute(pos,3));
  g.setAttribute('uv',new T.Float32BufferAttribute(uv,2));g.setIndex(indices);g.computeVertexNormals();
  // Subdivide long triangles so overlays follow the actual terrain triangles.
  let current=g.toNonIndexed();g.dispose();
  for(let pass=0;pass<4;pass++){
   const p=current.attributes.position.array, next=[], uvs=[];
   for(let i=0;i<p.length;i+=9){
    const a=[p[i],p[i+2]],b=[p[i+3],p[i+5]],c=[p[i+6],p[i+8]];
    const mid=(u,v)=>[(u[0]+v[0])/2,(u[1]+v[1])/2];
    const ab=mid(a,b),bc=mid(b,c),ca=mid(c,a);
    for(const pt of [a,ab,ca,ab,b,bc,ca,bc,c,ab,bc,ca]){
     const [x,z]=pt;next.push(x,h(x+ox,z+oz)+offset,z);uvs.push((x+ox)/4,(z+oz)/4);
    }
   }
   current.dispose();current=new T.BufferGeometry();
   current.setAttribute('position',new T.Float32BufferAttribute(next,3));
   current.setAttribute('uv',new T.Float32BufferAttribute(uvs,2));
  }
  current.computeVertexNormals();const obj=mesh(current,material(color,{side:T.DoubleSide,map}),name,ox,0,oz);obj.castShadow=false;
 }
 if(tile.z===-5){
  const map=asphaltTexture?.clone();if(map){map.wrapS=map.wrapT=T.RepeatWrapping;map.needsUpdate=true;}
  groundPoly(COURT,map?0x888888:0x555352,'Place communale · enrobé',.07,map||null);
  const line=(a,b,c,d)=>groundPoly([[a,b],[c,b],[c,d],[a,d]],0xe4e1d8,'Place communale · marquage',.105);
  // One row each side, with a central manoeuvring aisle, 2.5 x 5 m.
  for(let x=3231;x<=3243.51;x+=2.5){line(x,-39994,x+.10,-39989);line(x,-39983,x+.10,-39978);}
  line(3231,-39994,3243.6,-39993.9);line(3231,-39978,3243.6,-39977.9);
  // Reserved accessible bay by the hall: blue marking, extra width.
  groundPoly([[3246,-39994],[3249,-39991],[3246.5,-39988.5],[3243.5,-39991.5]],0x285e9a,'Place communale · PMR',.09);
 }
 const specs=tile.z===-5?[
  {id:'159850787840',a:[3248.75,-39973.5],b:[3268.5,-39997.5],label:'SALLE POLYVALENTE',hall:true}
 ]:[
  {id:'159851152384',a:[3274.25,-40018.75],b:[3283.25,-40016.75],label:'MAIRIE',hall:false}
 ];
 for(const spec of specs){
  const building=tile.buildings.find(b=>b.id===spec.id);if(!building)continue;
  const [ax,az]=spec.a,[bx,bz]=spec.b,len=Math.hypot(bx-ax,bz-az),dx=(bx-ax)/len,dz=(bz-az)/len;
  let nx=-dz,nz=dx;const cx=(ax+bx)/2,cz=(az+bz)/2;
  if(nx*(cx-building.x)+nz*(cz-building.z)<0){nx=-nx;nz=-nz;}
  const yaw=Math.atan2(nx,nz),pos=(u,v)=>[cx+dx*u+nx*v,cz+dz*u+nz*v];
  const depth=spec.hall?1.8:1.55, width=spec.hall?Math.min(len-2,20):len-.5;
  const roofY=h(cx,cz)+(spec.hall?2.95:2.8);
  const put=(u,v,y,w,hh,d,col,name,collision=false)=>{const [x,z]=pos(u,v);box(x,z,y,w,hh,d,yaw,col,name,collision);};
  put(0,depth/2,roofY,width,.22,depth,spec.hall?0x594538:0x78838b,spec.label+' · préau');
  for(let i=0;i<=(spec.hall?5:3);i++){
   const u=-width/2+.18+i*(width-.36)/(spec.hall?5:3),[x,z]=pos(u,depth-.15),bottom=h(x,z);
   put(u,depth-.15,(bottom+roofY)/2,.12,roofY-bottom,.12,spec.hall?0x654b36:0x78838b,spec.label+' · poteau',true);
  }
  for(let u=-width/2+1.3;u<width/2-1;u+=spec.hall?2.5:3){
   const [x,z]=pos(u,.04),y=h(x,z)+1.55;
   put(u,.04,y,.85,1.15,.09,0xe1dfd4,spec.label+' · cadre');
   put(u,.10,y,.69,.97,.05,0x59696e,spec.label+' · vitrage');
  }
  const [ex,ez]=pos(0,.15),entrance=h(ex,ez);
  put(0,.11,entrance+1.12,1.2,2.2,.12,0x9ba6a5,spec.label+' · entrée');
  if(!spec.hall){
   // Raised entrance landing and railings; ramp is a visual approximation.
   put(0,.85,entrance+.13,3.8,.26,1.5,0xb7b4ab,'Mairie · palier');
   put(-1.85,.85,entrance+.68,.06,1.05,1.5,0x858f95,'Mairie · garde-corps');
   put(1.85,.85,entrance+.68,.06,1.05,1.5,0x858f95,'Mairie · garde-corps');
  }
  const canvas=document.createElement('canvas');canvas.width=512;canvas.height=96;
  const ctx=canvas.getContext('2d');// Keep the sign legible from the front.
  ctx.fillStyle=spec.hall?'#ddd7c8':'#aa8054';ctx.fillRect(0,0,512,96);
  ctx.fillStyle='#252723';ctx.font='bold 53px sans-serif';ctx.textAlign='center';ctx.textBaseline='middle';
  ctx.fillText(spec.label,256,48,485);
  const tex=new T.CanvasTexture(canvas);tex.colorSpace=T.SRGBColorSpace;
  const [sx,sz]=pos(0,depth+.025);
  mesh(new T.PlaneGeometry(spec.hall?3.5:1.6,.56),material(0xffffff,{map:tex,side:T.DoubleSide}),spec.label+' · enseigne',sx,roofY-.16,sz,yaw);
 }
 tile.civicBlocks=blocks;
}
