// Site pilot: anchors from data/landmarks.json.gz (OSM/ODbL).
// The footprints, number of pumps and painted bays are approximate, not surveyed.
import {gridHeight,localGridHeight} from './mapgen.js?v=0.5.21';
import {renderedHeight} from './roadkit-layout.js?v=0.5.15-rc1';

export const SITE={fuel:[3585,-39754],shop:[3550,-39770]};
const angle=-Math.atan2(16,35),c=Math.cos(angle),s=Math.sin(angle);
// Local X points from the supermarket toward the station.
const world=(u,v)=>[SITE.fuel[0]+c*u+s*v,SITE.fuel[1]-s*u+c*v];
const local=(x,z)=>{const a=x-SITE.fuel[0],b=z-SITE.fuel[1];return [c*a-s*b,s*a+c*b];};
const paved=[[-11,11,-8,8],[-29,-11,-7,7]];
export function carrefourPaved(x,z){
  const [u,v]=local(x,z);
  return paved.some(([a,b,d,e])=>u>=a&&u<=b&&v>=d&&v<=e);
}
export function addCarrefour(region,tile,asphaltTexture){
  const [x,z]=SITE.fuel;
  if(tile.x!==Math.floor(x/region.size)||tile.z!==Math.floor(z/region.size)||tile.lod>2)return;
  const T=region.THREE, ox=tile.originX,oz=tile.originZ;
  const ground=renderedHeight(tile.terrain,region.config,tile.lod,
    (a,b)=>localGridHeight(tile.detail,a,b)??gridHeight(tile.elevation,region.config,a,b));
  const h=(u,v)=>{const [a,b]=world(u,v);return ground(a-ox,b-oz);};
  const add=(g,m,name,shadow=false)=>{
    m.userData.localRoadside=true;
    const mesh=new T.Mesh(g,m);mesh.name=name;mesh.receiveShadow=true;mesh.castShadow=shadow;
    region.scene.add(mesh);tile.meshes.push(mesh);return mesh;
  };
  // Each paved surface follows the same terrain triangles as the roads.
  function sheet(a,b,d,e,mat,offset,name){
    const nx=Math.ceil((b-a)/1.5),nz=Math.ceil((e-d)/1.5),p=[],uv=[],ix=[];
    for(let j=0;j<=nz;j++)for(let i=0;i<=nx;i++){
      const u=a+(b-a)*i/nx,v=d+(e-d)*j/nz,[wx,wz]=world(u,v);
      p.push(wx-ox,h(u,v)+offset,wz-oz);uv.push(u/4,v/4);
    }
    for(let j=0;j<nz;j++)for(let i=0;i<nx;i++){
      const k=j*(nx+1)+i;ix.push(k,k+nx+1,k+1,k+1,k+nx+1,k+nx+2);
    }
    const g=new T.BufferGeometry();g.setAttribute('position',new T.Float32BufferAttribute(p,3));
    g.setAttribute('uv',new T.Float32BufferAttribute(uv,2));g.setIndex(ix);g.computeVertexNormals();
    const mesh=add(g,mat,name);mesh.position.set(ox,0,oz);
  }
  for(const [a,b,d,e] of paved){
    const map=asphaltTexture?.clone();if(map){map.wrapS=map.wrapT=T.RepeatWrapping;map.needsUpdate=true;}
    sheet(a,b,d,e,new T.MeshStandardMaterial({color:map?0x777777:0x393b3c,map:map||null,roughness:.95,side:T.DoubleSide}),.045,'Carrefour · enrobé');
  }
  function line(a,b,d,e){
    sheet(a,b,d,e,new T.MeshStandardMaterial({color:0xd9d8d0,roughness:.9,side:T.DoubleSide}),.062,'Carrefour · marquage');
  }
  // An estimated row of parking spaces, not a reconstruction of actual bay count.
  for(let u=-27;u<=-12;u+=2.5)line(u,u+.10,-6.8,-1.8);
  line(-27,-11.9,-6.8,-6.7);
  const blocks=[];
  function box(u,v,y,w,height,d,color,name,collision=false,emissive=0){
    const [wx,wz]=world(u,v);
    const m=new T.MeshStandardMaterial({color,roughness:.65,metalness:.12,emissive,emissiveIntensity:emissive?.55:0});
    const mesh=add(new T.BoxGeometry(w,height,d),m,name,true);
    mesh.position.set(wx,y,wz);mesh.rotation.y=angle;
    if(collision)blocks.push([wx-ox,y,wz-oz,w,height,d,0,angle,0]);
    return mesh;
  }
  const roofY=Math.max(h(-6,-3),h(6,3),h(-6,3),h(6,-3))+4.35;
  box(0,0,roofY,12.5,.32,6.6,0xe6e5e0,'Station Carrefour · auvent',true);
  for(const v of [-3.23,3.23]){
    box(0,v,roofY-.03,12.55,.40,.16,0xeeeeeb,'Station · bandeau');
    box(0,v,roofY+.14,12.55,.10,.18,0x174e9c,'Station · liseré bleu');
    box(0,v,roofY-.17,12.55,.07,.18,0xc52c3b,'Station · liseré rouge');
  }
  for(const u of [-4.6,4.6]){
    const base=h(u,0)+.045;
    box(u,0,(base+roofY)/2,.28,roofY-base,.28,0xb7b9b8,'Station · poteau',true);
  }
  for(const u of [-2.7,2.7]){
    const y=h(u,0)+.045;
    box(u,0,y+.11,2.15,.22,1.05,0x96948f,'Station · îlot béton',true);
    box(u,0,y+.91,.78,1.55,.55,0xecebe6,'Station · distributeur',true);
    box(u,0,y+1.10,.80,.62,.57,0x263038,'Station · façade de pompe');
    for(const v of [-.30,.30]){
      box(u,v,y+1.22,.39,.19,.035,0x789b99,'Station · écran',false,0x345752);
      box(u+.24,v,y+.84,.10,.36,.065,0x222525,'Station · pistolet');
    }
    for(const v of [-1.6,1.6])line(u-.95,u+.95,v,v+.10);
  }
  for(const u of [-3.5,3.5])box(u,0,roofY-.23,2.4,.07,.22,0xfff6df,'Station · éclairage sous auvent',false,0xfff4dd);
  // Same collider pipeline used by existing roadside assets.
  tile.carrefourBlocks=blocks;
}
