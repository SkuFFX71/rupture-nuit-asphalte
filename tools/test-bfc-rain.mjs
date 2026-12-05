// Météo BFC : la chaussée se mouille sous la pluie, sèche ensuite, et l'aquaplaning
// n'apparaît qu'avec une lame d'eau épaisse et à haute vitesse.
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const { Weather } = createRequire(import.meta.url)('../bfc/rain.js');
const table = { asphalt: 1, wet: .67, dirt: .6, grass: .45 };
const w = new Weather({ seed: 7, mode: 'rain' });
for (let t = 0; t < 600; t++) w.update(1);
assert(w.raining && w.wetness > .9, `Wet road after 10 min of rain (${w.wetness.toFixed(2)})`);
assert(w.water > 1, `Standing water after heavy rain (${w.water.toFixed(2)} mm)`);
const slow = w.gripFactor('asphalt', 50 / 3.6, table), fast = w.gripFactor('asphalt', 130 / 3.6, table);
assert(Math.abs(slow - table.wet) < .02, `Wet grip at 50 km/h (${slow.toFixed(2)})`);
assert(fast < slow * .75, `Aquaplaning at 130 km/h on a flooded road (${fast.toFixed(2)} vs ${slow.toFixed(2)})`);
assert(w.gripFactor('grass', 10, table) < table.grass, 'Wet grass is slipperier than dry grass');
console.log(`Heavy rain: grip ${slow.toFixed(2)} at 50 km/h, ${fast.toFixed(2)} at 130 km/h, ${w.water.toFixed(1)} mm of water.`);
w.setMode('auto'); w.target = 0; w.nextChange = 1e9;
let dryAfter = null;
for (let t = 1; t <= 3600; t++) { w.update(1); if (dryAfter === null && w.wetness < .08) dryAfter = t; }
assert(dryAfter !== null && dryAfter > 240 && dryAfter < 1800, `Road dries in a few minutes, not instantly (${dryAfter} s)`);
assert(Math.abs(w.gripFactor('asphalt', 130 / 3.6, table) - 1) < .02, 'Dry road: full grip, no aquaplaning');
console.log(`After the rain stops, the road is dry again after ${Math.round(dryAfter / 60)} min.`);
const auto = new Weather({ seed: 3, mode: 'auto' });let rainy = 0;
for (let t = 0; t < 4 * 3600; t++) { auto.update(1); if (auto.raining) rainy++; }
assert(rainy > .1 * 4 * 3600 && rainy < .6 * 4 * 3600, `Automatic weather alternates rain and dry spells (${(100 * rainy / 14400).toFixed(0)}% rain)`);
console.log(`Automatic weather: ${(100 * rainy / 14400).toFixed(0)}% of the time under rain over 4 h.`);
