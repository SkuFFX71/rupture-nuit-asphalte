// Police : la patrouille repère un excès de vitesse, poursuit en suivant les routes,
// arrête un joueur immobilisé, et perd la trace d'un joueur qui s'éloigne.
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const { buildGraph } = require('../bfc/traffic.js');
const { Police, route, nearestNode } = require('../bfc/police.js');
const meta = (kind, width) => kind | Math.round(width * 10) << 8;
// Quadrillage de rues (50 km/h) tous les 100 m sur 1,6 km.
const roads = [];
for (let a = -800; a <= 800; a += 100) for (let b = -800; b < 800; b += 100) { roads.push([a, b, a, b + 100, meta(5, 7)]); roads.push([b, a, b + 100, a, meta(5, 7)]); }
const graph = buildGraph((x, z, r, visit) => { for (const [ax, az, bx, bz, m] of roads) visit(ax, az, bx, bz, m); }, 0, 0, 3000);
const path = route(graph, nearestNode(graph, -300, -300), nearestNode(graph, 300, 300));
assert(path && path.length === 13, `Shortest route on the grid (${path?.length} nodes)`);
let seed = 4; const random = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
const events = [];
const police = new Police({ makeModel: () => null, removeModel: () => {}, roadHeight: () => 0, random,
  notify: t => events.push(t), onBusted: h => events.push('busted ' + h), onEscaped: h => events.push('escaped ' + h) });
const player = { x: 0, z: 0, heading: 0, speed: 0 };
police.update(.1, { graph, player });
assert.equal(police.units.length, 1, 'One patrol car on the network');
// La patrouille se rapproche : on la place à 60 m, puis le joueur roule à 110 km/h en zone 50.
const patrol = police.units[0]; patrol.x = 0; patrol.z = -60;
player.speed = 110 / 3.6;
for (let i = 0; i < 30; i++) police.update(.1, { graph, player });
assert(police.pursuit, 'Speeding seen by the patrol starts a pursuit');
assert(events.some(e => e.startsWith('Poursuite')), 'The player is told why');
// Le joueur s'arrête : les voitures de police arrivent au contact et l'arrêtent.
player.speed = 0;
for (let i = 0; i < 600 && !events.some(e => e.startsWith('busted')); i++) police.update(.05, { graph, player });
assert(events.some(e => e.startsWith('busted')), `A stopped player is busted (${events.join(' | ')})`);
assert(!police.pursuit && police.units.length === 0, 'Pursuit ends after the arrest');
// Nouvelle poursuite, puis le joueur s'enfuit loin à 200 km/h : il finit par s'échapper.
police.cooldown = 0; police.update(.1, { graph, player });
police.units[0].x = 0; police.units[0].z = -50; player.speed = 120 / 3.6;
for (let i = 0; i < 30; i++) police.update(.1, { graph, player });
assert(police.pursuit, 'Second pursuit started');
for (let i = 0; i < 400 && police.pursuit; i++) { player.z += 55 * .1; player.speed = 55; police.update(.1, { graph, player }); }
assert(events.some(e => e.startsWith('escaped')), `A fast player who gets far enough escapes (${events.slice(-3).join(' | ')})`);
console.log('Police: speeding spotted, pursuit along the roads, busted when stopped, escaped when far away.');
