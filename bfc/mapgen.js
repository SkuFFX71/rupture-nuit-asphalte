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

function terrainTint(x, z, altitude, grade) {
  const patch = .48 + .2 * Math.sin(x * .0043 + z * .0031) + .21 * Math.cos(z * .0061 - x * .0029);
  const leaf = patch > .54 ? PALETTES.meadow : PALETTES.forest;
  const stone = clamp((grade - .12) * 2.1, 0, .86);
  const dry = clamp((altitude - 520) / 1200 + (patch - .4) * .27, 0, .47);
  return leaf.map((base, i) => mix(mix(base, PALETTES.dirt[i], dry), PALETTES.rock[i], stone));
}

export function buildTerrainMesh(height, config, tx, tz, lod) {
  const positions = [], colors = [], normals = [], uv = [], indices = [];
  const saved = new Map();
  const { grid, tileSize } = config, spacing = tileSize / grid;
  const worldX = tx * tileSize, worldZ = tz * tileSize;
  function vertex(x, z) {
    const key = z * (2 * grid + 1) + x;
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

export function buildRoadMesh(roads, hAt, config, lod = 1) {
  const positions = [], colors = [], normals = [], uv = [], line = [], indices = [];
  for (let i = 0; i < roads.length; i += 5) {
    const meta = roads[i + 4], klass = meta & 255, width = roadWidth(meta);
    if (klass > (lod === 4 ? 4 : lod === 2 ? 8 : 9)) continue;
    const [ax, az, bx, bz] = [roads[i], roads[i + 1], roads[i + 2], roads[i + 3]].map(p => p / config.scale);
    const surface = (meta >>> 16) & 255, flags = meta >>> 24;
    const len = length2D(ax, az, bx, bz);
    if (!len || width < .5) continue;
    const dx = (bx - ax) / len, dz = (bz - az) / len;
    const count = Math.ceil(len / (lod === 1 ? 13 : 24));
    const w = width * .5, start = positions.length / 3;
    const shade = surface === 1 ? [.51, .423, .31] : surface === 2 ? [.37,.415,.262] : COLORS[klass];
    const paint = klass < 4 && surface === 0 && !(flags & 2) ? 1 : 0;
    const endOverlap = Math.min(.28 * width, Math.max(.1, len * .13));
    for (let step = 0; step <= count; step++) {
      const run = step / count;
      const drift = step === 0 ? -endOverlap : step === count ? endOverlap : 0;
      const x = mix(ax, bx, run) + drift * dx, z = mix(az, bz, run) + drift * dz;
      for (const side of [-1, 1]) {
        const px = x + dz * w * side, pz = z - dx * w * side;
        positions.push(px, hAt(px, pz) + .09, pz); normals.push(0, 1, 0);
        colors.push(...shade); line.push(paint);
        uv.push(side < 0 ? 0 : 1, (len * run + (ax * dx + az * dz) % 18) / width);
      }
      if (step > 0) {
        const j = start + step * 2;
        indices.push(j - 2, j, j - 1, j - 1, j, j + 1);
      }
    }
  }
  return { positions: new Float32Array(positions), normals: new Float32Array(normals), colors: new Float32Array(colors), uv: new Float32Array(uv), line: new Float32Array(line), indices: new Uint32Array(indices) };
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
  const url = new URL('data/manifest.json?v=0.5.11', base);
  const reply = await fetch(url);
  if (!reply.ok) throw new Error(`Données régionales indisponibles (${reply.status}).`);
  return reply.json();
}

export const MapGen = { generate, buildRoadMesh };
