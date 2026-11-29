import assert from 'node:assert/strict';
import fs from 'node:fs';
import { gunzipSync } from 'node:zlib';
import { gridHeight, localGridHeight, readTile } from '../bfc/mapgen.js';
import { indexBuildings, queryBuildings } from '../bfc/building-details.js';
import { unpackHedges } from '../bfc/hedges.js';

const data=new URL('../bfc/data/',import.meta.url);
const read=name=>fs.readFileSync(new URL(name,data));
const unzip=name=>Uint8Array.from(gunzipSync(read(name))).buffer;
const manifest=JSON.parse(read('manifest.json'));

for(const [tile,ground] of Object.entries(manifest.localGround)){
  const config=ground.relief;
  const detail={...config,step:manifest.tileSize/manifest.grid/config.divisions,
    samples:new Float32Array(unzip(config.asset.slice('data/'.length)))};
  const {elevation}=readTile(unzip(`tiles/${tile}.bin.gz`),manifest);
  assert.equal(detail.samples.length,detail.width*detail.height);
  for(let j=0;j<detail.height;j++)for(let i=0;i<detail.width;i++){
    assert(Number.isFinite(detail.samples[j*detail.width+i]),`${tile} finite relief`);
    if(i&&j&&i!==detail.width-1&&j!==detail.height-1)continue;
    const x=detail.origin[0]+i*detail.step,z=detail.origin[1]+j*detail.step;
    assert(Math.abs(localGridHeight(detail,x,z)-gridHeight(elevation,manifest,x,z))<.0001,`${tile} seamless border`);
  }
}

for(const tile of manifest.osmWaterTiles){
  const shapes=JSON.parse(new TextDecoder().decode(unzip(`water/${tile}.json.gz`)));
  assert.equal(shapes.length,manifest.waterTiles[tile]);
  for(const shape of shapes)for(const ring of shape){
    assert(ring.length>=3);
    assert(ring.every(([x,z])=>[x,z].every(t=>t>=0&&t<=manifest.tileSize*manifest.scale)),`${tile} water coordinates`);
  }
}

const hedges=JSON.parse(read('hedges/manifest.json')).tiles;
let count=0;
for(const [tile,expected] of Object.entries(hedges)){
  const raw=unzip(`hedges/${tile}.bin.gz`);
  assert.equal(raw.byteLength,expected*10);
  const rows=unpackHedges(raw,manifest.scale,()=>190);
  assert.equal(rows.length,expected);
  assert(rows.every(r=>r.length===9&&r.every(Number.isFinite)&&r[0]>=0&&r[0]<=manifest.tileSize&&r[2]>=0&&r[2]<=manifest.tileSize));
  count+=rows.length;
}

const across={x:128,z:128,w:20,d:20},other={x:1000,z:1000,w:4,d:4};
const queried=[];
queryBuildings(indexBuildings([across,other]),119,119,32,queried);
assert.deepEqual(queried,[across],'A footprint crossing bins is returned only once');
console.log(`${Object.keys(manifest.localGround).length} stitched relief tiles, ${manifest.osmWaterTiles.length} OSM water tiles, ${count} hedge segments.`);
