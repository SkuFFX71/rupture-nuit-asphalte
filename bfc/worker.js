import { readTile, buildTerrainMesh, gridHeight, localGridHeight, MapGen } from './mapgen.js?v=0.5.18-region';
import { buildBridgeDecks } from './bridge-decks.js?v=0.5.15-bridge';
import { unpackBuildings, buildingMesh, buildingChunks } from './building-mesh.js?v=0.5.23-world-engine';
import { buildWaterMesh } from './water.js?v=0.5.12';
import { renderedHeight } from './roadkit-layout.js?v=0.5.15-rc1';
import { unpackHedges } from './hedges.js?v=0.5.18-region';

async function bytesOf(url) {
  const response = await fetch(url);
  if (!response.ok) throw new Error(`Tuile indisponible (${response.status}).`);
  let bytes = await response.arrayBuffer();
  const magic = new Uint8Array(bytes, 0, Math.min(bytes.byteLength, 2));
  if (magic[0] === 0x1f && magic[1] === 0x8b) {
    bytes = await new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
  }
  return bytes;
}

function parcelRaster(bytes, tile, lod) {
  if (!bytes || bytes.byteLength !== tile.width * tile.height * 2) return null;
  const source=new Uint8Array(bytes);
  if (lod===1) return { ...tile, mask:source };
  const width=Math.ceil(tile.width/lod), height=Math.ceil(tile.height/lod);
  const mask=new Uint8Array(width*height*2), middle=Math.floor(lod/2);
  for(let z=0;z<height;z++){
    for(let x=0;x<width;x++){
      const i=(Math.min(tile.height-1,z*lod+middle)*tile.width+Math.min(tile.width-1,x*lod+middle))*2;
      const j=(z*width+x)*2;
      mask[j]=source[i];
      mask[j+1]=source[i+1];
    }
  }
  return { ...tile, width, height, cell:tile.cell*lod, mask };
}

function roadReliefWeights(roads, config, width, height, ox, oz, step, bridges) {
  const weights=new Float32Array(width*height);
  const endX=ox+(width-1)*step,endZ=oz+(height-1)*step;
  for(let i=0;i<roads.length;i+=5){
    const meta=roads[i+4],klass=meta&255,flags=meta>>>24;
    if(klass>7||((meta>>>16)&255)!==0||(flags&4)||bridges?.has(i/5))continue;
    const ax=roads[i]/config.scale,az=roads[i+1]/config.scale;
    const bx=roads[i+2]/config.scale,bz=roads[i+3]/config.scale;
    const dx=bx-ax,dz=bz-az,len2=dx*dx+dz*dz;
    if(!len2)continue;
    const half=((meta>>>8)&255)*.05;
    const inner=half+step*.8,outer=half+step*1.8;
    if(Math.max(ax,bx)+outer<ox||Math.min(ax,bx)-outer>endX||
       Math.max(az,bz)+outer<oz||Math.min(az,bz)-outer>endZ)continue;
    const count=Math.max(1,Math.ceil(Math.sqrt(len2)/step));
    for(let n=0;n<=count;n++){
      const px=ax+dx*n/count,pz=az+dz*n/count;
      const x0=Math.max(1,Math.ceil((px-outer-step*.5-ox)/step));
      const x1=Math.min(width-2,Math.floor((px+outer+step*.5-ox)/step));
      const z0=Math.max(1,Math.ceil((pz-outer-step*.5-oz)/step));
      const z1=Math.min(height-2,Math.floor((pz+outer+step*.5-oz)/step));
      for(let z=z0;z<=z1;z++)for(let x=x0;x<=x1;x++){
        const sx=ox+x*step-ax,sz=oz+z*step-az;
        const t=Math.max(0,Math.min(1,(sx*dx+sz*dz)/len2));
        const d=Math.hypot(sx-t*dx,sz-t*dz);
        const u=Math.max(0,Math.min(1,(outer-d)/(outer-inner)));
        const k=z*width+x;
        weights[k]=Math.max(weights[k],u*u*(3-2*u));
      }
    }
  }
  return weights;
}

function smoothRoadSamples(samples,width,height,weights,unit,passes,maxChange) {
  const original=Float64Array.from(samples);
  let src=original;
  for(let p=0;p<passes;p++){
    const next=src.slice();
    for(let z=1;z<height-1;z++)for(let x=1;x<width-1;x++){
      const k=z*width+x,w=weights[k];
      if(!w)continue;
      const center=src[k];
      // Symmetric kernel preserves planar slopes; limit the displacement from surveyed data.
      const avg=(4*(src[k-1]+src[k+1]+src[k-width]+src[k+width])+
        src[k-width-1]+src[k-width+1]+src[k+width-1]+src[k+width+1])/20;
      const delta=(avg-center)*w*.8;
      const limit=maxChange/unit;
      next[k]=Math.max(original[k]-limit,Math.min(original[k]+limit,center+delta));
    }
    src=next;
  }
  const integer=samples instanceof Int16Array;
  for(let k=0;k<samples.length;k++)samples[k]=integer?Math.round(src[k]):src[k];
}

function blendReliefEdges(detail, regionalHeight, coarseStep) {
  const {samples,width,height,origin,step}=detail;
  // Match the exact coarse triangulation at the high-resolution patch boundary.
  // Fade over one coarse cell so no vertical lip appears at the seam.
  for(let z=0;z<height;z++)for(let x=0;x<width;x++){
    const edge=Math.min(x,z,width-1-x,height-1-z)*step;
    if(edge>=coarseStep)continue;
    const t=edge/coarseStep,w=t*t*(3-2*t);
    const k=z*width+x,base=regionalHeight(origin[0]+x*step,origin[1]+z*step);
    samples[k]=base+(samples[k]-base)*w;
  }
}

function smoothRoadRelief(elevation, detail, roads, config, bridges) {
  const coarseStep=config.tileSize/config.grid,n=config.grid+1;
  smoothRoadSamples(elevation,n,n,roadReliefWeights(roads,config,n,n,0,0,coarseStep,bridges),.1,2,2);
  if(detail){
    const {samples,width,height,origin,step}=detail;
    smoothRoadSamples(samples,width,height,
      roadReliefWeights(roads,config,width,height,origin[0],origin[1],step,bridges),1,3,3);
    blendReliefEdges(detail,(x,z)=>gridHeight(elevation,config,x,z),coarseStep);
  }
}

self.onmessage = async ({ data: request }) => {
  const { id, x, z, lod, config, buildingConfig, hasRoadside, hasHedges, forestSide, remote, outside, boundary, revised, hasWater, osmWater, hasRoofs, hasRoadKit, hasTraffic, hasBridges, parcelTile, localGround, localRelief } = request;
  try {
    const remoteData = remote ? import('./neighbors.js').then(source=>source.buildNeighborTile(x,z,config)).catch(error=>{
      if(outside)throw error;
      return null;
    }) : null;
    const [bytes, footprintBytes, roadside, woods, extension, waterBytes, roofBytes, kitBytes, trafficBytes, bridgeBytes, parcelBytes, reliefBytes, hedgeBytes] = await Promise.all([
      outside ? null : bytesOf(new URL(`data/tiles/${x}_${z}.bin.gz${revised || x === 9 && z === 1 ? self.location.search : ''}`, self.location.href)),
      buildingConfig ? bytesOf(new URL(`data/buildings/${x}_${z}.bin.gz${revised ? self.location.search : ''}`, self.location.href)) : null,
      hasRoadside ? fetch(new URL(`data/roadside/${x}_${z}.json`, self.location.href))
        .then(response=>response.ok?response.json():null).catch(()=>null) : null,
      forestSide ? bytesOf(new URL(`data/forest/${x}_${z}.bin.gz${localGround||osmWater ? self.location.search : ''}`, self.location.href)).catch(()=>null) : null,
      remoteData,
      hasWater ? bytesOf(new URL(`data/water/${x}_${z}.json.gz${self.location.search}`, self.location.href)) : null,
      hasRoofs ? bytesOf(new URL(`data/roofs/${x}_${z}.json.gz${self.location.search}`, self.location.href)).catch(()=>null) : null,
      hasRoadKit ? bytesOf(new URL(`data/roadkit/${x}_${z}.json.gz${self.location.search}`, self.location.href)).catch(()=>null) : null,
      hasTraffic ? bytesOf(new URL(`data/traffic/${x}_${z}.json.gz${self.location.search}`, self.location.href)).catch(()=>null) : null,
      hasBridges ? bytesOf(new URL(`data/bridges/${x}_${z}.json.gz${self.location.search}`, self.location.href)).catch(()=>null) : null,
      parcelTile ? bytesOf(new URL(`data/parcels/${x}_${z}.bin.gz${self.location.search}`, self.location.href)).catch(()=>null) : null,
      localRelief ? bytesOf(new URL(localRelief.asset, self.location.href)).catch(()=>null) : null,
      hasHedges ? bytesOf(new URL(`data/hedges/${x}_${z}.bin.gz`,self.location.href)).catch(()=>null) : null,
    ]);
    const base = bytes ? readTile(bytes,config) : extension;
    const { elevation } = base;
    let roads = base.roads;
    if(bytes&&extension){
      const extra = [];
      const inside=(px,pz,ring)=>{
        let result=false;
        for(let i=0,j=ring.length-1;i<ring.length;j=i++){
          const [ax,az]=ring[i],[bx,bz]=ring[j];
          if((az>pz)!==(bz>pz)&&px<(bx-ax)*(pz-az)/(bz-az)+ax)result=!result;
        }
        return result;
      };
      const more=extension.roads;
      for(let i=0;i<more.length;i+=5){
        const cx=(more[i]+more[i+2])/(2*config.scale),cz=(more[i+1]+more[i+3])/(2*config.scale);
        if(!boundary?.some(ring=>inside(cx,cz,ring)))extra.push(...more.subarray(i,i+5));
      }
      roads=new Uint32Array(base.roads.length+extra.length);roads.set(base.roads);roads.set(extra,base.roads.length);
    }
    const detail=reliefBytes&&reliefBytes.byteLength===localRelief.width*localRelief.height*4
      ? {...localRelief,step:config.tileSize/config.grid/localRelief.divisions,samples:new Float32Array(reliefBytes)} : null;
    const height = (a,b) => localGridHeight(detail,a,b) ?? gridHeight(elevation, config, a,b);
    // Terrain, road meshes and physics all use the same corrected elevation samples.
    const profilesByRoad=bridgeBytes?new Map(JSON.parse(new TextDecoder().decode(bridgeBytes))):null;
    smoothRoadRelief(elevation,detail,roads,config,profilesByRoad);
    const terrain = buildTerrainMesh(height, config, x, z, lod, detail);
    const kit=kitBytes ? JSON.parse(new TextDecoder().decode(kitBytes)) : null;
    const motorway=kit?.lanes.length ? new Map(kit.lanes.map(row=>[row[0],row])) : null;
    const bridges=profilesByRoad?buildBridgeDecks(roads,height,config,profilesByRoad,motorway):null;
    const road = MapGen.buildRoadMesh(roads, height, config, lod, terrain, motorway, profilesByRoad);
    const profiles = roofBytes ? JSON.parse(new TextDecoder().decode(roofBytes)) : null;
    const buildings = footprintBytes ? unpackBuildings(footprintBytes, buildingConfig, x*config.tileSize,z*config.tileSize,height,profiles) : [];
    const detailed = new Set();
    const buildingDetails = [];
    for(const spec of buildingConfig?.models || []){
      const parts=buildings.filter(building=>spec.parts.includes(building.id));
      const anchor=buildings.find(building=>building.id===spec.anchor);
      if(!anchor||!parts.length)continue;
      for(const part of parts){detailed.add(part.id);part.customExterior=true;}
      buildingDetails.push({asset:spec.asset,blocks:spec.blocks,x:anchor.x,y:anchor.roofBase??anchor.y,z:anchor.z,
        geometry:buildingMesh(parts,x*config.tileSize,z*config.tileSize)});
    }
    const buildingParts=buildingChunks(buildings.filter(building=>!detailed.has(building.id)),x*config.tileSize,z*config.tileSize,lod);
    const forest = woods?.byteLength===forestSide**2 ? new Uint8Array(woods) : null;
    const water = waterBytes ? buildWaterMesh(JSON.parse(new TextDecoder().decode(waterBytes)),config.scale,
      localGround||detail||osmWater?renderedHeight(terrain,config,lod,height):height) : null;
    const hedges=unpackHedges(hedgeBytes,config.scale,height);
    const buffers = [elevation,roads,...Object.values(terrain),...Object.values(road),...Object.values(water||{})].map(a=>a.buffer);
    for(const part of buildingParts)buffers.push(...Object.values(part.geometry).map(a=>a.buffer));
    for(const detail of buildingDetails)buffers.push(...Object.values(detail.geometry).map(a=>a.buffer));
    if(bridges)buffers.push(...Object.values(bridges.asphalt).map(a=>a.buffer),bridges.frame.buffer,bridges.faces.buffer,
      ...bridges.spans.map(span=>span.points.buffer));
    if(forest)buffers.push(forest.buffer);
    if(detail)buffers.push(detail.samples.buffer);
    const parcels = parcelRaster(parcelBytes,parcelTile,lod);
    if(parcels)buffers.push(parcels.mask.buffer);
    const roadKit=kit&&{props:kit.props,signs:kit.signs,joints:kit.joints,zebras:kit.zebras,rails:kit.rails,lanes:kit.lanes.length};
    const traffic=trafficBytes ? JSON.parse(new TextDecoder().decode(trafficBytes)) : null;
    self.postMessage({ id, elevation, detail, roads, terrain, road, buildings, buildingParts, buildingDetails, roadside, hedges, forest, water, roadKit, traffic, bridges, parcels, remote:outside, extension:Boolean(extension) }, buffers);
  } catch (error) {
    self.postMessage({ id, error: error.message || String(error) });
  }
};
