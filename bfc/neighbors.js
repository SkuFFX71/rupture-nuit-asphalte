import Pbf from './vendor/pbf.js';
import {VectorTile} from './vendor/vector-tile.js';

const RAD=Math.PI/180, ECC=.0818191910428158, LAMBERT_N=.725607765, LAMBERT_C=11754255.426096, LAMBERT_Y=12655612.049876;
const ORIGIN_X=850000, ORIGIN_Z=6670000, OSM_Z=14, DEM_Z=11;
const mvtCache=new Map(), demCache=new Map();
let tilesUrl;

function geodetic(x,z){
  const X=x+ORIGIN_X-700000,Y=LAMBERT_Y-z-ORIGIN_Z;
  const lon=3+Math.atan2(X,Y)/LAMBERT_N/RAD;
  const absolute=(Math.hypot(X,Y)/LAMBERT_C)**(-1/LAMBERT_N);
  let phi=2*Math.atan(absolute)-Math.PI/2;
  for(let i=0;i<5;i++){
    const s=ECC*Math.sin(phi);
    phi=2*Math.atan(absolute*((1+s)/(1-s))**(ECC/2))-Math.PI/2;
  }
  return [lon,phi/RAD];
}

export function projected(lon,lat){
  const phi=lat*RAD,s=ECC*Math.sin(phi);
  const latIso=Math.log(Math.tan(Math.PI/4+phi/2)*((1-s)/(1+s))**(ECC/2));
  const r=LAMBERT_C*Math.exp(-LAMBERT_N*latIso), k=LAMBERT_N*(lon-3)*RAD;
  return [700000+r*Math.sin(k)-ORIGIN_X,LAMBERT_Y-r*Math.cos(k)-ORIGIN_Z];
}

function mercator(lon,lat,zoom){
  const scale=2**zoom;
  return [(lon+180)/360*scale,(1-Math.asinh(Math.tan(lat*RAD))/Math.PI)*scale/2];
}

function worldFromMercator(x,z,zoom){
  const size=2**zoom;
  return projected(x/size*360-180,Math.atan(Math.sinh(Math.PI*(1-2*z/size)))/RAD);
}

function cached(cache,key,build,lim){
  if(cache.has(key))return cache.get(key);
  const promise=build().catch(error=>{cache.delete(key);throw error;});
  cache.set(key,promise);
  if(cache.size>lim)cache.delete(cache.keys().next().value);
  return promise;
}

async function vectorTile(x,z){
  tilesUrl||=fetch('https://tiles.openfreemap.org/planet').then(r=>{
    if(!r.ok)throw Error('Le service OpenFreeMap est indisponible.');return r.json();
  }).then(meta=>meta.tiles[0]).catch(error=>{tilesUrl=null;throw error;});
  const url=(await tilesUrl).replace('{z}',OSM_Z).replace('{x}',x).replace('{y}',z);
  return cached(mvtCache,url,async()=>{
    const r=await fetch(url);
    if(r.status===204||r.status===404)return null;
    if(!r.ok)throw Error(`Données voisines indisponibles (${r.status}).`);
    return new VectorTile(new Pbf(new Uint8Array(await r.arrayBuffer())));
  },120);
}

function altitudeRaster(x,z){
  const key=`${x},${z}`;
  return cached(demCache,key,async()=>{
    const response=await fetch(`https://s3.amazonaws.com/elevation-tiles-prod/terrarium/${DEM_Z}/${x}/${z}.png`);
    if(!response.ok)throw Error(`Altitudes de la région indisponibles (${response.status}).`);
    const bitmap=await createImageBitmap(await response.blob());
    const ctx=new OffscreenCanvas(256,256).getContext('2d');
    ctx.drawImage(bitmap,0,0);bitmap.close();
    const rgb=ctx.getImageData(0,0,256,256).data;
    const sample=new Float32Array(65536);
    for(let i=0;i<sample.length;i++)sample[i]=rgb[i*4]*256+rgb[i*4+1]+rgb[i*4+2]/256-32768;
    return sample;
  },96);
}

function mercatorBox(x,z,span,zoom,pixel=false){
  const xs=[],zs=[];
  for(const px of [x,x+span])for(const pz of [z,z+span]){
    const [a,b]=mercator(...geodetic(px,pz),zoom);xs.push(a);zs.push(b);
  }
  const pad=pixel?1/256:0;
  return [Math.floor(Math.min(...xs)-pad),Math.floor(Math.min(...zs)-pad),Math.floor(Math.max(...xs)+pad),Math.floor(Math.max(...zs)+pad)];
}

function cells(l,t,r,b){
  const out=[];
  for(let z=t;z<=b;z++)for(let x=l;x<=r;x++)out.push([x,z]);
  return out;
}

async function loadRelief(x,z,config){
  const images=new Map();
  for(const [a,b,sample] of await Promise.all(cells(...mercatorBox(x,z,config.tileSize,DEM_Z,true)).map(async([a,b])=>[a,b,await altitudeRaster(a,b)])))images.set(`${a},${b}`,sample);
  const value=(i,j)=>images.get(`${Math.floor(i/256)},${Math.floor(j/256)}`)[(j%256)*256+i%256];
  const out=new Int16Array((config.grid+1)**2), delta=config.tileSize/config.grid;
  for(let j=0;j<=config.grid;j++)for(let i=0;i<=config.grid;i++){
    const merc=mercator(...geodetic(x+i*delta,z+j*delta),DEM_Z);
    const px=merc[0]*256-.5,pz=merc[1]*256-.5,a=Math.floor(px),b=Math.floor(pz),u=px-a,v=pz-b;
    out[j*(config.grid+1)+i]= Math.round(10*((1-v)*(value(a,b)*(1-u)+value(a+1,b)*u)+v*(value(a,b+1)*(1-u)+value(a+1,b+1)*u)));
  }
  return out;
}

function clip(ax,az,bx,bz,size){
  const dx=bx-ax,dz=bz-az;
  let entry=0,exit=1;
  for(const [direction, distance] of [[-dx,ax],[dx,size-ax],[-dz,az],[dz,size-az]]){
    if(!direction){if(distance<0)return null;continue;}
    const t=distance/direction;
    if(direction<0)entry=Math.max(entry,t);else exit=Math.min(exit,t);
    if(entry>=exit)return null;
  }
  return [ax+dx*entry,az+dz*entry,ax+dx*exit,az+dz*exit];
}

const CLASS={motorway:[0,100],trunk:[1,90],primary:[2,75],secondary:[3,68],tertiary:[4,59],minor:[5,48],
  residential:[6,50],service:[7,37],track:[8,33],path:[9,18],raceway:[7,60],busway:[7,45]};

async function loadRoads(x,z,config){
  const roads=[], seen=new Set(), assignments=await Promise.all(cells(...mercatorBox(x,z,config.tileSize,OSM_Z)).map(async([a,b])=>[a,b,await vectorTile(a,b)]));
  let total=0;
  for(const [tx,tz,raw] of assignments){
    const layer=raw?.layers?.transportation;
    if(!layer)continue;total+=layer.length;
    for(let i=0;i<layer.length;i++){
      const entry=layer.feature(i), p=entry.properties;
      const type=CLASS[p.subclass]||CLASS[p.class];
      if(!type||entry.type!==2)continue;
      const surface=p.surface==='unpaved'||p.class==='track'?1:0;
      const flags=p.brunnel==='bridge'?1:p.brunnel==='tunnel'?2:0;
      const tag=type[0]|(type[1]<<8)|(surface<<16)|(flags<<24);
      const transform=(a,b)=>{const [nx,nz]=worldFromMercator(tx+a/entry.extent,tz+b/entry.extent,OSM_Z);return [nx-x,nz-z];};
      for(const path of entry.loadGeometry()){
        for(let n=1;n<path.length;n++){
          const a=path[n-1],b=path[n];
          const source=clip(a.x,a.y,b.x,b.y,entry.extent);
          if(!source)continue;
          const segment=clip(...transform(source[0],source[1]),...transform(source[2],source[3]),config.tileSize);
          if(!segment)continue;
          const p=segment.map(value=>Math.max(0,Math.min(config.tileSize*config.scale,Math.round(value*config.scale))));
          if(p[0]===p[2]&&p[1]===p[3])continue;
          const key=p[0]<p[2]||(p[0]===p[2]&&p[1]<p[3])?p.join(':'):[p[2],p[3],p[0],p[1]].join(':');
          if(seen.has(key))continue;
          seen.add(key);roads.push(...p,tag);
        }
      }
    }
  }
  return {roads:new Uint32Array(roads),total};
}

export async function buildNeighborTile(tx,tz,config){
  const x=tx*config.tileSize,z=tz*config.tileSize;
  const [elevation,result]=await Promise.all([loadRelief(x,z,config),loadRoads(x,z,config)]);
  return {elevation,roads:result.roads};
}
