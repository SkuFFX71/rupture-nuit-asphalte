// Circulation civile : conduite à droite, sens unique sur autoroute, distance de sécurité derrière le joueur.
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const { Traffic, buildGraph } = createRequire(import.meta.url)('../bfc/traffic.js');
const meta = (kind, width, surface = 0, flags = 0) => kind | Math.round(width * 10) << 8 | surface << 16 | flags << 24;
// Route nord-sud de 2 km (rue à double sens) et une autoroute est-ouest à sens unique.
const roads = [];
for (let z = -1000; z < 1000; z += 50) roads.push([0, z, 0, z + 50, meta(5, 7)]);
for (let x = -1000; x < 1000; x += 100) roads.push([x, 600, x + 100, 600, meta(0, 10)]);
roads.push([10, 0, 30, 0, meta(5, 6, 1)]); // chemin en terre : ignoré
const eachRoad = (x, z, r, visit) => { for (const [ax, az, bx, bz, m] of roads) visit(ax, az, bx, bz, m); };
const g = buildGraph(eachRoad, 0, 0, 2000);
assert(g.edges.every(e => e.kind !== 5 || e.reverse), 'Two-way streets have both directions');
assert(g.edges.filter(e => e.kind === 0).every(e => e.to.x > e.from.x && !e.reverse), 'Motorway carriageway is one-way, in the mapped direction');
assert(!g.edges.some(e => Math.abs(e.from.z) < 1 && e.from.x >= 10), 'Unpaved roads carry no traffic');
let seed = 5; const random = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
const t = new Traffic({ eachRoad, roadHeight: () => 0, makeModel: () => null, removeModel: () => {}, specs: [{}], random });
const player = { x: 0, z: 0, heading: 0, speed: 0 };
for (let i = 0; i < 60 * 40; i++) t.update(1 / 60, { player, density: 10 });
assert(t.cars.length >= 6, `Cars spawned around the player (${t.cars.length})`);
for (const car of t.cars) {
  const e = car.edge, hx = (e.to.x - e.from.x) / e.length, hz = (e.to.z - e.from.z) / e.length;
  const side = (car.x - e.from.x) * hz - (car.z - e.from.z) * hx; // > 0 : à droite du sens de marche (repère est/nord)
  assert(side > .8, `Car drives on the right (offset ${side.toFixed(2)} m)`);
  assert(car.speed <= e.limit * 1.12 + .5, `Car respects the speed limit (${(car.speed * 3.6).toFixed(0)} km/h)`);
}
// Le joueur arrêté au milieu de la rue : les voitures qui arrivent doivent s'arrêter derrière lui.
const minGap = Math.min(...t.cars.map(c => Math.hypot(c.x - player.x, c.z - player.z)));
assert(minGap > 3, `No car drives through the stopped player (closest ${minGap.toFixed(1)} m)`);
console.log(`Traffic: ${t.cars.length} cars, all on the right and within limits; closest car ${minGap.toFixed(1)} m from the stopped player.`);

// Feu rouge à 200 m au nord sur la rue : les voitures qui montent vers le nord s'arrêtent devant.
{
  let s2 = 9; const rnd = () => (s2 = (s2 * 16807) % 2147483647) / 2147483647;
  let colour = 0;
  const light = { x: 1.75, z: 200, yaw: Math.PI, junction: 0, phase: 0, count: 2 };
  const t2 = new Traffic({ eachRoad, roadHeight: () => 0, makeModel: () => null, removeModel: () => {}, specs: [{}], random: rnd,
    signals: () => [light], aspect: () => colour, clock: () => 0 });
  const far = { x: 0, z: -150, heading: 0, speed: 0 };
  // Une voiture placée sur la voie montante, 120 m avant le feu.
  t2.update(1 / 60, { player: far, density: 0 });
  const edge = t2.graph.edges.find(e => e.kind === 5 && e.from.z === 50 && e.to.z === 100);
  const car = { edge, t: 30, speed: 12, spec: {}, model: null, stopped: 0, x: 0, z: 0, yaw: 0, wheelAngle: 0, desire: 1 };
  edge.cars++; t2.cars.push(car); t2.place(car);
  for (let i = 0; i < 60 * 40; i++) t2.update(1 / 60, { player: far, density: 1 });
  assert(car.z < light.z - .5 && car.z > light.z - 12 && car.speed < .3, `Car stops at the red light (z ${car.z.toFixed(1)}, ${car.speed.toFixed(2)} m/s)`);
  colour = 2;
  for (let i = 0; i < 60 * 10; i++) t2.update(1 / 60, { player: far, density: 1 });
  assert(car.z > light.z + 20, 'Car moves off when the light turns green');
  console.log('Traffic light: stops at red, moves off at green.');
}
