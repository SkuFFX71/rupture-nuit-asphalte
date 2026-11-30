// World Engine Studio: geometry helpers and portable glTF 2.0 binary export.
export function boxMesh(x,y,z,w,h,d,yaw=0,color=[.5,.5,.5]){
 const pts=[[-1,-1,-1],[1,-1,-1],[1,1,-1],[-1,1,-1],[-1,-1,1],[1,-1,1],[1,1,1],[-1,1,1]];
 const vertices=pts.flatMap(([a,b,c])=>[x+a*w/2*Math.cos(yaw)+c*d/2*Math.sin(yaw),y+b*h/2,z-a*w/2*Math.sin(yaw)+c*d/2*Math.cos(yaw)]);
 const indices=[0,2,1,0,3,2,4,5,6,4,6,7,0,4,7,0,7,3,1,2,6,1,6,5,0,1,5,0,5,4,3,7,6,3,6,2];return {vertices,indices,color};
}
export function propMeshes(kind,x,y,z,yaw=0){
 const out=[],c=Math.cos(yaw),s=Math.sin(yaw);
 const add=(a,b,d,w,h,l,color)=>out.push(boxMesh(x+a*c+d*s,y+b,z-a*s+d*c,w,h,l,yaw,color));
 if(kind==='tree'){add(0,1.4,0,.24,2.8,.24,[.26,.14,.08]);add(0,3.8,0,2.5,2.8,2.5,[.16,.33,.13]);add(.5,4.7,0,1.55,1.4,1.65,[.25,.43,.16]);}
 if(kind==='hedge')add(0,.65,0,1.1,1.3,3,[.18,.34,.12]);
 if(kind==='fence'){for(const a of [-1,0,1])add(a,.65,0,.10,1.3,.10,[.36,.27,.15]);for(const b of [.35,.95])add(0,b,0,2.1,.10,.08,[.41,.30,.18]);}
 if(kind==='bench'){add(0,.49,0,1.7,.12,.48,[.39,.24,.13]);add(0,.83,-.2,1.7,.38,.09,[.39,.24,.13]);for(const a of [-.65,.65])add(a,.22,0,.13,.44,.40,[.13,.14,.14]);}
 if(kind==='lamp'){add(0,2.1,0,.13,4.2,.13,[.21,.23,.24]);add(.24,4.15,0,.52,.14,.16,[.22,.23,.24]);add(.46,4.05,0,.28,.12,.22,[.95,.87,.61]);}
 if(kind==='bin'){add(0,.48,0,.46,.96,.46,[.17,.23,.17]);add(0,1,0,.53,.12,.53,[.11,.15,.11]);}
 if(kind==='garden'){add(0,.035,0,4,.07,3,[.20,.36,.13]);for(const a of [-1.25,0,1.25]){add(a,.18,0,.8,.25,2.3,[.32,.19,.09]);for(const z1 of [-.75,0,.75])add(a,.37,z1,.32,.28,.32,[.22,.45,.12]);}}
 if(kind==='sign'){add(0,.65,0,.1,1.3,.1,[.35,.35,.35]);add(0,1.6,0,1.5,.55,.09,[.14,.28,.48]);}
 return out;
}
export function roadDistance(x,z,roads){
 let best=Infinity;for(const [a,b,c,d,half] of roads){const dx=c-a,dz=d-b,t=Math.max(0,Math.min(1,((x-a)*dx+(z-b)*dz)/(dx*dx+dz*dz||1)));best=Math.min(best,Math.hypot(x-a-dx*t,z-b-dz*t)-half)}return best;
}
export function footprintDistance(x,z,buildings){
 let best=Infinity;for(const b of buildings){if(Math.abs(x-b.x)>b.w/2+15||Math.abs(z-b.z)>b.d/2+15)continue;const p=b.polygon,n=b.rings[1]??p.length/2;let inside=false,dist=Infinity;
 for(let i=0,j=n-1;i<n;j=i++){const ax=b.x+p[j*2],az=b.z+p[j*2+1],bx=b.x+p[i*2],bz=b.z+p[i*2+1],dx=bx-ax,dz=bz-az,t=Math.max(0,Math.min(1,((x-ax)*dx+(z-az)*dz)/(dx*dx+dz*dz||1)));if((az>z)!==(bz>z)&&x<ax+(z-az)*dx/dz)inside=!inside;dist=Math.min(dist,Math.hypot(x-ax-dx*t,z-az-dz*t));}best=Math.min(best,inside?-dist:dist);
 }return best;
}
export function candidateClear(x,z,roads,buildings,radius=2){return roadDistance(x,z,roads)>radius+1&&footprintDistance(x,z,buildings)>radius+1}
export function glb(meshes,metadata={}){
 const positions=[],colors=[],normals=[];for(const m of meshes){const p=m.vertices;for(let i=0;i<m.indices.length;i+=3){const ids=m.indices.slice(i,i+3),v=Array.from(ids,k=>[p[k*3],p[k*3+1],p[k*3+2]]);const u=v[1].map((x,j)=>x-v[0][j]),w=v[2].map((x,j)=>x-v[0][j]),n=[u[1]*w[2]-u[2]*w[1],u[2]*w[0]-u[0]*w[2],u[0]*w[1]-u[1]*w[0]],l=Math.hypot(...n);if(!l||!Number.isFinite(l))continue;for(let j=0;j<3;j++){positions.push(...v[j]);normals.push(...n.map(x=>x/l));colors.push(...(m.colors?Array.from(m.colors.slice(ids[j]*3,ids[j]*3+3)):m.color));}}}
 if(!positions.length||!positions.every(Number.isFinite)||!colors.every(Number.isFinite))throw Error('Géométrie vide ou invalide');
 const arrays=[new Float32Array(positions),new Float32Array(normals),new Float32Array(colors)],bounds=[0,1,2].map(k=>{let min=Infinity,max=-Infinity;for(let i=k;i<positions.length;i+=3){min=Math.min(min,positions[i]);max=Math.max(max,positions[i])}return [min,max]});
 let offset=0;const bufferViews=arrays.map(a=>{const v={buffer:0,byteOffset:offset,byteLength:a.byteLength,target:34962};offset+=a.byteLength;return v});
 const model={asset:{version:'2.0',generator:'Rupture World Engine Studio'},scene:0,scenes:[{nodes:[0],extras:metadata}],nodes:[{mesh:0}],meshes:[{primitives:[{attributes:{POSITION:0,NORMAL:1,COLOR_0:2},material:0}]}],materials:[{doubleSided:true,pbrMetallicRoughness:{baseColorFactor:[1,1,1,1],metallicFactor:0,roughnessFactor:.85}}],buffers:[{byteLength:offset}],bufferViews,accessors:arrays.map((a,i)=>({bufferView:i,componentType:5126,count:a.length/3,type:'VEC3',...(i===0?{min:bounds.map(b=>b[0]),max:bounds.map(b=>b[1])}:{})}))};
 // UTF-8 encoded JSON + aligned BIN, per glTF spec.
 const js=new TextEncoder().encode(JSON.stringify(model)),jp=(js.length+3)&~3,total=12+8+jp+8+offset,buf=new ArrayBuffer(total),view=new DataView(buf),bytes=new Uint8Array(buf);view.setUint32(0,0x46546c67,true);view.setUint32(4,2,true);view.setUint32(8,total,true);view.setUint32(12,jp,true);view.setUint32(16,0x4e4f534a,true);bytes.fill(32,20,20+jp);bytes.set(js,20);view.setUint32(20+jp,offset,true);view.setUint32(24+jp,0x004e4942,true);let at=28+jp;for(const a of arrays){bytes.set(new Uint8Array(a.buffer),at);at+=a.byteLength}return buf;
}
