import { readTile, cityTourTerrain, buildTerrainMesh, gridHeight, localGridHeight, MapGen } from './mapgen.js?v=0.5.18-region';
import { buildBridgeDecks } from './bridge-decks.js?v=0.5.15-bridge';
import { unpackBuildings, buildingMesh, buildingChunks } from './building-mesh.js?v=0.5.19-landmarks';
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
    const sample = detail ? height : cityTourTerrain(elevation, config);
    const terrain = buildTerrainMesh(sample, config, x, z, lod, detail);
    const kit=kitBytes ? JSON.parse(new TextDecoder().decode(kitBytes)) : null;
    const motorway=kit?.lanes.length ? new Map(kit.lanes.map(row=>[row[0],row])) : null;
    const profilesByRoad=bridgeBytes?new Map(JSON.parse(new TextDecoder().decode(bridgeBytes))):null;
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
