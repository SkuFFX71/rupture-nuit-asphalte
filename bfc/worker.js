import { readTile, cityTourTerrain, buildTerrainMesh, gridHeight, MapGen } from './mapgen.js';

self.onmessage = async ({ data: request }) => {
  const { id, x, z, lod, config } = request;
  try {
    const response = await fetch(new URL(`data/tiles/${x}_${z}.bin.gz`, self.location.href));
    if (!response.ok) throw new Error(`Tuile ${x}, ${z} introuvable (${response.status}).`);
    let bytes = await response.arrayBuffer();
    const magic = new Uint8Array(bytes, 0, Math.min(bytes.byteLength, 2));
    if (magic[0] === 0x1f && magic[1] === 0x8b) {
      const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'));
      bytes = await new Response(stream).arrayBuffer();
    }
    const { elevation, roads } = readTile(bytes, config);
    const sample = cityTourTerrain(elevation, config);
    const terrain = buildTerrainMesh(sample, config, x, z, lod);
    const road = MapGen.buildRoadMesh(roads, (a, b) => gridHeight(elevation, config, a, b), config, lod);
    const buffers = [elevation, roads, ...Object.values(terrain), ...Object.values(road)].map(a => a.buffer);
    self.postMessage({ id, elevation, roads, terrain, road }, buffers);
  } catch (error) {
    self.postMessage({ id, error: error.message || String(error) });
  }
};
