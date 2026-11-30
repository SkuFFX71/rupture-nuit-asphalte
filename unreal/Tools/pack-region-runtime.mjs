// Build compact, independently streamable 4 km regions from every original BFC tile.
// Runtime coordinates: east/north metres relative to parent tile, height in decimetres.
import fs from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {gunzipSync,deflateSync} from 'node:zlib';
import earcut from '../../bfc/vendor/earcut.js';
const root=fileURLToPath(new URL('../..',import.meta.url)),data=path.join(root,'bfc/data');
const args=process.argv.slice(2),arg=(k,d)=>args.includes(k)?args[args.indexOf(k)+1]:d;
const out=path.resolve(arg('--out',path.join(root,'unreal/Content/RuptureRegion')));
const cfg=JSON.parse(await fs.readFile(path.join(data,'manifest.json'))),bm=JSON.parse(await fs.readFile(path.join(data,'buildings/manifest.json')));
if(cfg.grid!==128||cfg.tileSize!==8000||cfg.scale!==4||bm.scale!==4)throw Error('Unexpected BFC source format');
const keys=arg('--tiles',Object.keys(cfg.tiles).join(',')).split(',');
if(new Set(keys).size!==keys.length||keys.some(k=>!Object.hasOwn(cfg.tiles,k)))throw Error('Invalid tiles');
await fs.mkdir(out,{recursive:true});
const summary={version:1,origin:[3277,-40012,190],sourceOrigin:cfg.origin,areaKm2:cfg.areaKm2,sourceTiles:keys.length,complete:keys.length===Object.keys(cfg.tiles).length,chunks:[],roads:0,buildings:0,sourceBuildings:0,roofFallbacks:0};
const read=async f=>gunzipSync(await fs.readFile(f));
const N=129,H=8+N*N*2;
function clip(ax,az,bx,bz,x0,z0){
 let lo=0,hi=1;const dx=bx-ax,dz=bz-az;
 for(const [p,q] of [[-dx,ax-x0],[dx,x0+4000-ax],[-dz,az-z0],[dz,z0+4000-az]]){
  if(p===0){if(q<0)return null;continue}
  const t=q/p;if(p<0)lo=Math.max(lo,t);else hi=Math.min(hi,t);if(lo>=hi)return null;
 }
 return [ax+dx*lo-x0,az+dz*lo-z0,ax+dx*hi-x0,az+dz*hi-z0];
}
for(const k of keys){
 const [tx,tz]=k.split('_').map(Number),raw=await read(path.join(data,'tiles',k+'.bin.gz'));
 const count=raw.readUInt32LE(4);if(raw.toString('ascii',0,4)!=='BFC1'||raw.length!==H+count*12||count!==cfg.tiles[k])throw Error('Bad road tile '+k);
 const chunks=Array.from({length:4},()=>({roads:[],buildings:[],faces:0}));
 for(let i=0;i<count;i++){
  const p=H+i*12,ax=raw.readUInt16LE(p)/4,az=raw.readUInt16LE(p+2)/4,bx=raw.readUInt16LE(p+4)/4,bz=raw.readUInt16LE(p+6)/4,meta=raw.readUInt32LE(p+8);
  if(ax===bx&&az===bz)continue;
  for(let q=0;q<4;q++){
   const x0=q%2*4000,z0=Math.floor(q/2)*4000,seg=clip(ax,az,bx,bz,x0,z0);
   if(seg)chunks[q].roads.push([...seg,meta]);
  }
 }
 if(bm.tiles[k]){
  const buf=await read(path.join(data,'buildings',k+'.bin.gz'));const n=buf.readUInt32LE(4);if(buf.toString('ascii',0,4)!=='BFCB'||n!==bm.tiles[k])throw Error('Bad buildings '+k);
  summary.sourceBuildings+=n;let p=8;
  for(let b=0;b<n;b++){
   const h=buf.readUInt16LE(p+8),type=buf[p+10],rise=buf[p+11]?buf[p+12]:0,rings=buf[p+13];p+=14;
   const pts=[],holes=[];let minX=Infinity,minZ=Infinity,maxX=-Infinity,maxZ=-Infinity;
   for(let r=0;r<rings;r++){
    const len=buf.readUInt16LE(p);p+=2;if(r)holes.push(pts.length/2);
    for(let j=0;j<len;j++,p+=4){const x=buf.readUInt16LE(p)/4-bm.pad,z=buf.readUInt16LE(p+2)/4-bm.pad;pts.push(x,z);minX=Math.min(minX,x);maxX=Math.max(maxX,x);minZ=Math.min(minZ,z);maxZ=Math.max(maxZ,z)}
   }
   if(pts.length<6||maxX-minX<.3||maxZ-minZ<.3)continue;
   const tri=earcut(pts,holes,2);if(!tri.length){summary.roofFallbacks++;continue;}
   const qx=Math.max(0,Math.min(1,Math.floor((minX+maxX)/8000))),qz=Math.max(0,Math.min(1,Math.floor((minZ+maxZ)/8000))),q=qx+2*qz;
   const npts=pts.length/2;if(npts>65535||tri.length>65535)throw Error('Building too complex');
   const rec=Buffer.alloc(10+holes.length*2+npts*4+tri.length*2);
   rec.writeUInt16LE(npts,0);rec.writeUInt16LE(tri.length,2);rec.writeUInt16LE(h,4);rec[6]=type;rec[7]=rise;rec.writeUInt16LE(holes.length,8);
   let pos=10;for(const v of holes){rec.writeUInt16LE(v,pos);pos+=2}
   for(let j=0;j<pts.length;j++){const v=Math.round((pts[j]-(j%2?qz:qx)*4000)*4);if(v<-32768||v>32767)throw Error('Building coordinates overflow');rec.writeInt16LE(v,pos);pos+=2}
   for(const v of tri){rec.writeUInt16LE(v,pos);pos+=2}
   chunks[q].buildings.push(rec);chunks[q].faces+=tri.length/3;
  }
  if(p!==buf.length)throw Error('Building bytes mismatch '+k);
 }
 for(let q=0;q<4;q++){
  const c=chunks[q],cx=tx*2+q%2,cz=tz*2+Math.floor(q/2),x0=q%2*64,z0=Math.floor(q/2)*64;
  const header=Buffer.alloc(16+65*65*2+c.roads.length*12);header.write('RUP1');header.writeUInt32LE(c.roads.length,4);header.writeUInt32LE(c.buildings.length,8);header.writeUInt32LE(64,12);
  for(let j=0;j<=64;j++)for(let i=0;i<=64;i++)header.writeInt16LE(raw.readInt16LE(8+((z0+j)*129+x0+i)*2),16+(j*65+i)*2);
  let p=16+65*65*2;for(const r of c.roads){for(let j=0;j<4;j++)header.writeUInt16LE(Math.max(0,Math.min(16000,Math.round(r[j]*4))),p+j*2);header.writeUInt32LE(r[4],p+8);p+=12}
  const unpacked=Buffer.concat([header,...c.buildings]),compressed=deflateSync(unpacked,{level:3}),prefix=Buffer.alloc(4);prefix.writeUInt32LE(unpacked.length);
  const name=cx+'_'+cz+'.rup';await fs.writeFile(path.join(out,name),Buffer.concat([prefix,compressed]));
  summary.chunks.push({x:cx,z:cz,roads:c.roads.length,buildings:c.buildings.length,roofTriangles:c.faces,bytes:compressed.length+4});
  summary.roads+=c.roads.length;summary.buildings+=c.buildings.length;
 }
 if(summary.chunks.length%200===0)console.log('Packed',summary.chunks.length/4,'/',keys.length,'tiles');
}
await fs.writeFile(path.join(out,'index.json'),JSON.stringify(summary));console.log('Regional runtime package',JSON.stringify({...summary,chunks:summary.chunks.length}));
