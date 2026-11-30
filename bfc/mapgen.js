import {surfaceCode} from './world-roads.js?v=1.1';
import { Terrain } from './city-tour/terrain.js';
import { CityTourMath } from './city-tour/math.js';

const PALETTES = {
  grass: [.105, .168, .072], meadow: [.156, .218, .108], forest: [.083, .126, .063],
  dirt: [.262, .224, .147], rock: [.36, .358, .313],
};
const mix = CityTourMath.lerp;
const clamp = CityTourMath.clamp;
const length2D = CityTourMath.distanceBetweenPoints;

export function readTile(raw, config) {
  const view = new DataView(raw);
  if (view.byteLength < 8 || view.getUint32(0) !== 0x42464331) throw new Error('Format de tuile BFC inconnu.');
  const count = view.getUint32(4, true);
  const heightBytes = (config.grid + 1) ** 2 * 2;
  if (view.byteLength !== 8 + heightBytes + count * 12) throw new Error('La tuile est incomplète.');
  const elevation = new Int16Array(raw, 8, heightBytes / 2);
  const roads = new Uint32Array(count * 5);
  for (let i = 0; i < count; i++) {
    const off = 8 + heightBytes + i * 12, index = i * 5;
    for (let j = 0; j < 4; j++) roads[index + j] = view.getUint16(off + j * 2, true);
    roads[index + 4] = view.getUint32(off + 8, true);
  }
  return { elevation, roads };
}

export function cityTourTerrain(elevation, config) {
  const n = config.grid + 1;
  const coords = Array.from({ length: n }, (_, x) => Array.from({ length: n }, (_, z) => ({
    landHeight: elevation[z * n + x] * .1,
    waterHeight: 0,
  })));
  const terrain = Terrain(coords, config.tileSize / config.grid);
  const half = config.tileSize * .5;
  return (x, z) => terrain.landHeightAt(clamp(x, 0, config.tileSize) - half, clamp(z, 0, config.tileSize) - half);
}

export function gridHeight(samples, config, x, z) {
  const last = config.grid;
  const dx = clamp(x / config.tileSize * last, 0, last), dz = clamp(z / config.tileSize * last, 0, last);
  const a = Math.min(last - 1, Math.floor(dx)), b = Math.min(last - 1, Math.floor(dz));
  const offset = b * (last + 1) + a;
  const u = dx - a, w = dz - b;
  const east = samples[offset + 1], north = samples[offset + last + 1];
  const y = u + w <= 1 ? samples[offset] * (1 - u - w) + east * u + north * w
    : samples[offset + last + 2] * (u + w - 1) + east * (1 - w) + north * (1 - u);
  return y * .1;
}

export function localGridHeight(detail, x, z) {
  if(!detail)return;
  const {samples,width,height,origin,step}=detail;
  const dx=(x-origin[0])/step,dz=(z-origin[1])/step;
  if(dx<0||dz<0||dx>width-1||dz>height-1)return;
  const i=Math.min(width-2,Math.floor(dx)),j=Math.min(height-2,Math.floor(dz));
  const u=dx-i,v=dz-j,k=j*width+i;
  const east=samples[k+1],north=samples[k+width];
  return u+v<=1?samples[k]*(1-u-v)+east*u+north*v
    :samples[k+width+1]*(u+v-1)+east*(1-v)+north*(1-u);
}

function terrainTint(x, z, altitude, grade) {
  const patch = .48 + .2 * Math.sin(x * .0043 + z * .0031) + .21 * Math.cos(z * .0061 - x * .0029);
  const leaf = patch > .54 ? PALETTES.meadow : PALETTES.forest;
  const stone = clamp((grade - .12) * 2.1, 0, .86);
  const dry = clamp((altitude - 520) / 1200 + (patch - .4) * .27, 0, .47);
  return leaf.map((base, i) => mix(mix(base, PALETTES.dirt[i], dry), PALETTES.rock[i], stone));
}

export function buildTerrainMesh(height, config, tx, tz, lod, detail) {
  const positions = [], colors = [], normals = [], uv = [], indices = [];
  const saved = new Map();
  const { grid, tileSize } = config, spacing = tileSize / grid;
  const worldX = tx * tileSize, worldZ = tz * tileSize;
  const subdivisions=detail?.divisions??1;
  const patch=detail&&lod===1?[detail.origin[0]/spacing,detail.origin[1]/spacing,
    detail.origin[0]/spacing+(detail.width-1)/subdivisions,detail.origin[1]/spacing+(detail.height-1)/subdivisions]:null;
  function vertex(x, z) {
    const key = z * subdivisions * (grid * subdivisions + 1) + x * subdivisions;
    if (saved.has(key)) return saved.get(key);
    const px = x * spacing, pz = z * spacing, y = height(px, pz);
    const xa = Math.max(0, px - spacing), xb = Math.min(tileSize, px + spacing);
    const za = Math.max(0, pz - spacing), zb = Math.min(tileSize, pz + spacing);
    const gx = (height(xa, pz) - height(xb, pz)) / (xb - xa);
    const gz = (height(px, za) - height(px, zb)) / (zb - za);
    const len = Math.hypot(gx, 1, gz);
    const index = positions.length / 3;
    saved.set(key, index);
    positions.push(px, y, pz); normals.push(gx / len, 1 / len, gz / len);
    uv.push((worldX + px) * .071, (worldZ + pz) * .071);
    colors.push(...terrainTint(worldX + px, worldZ + pz, y, Math.hypot(gx, gz)));
    return index;
  }
  for (let z = 0; z < grid; z += lod) {
    for (let x = 0; x < grid; x += lod) {
      if(patch&&x>=patch[0]&&z>=patch[1]&&x+1<=patch[2]&&z+1<=patch[3]){
        const step=1/subdivisions;
        for(let j=0;j<subdivisions;j++)for(let i=0;i<subdivisions;i++){
          const a=x+i*step,b=z+j*step;
          const sw=vertex(a,b),nw=vertex(a,b+step),se=vertex(a+step,b),ne=vertex(a+step,b+step);
          indices.push(sw,nw,se,se,nw,ne);
        }
        continue;
      }
      const a = vertex(x, z), b = vertex(x, z + lod), c = vertex(x + lod, z + lod), d = vertex(x + lod, z);
      if (lod === 1 || (x > 0 && z > 0 && x + lod < grid && z + lod < grid)) {
        indices.push(a, b, d, d, b, c);
        continue;
      }
      // The boundary of every LOD uses the original samples, including edge vertices.
      const boundary = [a];
      if (x === 0) for (let k = 1; k < lod; k++) boundary.push(vertex(x, z + k));
      boundary.push(b);
      if (z + lod === grid) for (let k = 1; k < lod; k++) boundary.push(vertex(x + k, z + lod));
      boundary.push(c);
      if (x + lod === grid) for (let k = 1; k < lod; k++) boundary.push(vertex(x + lod, z + lod - k));
      boundary.push(d);
      if (z === 0) for (let k = 1; k < lod; k++) boundary.push(vertex(x + lod - k, z));
      const center = vertex(x + lod / 2, z + lod / 2);
      for (let i = 0; i < boundary.length; i++) indices.push(center, boundary[i], boundary[(i + 1) % boundary.length]);
    }
  }
  return { positions: new Float32Array(positions), normals: new Float32Array(normals), colors: new Float32Array(colors), uv: new Float32Array(uv), indices: new Uint32Array(indices) };
}

const COLORS = [[.41,.424,.438], [.44,.454,.461], [.43,.44,.445], [.41,.421,.43], [.39,.402,.414], [.36,.38,.395], [.35,.37,.386], [.32,.34,.357], [.33,.30,.248], [.35,.335,.292]];

export function roadWidth(meta) {
  const width = ((meta >>> 8) & 255) * .1;
  if ((meta & 255) > 7 || width < .5 || ((meta >>> 24) & 8)) return width;
  return width + Math.min(width * .14, 1.1);
}

function clipRoadPolygon(poly, signedDistance) {
  if (!poly.length) return poly;
  const result = [];
  let a = poly[poly.length - 1], da = signedDistance(a);
  for (const b of poly) {
    const db = signedDistance(b);
    if ((da >= 0) !== (db >= 0)) {
      const t = da / (da - db);
      result.push(a.map((v, i) => v + (b[i] - v) * t));
    }
    if (db >= 0) result.push(b);
    a = b; da = db;
  }
  return result;
}

export function buildRoadMesh(roads, hAt, config, lod = 1, ground = null, motorway = null, bridges = null) {
  const positions = [], colors = [], normals = [], uv = [], line = [], surfaceKinds=[], indices = [];
  const layout = [], marks = [];
  // Use exactly the triangles that the renderer draws, including the LOD border fans.
  const mesh = ground || buildTerrainMesh(hAt, config, 0, 0, lod);
  const { tileSize, grid } = config;
  const spacing = tileSize / grid * lod, n = Math.ceil(grid / lod);
  const cell = v => Math.max(0, Math.min(n - 1, Math.floor(v / spacing)));
  const bins = Array.from({length: n * n}, () => []);
  const p = mesh.positions;
  for (let k = 0; k < mesh.indices.length; k += 3) {
    const a = mesh.indices[k] * 3, b = mesh.indices[k + 1] * 3, c = mesh.indices[k + 2] * 3;
    const x = cell((p[a] + p[b] + p[c]) / 3), z = cell((p[a+2] + p[b+2] + p[c+2]) / 3);
    bins[z * n + x].push(k);
  }
  for (let i = 0; i < roads.length; i += 5) {
    if(bridges?.has(i/5))continue;
    const meta = roads[i + 4], klass = meta & 255, width = roadWidth(meta);
    if (klass > (lod === 4 ? 4 : lod === 2 ? 8 : 9)) continue;
    const [ax, az, bx, bz] = [roads[i], roads[i+1], roads[i+2], roads[i+3]].map(v => v / config.scale);
    const len = Math.hypot(bx-ax, bz-az);
    if (!len || width < .5) continue;
    const dx = (bx-ax)/len, dz = (bz-az)/len, w = width/2;
    const surface = surfaceCode(meta), flags = meta >>> 24;
    const shade = surface === 1 ? [.51,.423,.31] : surface === 2 ? [.37,.415,.262] : COLORS[klass];
    const paint = klass < 4 && surface === 0 && !(flags & 2) ? 1 : 0;
    const roadLayout=paint?motorway?.get(i/5):null;
    const lift=roadLayout?(roadLayout[7]?.093:.100):.09;
    const overlap = Math.min(.28*width, Math.max(.1,len*.13));
    const offset = (ax*dx+az*dz)%18;
    const along = v => (v[0]-ax)*dx+(v[2]-az)*dz;
    const lateral = v => (v[0]-ax)*dz-(v[2]-az)*dx;
    const point = (s,t) => [ax+dx*s+dz*t,0,az+dz*s-dx*t];
    const corners = [point(-overlap,-w),point(len+overlap,-w),point(len+overlap,w),point(-overlap,w)];
    const minX = Math.min(...corners.map(v=>v[0])), maxX = Math.max(...corners.map(v=>v[0]));
    const minZ = Math.min(...corners.map(v=>v[2])), maxZ = Math.max(...corners.map(v=>v[2]));
    function emit(poly, sampleOutside = false) {
      if (poly.length < 3) return;
      const start = positions.length/3;
      for (const v of poly) {
        const [x,y,z] = v;
        positions.push(x,(sampleOutside ? hAt(x,z) : y)+lift,z);
        normals.push(0,1,0); colors.push(...shade); line.push(paint);surfaceKinds.push(surface);
        uv.push(Math.max(0,Math.min(1,(lateral(v)/w+1)*.5)),(Math.max(0,Math.min(len,along(v)))+offset)/width);
        if(motorway){
          layout.push(roadLayout?.[1]||0,roadLayout?.[4]||0,roadLayout?.[5]||0,roadLayout?.[3]||1);
          marks.push(roadLayout ? roadLayout[2]+along(v)*roadLayout[3] : 0);
        }
      }
      for (let j=1;j+1<poly.length;j++) {
        const a=poly[0], b=poly[j], c=poly[j+1];
        const area=(b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]);
        if (area>1e-8) indices.push(start,start+j,start+j+1);
      }
    }
    for (let z=cell(minZ); z<=cell(maxZ); z++) for (let x=cell(minX); x<=cell(maxX); x++) {
      for (const k of bins[z*n+x]) {
        let poly = [0,1,2].map(j=>{
          const v=mesh.indices[k+j]*3;
          return [p[v],p[v+1],p[v+2]];
        });
        poly=clipRoadPolygon(poly,v=>along(v)+overlap);
        poly=clipRoadPolygon(poly,v=>len+overlap-along(v));
        poly=clipRoadPolygon(poly,v=>lateral(v)+w);
        poly=clipRoadPolygon(poly,v=>w-lateral(v));
        emit(poly);
      }
    }
    // Preserve the original overlap at tile boundaries. The neighbouring tile
    // provides the exact drape for its own road segments once loaded.
    if (minX<0 || maxX>tileSize || minZ<0 || maxZ>tileSize) {
      const pieces=Math.max(1,Math.ceil(len/(lod===1?13:24)));
      for(let j=0;j<pieces;j++){
        const s0=j===0?-overlap:len*j/pieces, s1=j===pieces-1?len+overlap:len*(j+1)/pieces;
        const quad=[point(s0,-w),point(s1,-w),point(s1,w),point(s0,w)];
        let middle=quad;
        emit(clipRoadPolygon(middle,v=>-v[0]),true);
        middle=clipRoadPolygon(middle,v=>v[0]);
        emit(clipRoadPolygon(middle,v=>v[0]-tileSize),true);
        middle=clipRoadPolygon(middle,v=>tileSize-v[0]);
        emit(clipRoadPolygon(middle,v=>-v[2]),true);
        middle=clipRoadPolygon(middle,v=>v[2]);
        emit(clipRoadPolygon(middle,v=>v[2]-tileSize),true);
      }
    }
  }
  const result={positions:new Float32Array(positions),normals:new Float32Array(normals),colors:new Float32Array(colors),uv:new Float32Array(uv),line:new Float32Array(line),surface:new Float32Array(surfaceKinds),indices:new Uint32Array(indices)};
  if(motorway){result.roadLayout=new Float32Array(layout);result.roadDistance=new Float32Array(marks);}
  return result;
}

const BIN = 256;
const key = (x, z) => `${x},${z}`;
export function makeRoadIndex(roads, config) {
  const cells = new Map();
  for (let i = 0; i < roads.length; i += 5) {
    const xs = [roads[i], roads[i + 2]].map(x => Math.floor(x / config.scale / BIN));
    const zs = [roads[i + 1], roads[i + 3]].map(z => Math.floor(z / config.scale / BIN));
    for (let z = Math.min(...zs); z <= Math.max(...zs); z++) {
      for (let x = Math.min(...xs); x <= Math.max(...xs); x++) {
        const id = key(x, z);
        if (!cells.has(id)) cells.set(id, []);
        cells.get(id).push(i);
      }
    }
  }
  return cells;
}

export function roadOffsets(tile, x, z, radius) {
  const result = new Set();
  for (let j = Math.floor((z - radius) / BIN); j <= Math.floor((z + radius) / BIN); j++) {
    for (let i = Math.floor((x - radius) / BIN); i <= Math.floor((x + radius) / BIN); i++) {
      for (const index of tile.roadIndex.get(key(i, j)) || []) result.add(index);
    }
  }
  return result;
}

export async function generate(base) {
  const url = new URL('data/manifest.json?v=0.5.21', base);
  const reply = await fetch(url);
  if (!reply.ok) throw new Error(`Données régionales indisponibles (${reply.status}).`);
  return reply.json();
}

export const MapGen = { generate, buildRoadMesh };
