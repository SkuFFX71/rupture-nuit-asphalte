import earcut from './vendor/earcut.js';

const WALLS = [[.57,.48,.38],[.63,.63,.57],[.53,.57,.58],[.47,.52,.53],[.50,.54,.55],
  [.64,.56,.45],[.58,.61,.54],[.43,.50,.55],[.56,.48,.38],[.60,.48,.45]];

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
    const profile=profiles?.[id];
    if(profile){
      const base=height(cx,cz), vertices=profile[1];
      let peak=0;
      for(let i=2;i<vertices.length;i+=3)peak=Math.max(peak,vertices[i]*.01);
      building.h=base+peak-building.y;
      building.roofBase=base;
      building.roofProfile=profile;
    }
    buildings.push(building);
  }
  return buildings;
}

function rectangleRoof(building) {
  const v = building.polygon;
  if (v.length !== 8 || building.roof < .5 || building.rings.length > 1) return null;
  const p = [[v[0],v[1]],[v[2],v[3]],[v[4],v[5]],[v[6],v[7]]];
  const a = Math.hypot(p[0][0]-p[1][0],p[0][1]-p[1][1]);
  const b = Math.hypot(p[1][0]-p[2][0],p[1][1]-p[2][1]);
  if (a < b) p.push(p.shift());
  const midpoint = (a,b) => [(a[0]+b[0])*.5,(a[1]+b[1])*.5];
  const left = midpoint(p[0],p[3]), right = midpoint(p[1],p[2]);
  return {p,left,right};
}

export function buildingMesh(buildings, x0, z0) {
  const positions = [], colors = [], normals = [], uv = [], indices = [], window = [];
  const point = (x,z,y) => [x,y,z];
  const triangle = (a,b,c,color, roof, uvA=[0,0], uvB=[0,0], uvC=[0,0]) => {
    const u = b.map((v,i)=>v-a[i]), v = c.map((v,i)=>v-a[i]);
    let nx=u[1]*v[2]-u[2]*v[1],ny=u[2]*v[0]-u[0]*v[2],nz=u[0]*v[1]-u[1]*v[0];
    if (roof && ny<0) { [b,c]=[c,b];[uvB,uvC]=[uvC,uvB];nx*=-1;ny*=-1;nz*=-1; }
    const h = Math.hypot(nx,ny,nz)||1;
    const off = positions.length/3;
    for (const [p,tex] of [[a,uvA],[b,uvB],[c,uvC]]) {
      positions.push(...p);colors.push(...color);normals.push(nx/h,ny/h,nz/h);uv.push(...tex);window.push(roof?0:1);
    }
    indices.push(off,off+1,off+2);
  };
  for (const b of buildings) {
    const {polygon,rings} = b;
    const x=b.x-x0, z=b.z-z0;
    const paint = WALLS[b.type] || WALLS[0], tone = .87 + (Number(b.id.slice(-4))%90)/380;
    const roofColor = (b.type <= 1 ? [.33,.17,.11] : [.33,.32,.29]).map(c=>c*tone);
    const wallColor=paint.map(channel=>channel*tone);
    if(b.roofProfile){
      const [,coordinates,faces,walls]=b.roofProfile, top=[];
      for(let i=0;i<coordinates.length;i+=3){
        top.push([x+coordinates[i]*.001,b.roofBase+coordinates[i+2]*.01,z+coordinates[i+1]*.001]);
      }
      for(let i=0;i<faces.length;i+=3){
        const a=top[faces[i]],c=top[faces[i+1]],d=top[faces[i+2]];
        triangle(a,c,d,roofColor,true);
      }
      for(let i=0;i<walls.length;i+=2){
        const e=top[walls[i]],c=top[walls[i+1]],a=point(e[0],e[2],b.y),d=point(c[0],c[2],b.y);
        const dx=c[0]-e[0],dz=c[2]-e[2],length=Math.hypot(dx,dz);
        const ue=((e[0]-x)*dx+(e[2]-z)*dz)/(length*3.5),uc=ue+length/3.5;
        const vc=(c[1]-b.y)/3.1,ve=(e[1]-b.y)/3.1;
        triangle(a,c,e,wallColor,false,[ue,0],[uc,vc],[ue,ve]);
        triangle(a,d,c,wallColor,false,[ue,0],[uc,0],[uc,vc]);
      }
      continue;
    }
    const top=b.y+b.h;
    const gabled=rectangleRoof(b),wallTop=top-(gabled?b.roof:0);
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
  return {positions:new Float32Array(positions),colors:new Float32Array(colors),normals:new Float32Array(normals),uv:new Float32Array(uv),window:new Float32Array(window),indices:new Uint32Array(indices)};
}
