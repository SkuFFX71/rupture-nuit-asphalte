import {roofNormals} from './world-roof-shading.js?v=2.0';
import {selectBuildingMaterials} from './world-building-materials.js?v=1.4';
import {makeProfile} from './world-generation.js?v=1.1';
import { resolveFacade, inferFacade } from './world-facades.js?v=0.2';
import earcut from './vendor/earcut.js';

const WALLS = [[.57,.48,.38],[.63,.63,.57],[.53,.57,.58],[.47,.52,.53],[.50,.54,.55],
  [.64,.56,.45],[.58,.61,.54],[.43,.50,.55],[.56,.48,.38],[.60,.48,.45]];
const HOUSING=[[.57,.48,.38],[.66,.59,.46],[.50,.48,.43],[.55,.42,.31],[.62,.55,.49],[.49,.33,.25]];
const ROOFS=[[.33,.17,.11],[.23,.23,.22],[.37,.22,.16],[.26,.15,.10],[.31,.22,.17]];
// IGN LiDAR HD footprint and spire peak. The belfry section follows the Commons reference photographs.
const SAINT_MARTIN={id:'159850797056',x:3146.35,z:-39954.1,yaw:-.15,peak:15.35};

// The existing supermarket landmark anchors the pilot; other industrial buildings
// can opt in using industrialCladding once their classification is verified.
export function usesCorrugatedCladding(b) {
  if(b.industrialCladding===true||['127653708288','127654144512','127653701632'].includes(b.id))return true;
  const x=3550-b.x,z=-39770-b.z;
  if(b.w*b.d<80||Math.abs(x)>b.w*.5+2.5||Math.abs(z)>b.d*.5+2.5)return false;
  const a=b.polygon,n=b.rings[1]??a.length/2;
  let inside=false,gap=Infinity;
  for(let i=0,j=n-1;i<n;j=i++){
    const ax=a[2*j],az=a[2*j+1],dx=a[2*i]-ax,dz=a[2*i+1]-az;
    if((az>z)!==(az+dz>z)&&x<ax+(z-az)*dx/dz)inside=!inside;
    const t=Math.max(0,Math.min(1,((x-ax)*dx+(z-az)*dz)/(dx*dx+dz*dz||1)));
    gap=Math.min(gap,Math.hypot(x-ax-dx*t,z-az-dz*t));
  }
  return inside||gap<=2.5;
}

function inferredRoofRise(building) {
  const {polygon,type,h,rings}=building;
  if(type>1||rings.length!==1||polygon.length!==8||h<3||h>15)return 0;
  const lengths=[];
  for(let i=0;i<8;i+=2){
    const j=(i+2)%8,k=(i+4)%8;
    const x=polygon[j]-polygon[i],z=polygon[j+1]-polygon[i+1];
    const u=polygon[k]-polygon[j],v=polygon[k+1]-polygon[j+1];
    const length=Math.hypot(x,z),next=Math.hypot(u,v);
    if(length<3||Math.abs(x*u+z*v)>.23*length*next)return 0;
    lengths.push(length);
  }
  const short=Math.min(...lengths);
  return short>18||Math.max(...lengths)>50?0:Math.min(3,h*.32,short*.28);
}

export function unpackBuildings(raw, cfg, x0, z0, height, profiles) {
  const buildings = [], view = new DataView(raw);
  if (view.getUint32(0) !== 0x42464342) throw Error('Format de bâtiments inconnu.');
  const count = view.getUint32(4, true);
  let i = 8;
  for (let n = 0; n < count; n++) {
    const id = view.getBigUint64(i, true).toString();
    const h = .1 * view.getUint16(i+8,true), type = view.getUint8(i+10);
    const roof = view.getUint8(i+11) ? .1 * view.getUint8(i+12) : 0, ringCount = view.getUint8(i+13);
    i += 14;
    const points = [], rings = [];
    let left = Infinity, right = -Infinity, front = Infinity, back = -Infinity, high = -Infinity, low = Infinity;
    for (let r = 0; r < ringCount; r++) {
      const vertices = view.getUint16(i,true);
      i += 2;
      rings.push(points.length / 2);
      for (let v = 0; v < vertices; v++, i += 4) {
        const x = view.getUint16(i,true)/cfg.scale-cfg.pad;
        const z = view.getUint16(i+2,true)/cfg.scale-cfg.pad;
        points.push(x,z);
        left = Math.min(left,x);right = Math.max(right,x);front = Math.min(front,z);back = Math.max(back,z);
        const altitude = height(x,z);
        high = Math.max(high,altitude);low = Math.min(low,altitude);
      }
    }
    const w = right-left, d = back-front;
    if (w < .30 || d < .30 || points.length < 6) continue;
    const cx = (left + right)*.5, cz = (front + back)*.5;
    const roofFaces = earcut(points, rings.slice(1), 2);
    if (!roofFaces.length) continue;
    const polygon = points.map((p,j) => p - (j%2 ? cz : cx));
    const building={id,type,x:x0+cx,z:z0+cz,y:low-.35,h:high+h-low+.35,w,d,roof,polygon,rings,roofFaces};
    const protectedBuilding=id===SAINT_MARTIN.id||usesCorrugatedCladding(building)||(Array.isArray(cfg.models)?cfg.models:[]).some(spec=>spec.parts?.some(part=>String(part)===id));
    const auto=cfg.worldAuto===true||cfg.worldPreview===true;
    const nominal={...building,h:h+.35};
    const storedProfile=profiles?.[id];
    const generatedProfile=auto&&!protectedBuilding&&!storedProfile?makeProfile(nominal):null;
    const profile=storedProfile||generatedProfile;
    if(generatedProfile)building.worldGeneratedRoof=true;
    if(profile){
      const base=height(cx,cz), vertices=profile[1];
      let peak=0;
      for(let i=2;i<vertices.length;i+=3)peak=Math.max(peak,vertices[i]*.01);
      building.h=base+peak-building.y;
      building.roofBase=base;
      building.roofProfile=profile;
      if(id===SAINT_MARTIN.id){
        const {x,z,peak}=SAINT_MARTIN;
        building.belfry={...SAINT_MARTIN,ground:height(x-x0,z-z0)};
        building.h=Math.max(building.h,building.belfry.ground+peak-building.y);
      }
    }
    building.roofRise=profile?0:roof||inferredRoofRise(building);
    if(['127653708288','127654144512','127653701632'].includes(id))building.industrialCladding=true;
    if(!protectedBuilding&&!building.belfry){
      const explicit=profiles?.__facades?.[id];const spec=resolveFacade(explicit)?explicit:auto?inferFacade(nominal):null;if(resolveFacade(spec))building.worldFacade=spec;
    }
    buildings.push(building);
  }
  return buildings;
}

function rectangleRoof(building) {
  const v = building.polygon;
  if (v.length !== 8 || (building.roofRise??building.roof??0) < .5 || building.rings.length > 1) return null;
  const p = [[v[0],v[1]],[v[2],v[3]],[v[4],v[5]],[v[6],v[7]]];
  const a = Math.hypot(p[0][0]-p[1][0],p[0][1]-p[1][1]);
  const b = Math.hypot(p[1][0]-p[2][0],p[1][1]-p[2][1]);
  if (a < b) p.push(p.shift());
  const midpoint = (a,b) => [(a[0]+b[0])*.5,(a[1]+b[1])*.5];
  const left = midpoint(p[0],p[3]), right = midpoint(p[1],p[2]);
  return {p,left,right};
}

export function buildingMesh(buildings, x0, z0, simplified=false) {
  const positions = [], colors = [], normals = [], uv = [], indices = [], window = [], surfaceVariant=[];
  let rx=0,rz=0,ux=1,uz=0,wallStyle=1,materials={facade:1,roof:0,seed:0};
  const point = (x,z,y) => [x,y,z];
  const triangle = (a,b,c,color, roof, uvA=[0,0], uvB=[0,0], uvC=[0,0],smooth=null) => {
    const u = b.map((v,i)=>v-a[i]), v = c.map((v,i)=>v-a[i]);
    let nx=u[1]*v[2]-u[2]*v[1],ny=u[2]*v[0]-u[0]*v[2],nz=u[0]*v[1]-u[1]*v[0];
    if (roof && ny<0) { [b,c]=[c,b];[uvB,uvC]=[uvC,uvB];if(smooth)smooth=[smooth[0],smooth[2],smooth[1]];nx*=-1;ny*=-1;nz*=-1; }
    const h = Math.hypot(nx,ny,nz)||1;
    const off = positions.length/3;
    for (const [j,[p,tex]] of [[a,uvA],[b,uvB],[c,uvC]].entries()) {
      positions.push(...p);colors.push(...color);normals.push(...(smooth?.[j]??[nx/h,ny/h,nz/h]));
      if(roof){
        const x=p[0]-rx,z=p[2]-rz;
        uv.push((x*ux+z*uz)/2.45,(z*ux-x*uz)/2.40);
      }else uv.push(...tex);
      window.push(roof?0:wallStyle);surfaceVariant.push(roof?materials.roof:wallStyle===0?-1:materials.facade,materials.seed);
    }
    indices.push(off,off+1,off+2);
  };
  for (const b of buildings) {
    const {polygon,rings} = b;
    const x=b.x-x0, z=b.z-z0;
    rx=x;rz=z;
    const end=rings[1]??polygon.length/2;
    let length=0;
    for(let i=0;i<end;i++){
      const j=(i+1)%end;
      const px=polygon[2*j]-polygon[2*i],pz=polygon[2*j+1]-polygon[2*i+1];
      const edge=Math.hypot(px,pz);
      if(edge>length){length=edge;ux=px/edge;uz=pz/edge;}
    }
    const code=Number(b.id.slice(-7))||0;
    const palette=Math.floor(code/37)%HOUSING.length;
    const style=resolveFacade(b.worldFacade);
    const paint=style?.color||(b.type===0?HOUSING[palette]:WALLS[b.type]||WALLS[0]);
    const tone=.89+(code%90)/380;
    wallStyle=usesCorrugatedCladding(b)?3:style?.wall??(b.type===0&&palette===5?2:1);
    materials=selectBuildingMaterials(b,wallStyle,style);
    const roofColor=(style?.roof||(b.type<=1?ROOFS[Math.floor(code/19)%ROOFS.length]:[.33,.32,.29])).map(c=>c*(style?1:tone));
    const wallColor=(style?paint:wallStyle===3?[.67,.68,.69]:paint).map(channel=>channel*(style?1:tone));
    if(b.roofProfile){
      const [,coordinates,faces,walls]=b.roofProfile, top=[];
      const tower=b.belfry;
      const tx=tower?tower.x-x0:0,tz=tower?tower.z-z0:0;
      const stone=tower?[.68,.66,.58]:wallColor;
      const tiles=tower?[.25,.19,.15]:roofColor;
      if(tower)wallStyle=1;
      for(let i=0;i<coordinates.length;i+=3){
        const px=x+coordinates[i]*.001,pz=z+coordinates[i+1]*.001;
        let y=b.roofBase+coordinates[i+2]*.01;
        if(tower&&Math.hypot(px-tx,pz-tz)<3.8)y=Math.min(y,tower.ground+9.25);
        top.push([px,y,pz]);
      }
      const shading=b.roofProfile[0]!==0&&!tower?roofNormals(top,faces):null;
      for(let i=0;i<faces.length;i+=3){
        const a=top[faces[i]],c=top[faces[i+1]],d=top[faces[i+2]];
        triangle(a,c,d,tiles,true,[0,0],[0,0],[0,0],shading?.[i/3]??null);
      }
      for(let i=0;i<walls.length;i+=2){
        const e=top[walls[i]],c=top[walls[i+1]],a=point(e[0],e[2],b.y),d=point(c[0],c[2],b.y);
        const dx=c[0]-e[0],dz=c[2]-e[2],length=Math.hypot(dx,dz);
        const ue=((e[0]-x)*dx+(e[2]-z)*dz)/(length*3.5),uc=ue+length/3.5;
        const vc=(c[1]-b.y)/3.1,ve=(e[1]-b.y)/3.1;
        triangle(a,c,e,stone,false,[ue,0],[uc,vc],[ue,ve]);
        triangle(a,d,c,stone,false,[ue,0],[uc,0],[uc,vc]);
      }
      if(tower){
        const cos=Math.cos(tower.yaw),sin=Math.sin(tower.yaw);
        const ring=(half,y)=>[[-half,-half],[half,-half],[half,half],[-half,half]].map(([lx,lz])=>
          [tx+lx*cos-lz*sin,tower.ground+y,tz+lx*sin+lz*cos]);
        function mantle(lower,upper,color,roof=false){
          for(let i=0;i<4;i++){
            const j=(i+1)%4;
            triangle(lower[i],upper[i],upper[j],color,roof,[0,0],[0,1],[1,1]);
            triangle(lower[i],upper[j],lower[j],color,roof,[0,0],[1,1],[1,0]);
          }
        }
        wallStyle=0;
        mantle(ring(1.55,7.9),ring(1.55,10.95),[.11,.095,.075]);
        if(!simplified){
          for(let y=9.05;y<=10.88;y+=.25)mantle(ring(1.59,y),ring(1.60,y+.10),[.25,.21,.16]);
        }
        mantle(ring(1.80,10.98),ring(1.18,11.85),tiles,true);
        const crown=ring(1.18,11.85),peak=[tx,tower.ground+tower.peak,tz];
        for(let i=0;i<4;i++)triangle(crown[i],peak,crown[(i+1)%4],tiles,true);
      }
      continue;
    }
    const top=b.y+b.h;
    const gabled=simplified?null:rectangleRoof(b),wallTop=top-(gabled?(b.roofRise??b.roof):0);
    for (let r=0;r<rings.length;r++) {
      const start=rings[r], end=rings[r+1]||polygon.length/2;
      for (let i=start;i<end;i++) {
        const j=i+1===end?start:i+1;
        const ax=x+polygon[i*2],az=z+polygon[i*2+1],bx=x+polygon[j*2],bz=z+polygon[j*2+1];
        const a=point(ax,az,b.y), c=point(bx,bz,wallTop), d=point(bx,bz,b.y), e=point(ax,az,wallTop);
        const du=Math.hypot(ax-bx,az-bz)/3.5, dv=(wallTop-b.y)/3.1;
        triangle(a,e,c,wallColor,false,[0,0],[0,dv],[du,dv]);triangle(a,c,d,wallColor,false,[0,0],[du,dv],[du,0]);
      }
    }
    if (gabled) {
      const v=(p,y)=>point(x+p[0],z+p[1],y);
      const [a,c,d,e]=gabled.p.map(p=>v(p,wallTop)), l=v(gabled.left,top), r=v(gabled.right,top);
      triangle(a,c,r,roofColor,true);triangle(a,r,l,roofColor,true);triangle(e,d,r,roofColor,true);triangle(e,r,l,roofColor,true);
      triangle(a,l,e,paint,false);triangle(c,d,r,paint,false);
    } else {
      for(let i=0;i<b.roofFaces.length;i+=3){
        const [a,c,d]=b.roofFaces.slice(i,i+3).map(j=>point(x+polygon[j*2],z+polygon[j*2+1],top));
        triangle(a,c,d,roofColor,true);
      }
    }
  }
  return {positions:new Float32Array(positions),colors:new Float32Array(colors),normals:new Float32Array(normals),uv:new Float32Array(uv),window:new Float32Array(window),surfaceVariant:new Float32Array(surfaceVariant),indices:new Uint32Array(indices)};
}

export function buildingChunks(buildings, x0, z0, lod) {
  const cells=new Map(),size=lod===1?512:768;
  for(const b of buildings){
    const x=Math.floor((b.x-x0)/size),z=Math.floor((b.z-z0)/size);
    const key=`${x}_${z}`;
    if(!cells.has(key))cells.set(key,{x:x0+(x+.5)*size,z:z0+(z+.5)*size,buildings:[]});
    cells.get(key).buildings.push(b);
  }
  return [...cells.values()].map(cell=>({x:cell.x,z:cell.z,geometry:buildingMesh(cell.buildings,x0,z0,lod>1)}));
}
