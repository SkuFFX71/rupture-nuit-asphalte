// Actual OSM polygons clipped to regional tiles. No invented parking bays.
import {gridHeight,localGridHeight} from './mapgen.js?v=0.5.21';
import {renderedHeight} from './roadkit-layout.js?v=0.5.15-rc1';
const styles={parking:0x505051,parking_space:0x666666,parking_gravel:0x8c8271,football:0x557044,pitch:0x727975};
const inRing=(ring,x,z)=>{
 let b=false;for(let i=0,j=ring.length-1;i<ring.length;j=i++){
  const [a,c]=ring[i],[d,e]=ring[j];
  if((c>z)!==(e>z)&&x<(d-a)*(z-c)/(e-c)+a)b=!b;
 }return b;
};
const contains=(rings,x,z)=>inRing(rings[0],x,z)&&!rings.slice(1).some(r=>inRing(r,x,z));
function pilot(x,z){
 return Math.hypot(x-3565,z+39750)<75||Math.hypot(x-3250,z+39985)<65;
}
export function mappedPaved(tile,x,z){
 if(!tile?.publicSurfaces)return false;
 const a=x-tile.originX,b=z-tile.originZ;
 if(pilot(x,z))return false;
 return tile.publicSurfaces.some(([kind,,rings])=>(kind==='parking'||kind==='parking_space')&&contains(rings,a,b));
}
export function drawPublicSurfaces(region,tile){
 if(tile.lod>2||!tile.publicSurfaces?.length)return;
 const T=region.THREE,ox=tile.originX,oz=tile.originZ;
 const h=renderedHeight(tile.terrain,region.config,tile.lod,
  (x,z)=>localGridHeight(tile.detail,x,z)??gridHeight(tile.elevation,region.config,x,z));
 const groups=new Map();
 function push(kind,a,b,c,depth=0){
  if(!groups.has(kind))groups.set(kind,[]);
  const dst=groups.get(kind),distance=(p,q)=>Math.hypot(p[0]-q[0],p[1]-q[1]);
  if(depth<7&&Math.max(distance(a,b),distance(b,c),distance(c,a))>5){
   const mid=(p,q)=>[(p[0]+q[0])/2,(p[1]+q[1])/2],ab=mid(a,b),bc=mid(b,c),ca=mid(c,a);
   push(kind,a,ab,ca,depth+1);push(kind,ab,b,bc,depth+1);push(kind,ca,bc,c,depth+1);push(kind,ab,bc,ca,depth+1);return;
  }
  for(const [x,z] of [a,b,c])dst.push(x,h(x,z)+(kind==='parking_space'?.092:.065),z);
 }
 for(const [kind,,rings] of tile.publicSurfaces){
  if(!Object.hasOwn(styles,kind)||!rings?.[0]?.length)continue;
  if(rings[0].some(([x,z])=>pilot(x+ox,z+oz)))continue;
  const flattened=rings.flat(),contour=rings[0].map(p=>new T.Vector2(...p)),holes=rings.slice(1).map(r=>r.map(p=>new T.Vector2(...p)));
  for(const [a,b,c] of T.ShapeUtils.triangulateShape(contour,holes))push(kind,flattened[a],flattened[b],flattened[c]);
 }
 for(const [kind,p] of groups){
  if(!p.length)continue;
  const g=new T.BufferGeometry();g.setAttribute('position',new T.Float32BufferAttribute(p,3));g.computeVertexNormals();
  const mat=new T.MeshStandardMaterial({color:styles[kind],roughness:.96,side:T.DoubleSide});
  mat.userData.localRoadside=true;
  const mesh=new T.Mesh(g,mat);mesh.position.set(ox,0,oz);mesh.name='OSM · '+kind;mesh.receiveShadow=true;
  region.scene.add(mesh);tile.meshes.push(mesh);
 }
}
