// Cycle jour/nuit : soleil réel pour la BFC (≈ 47° N), nuit noire, phares allumés au crépuscule.
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const { Clock, sunAngles } = createRequire(import.meta.url)('../bfc/daynight.js');
const june = sunAngles(12, 172), december = sunAngles(12, 355);
assert(Math.abs(june.elevation - 66.4) < 1.5, `Midsummer noon sun ≈ 66° (${june.elevation.toFixed(1)})`);
assert(Math.abs(december.elevation - 19.6) < 1.5, `Midwinter noon sun ≈ 20° (${december.elevation.toFixed(1)})`);
assert(Math.abs(june.azimuth - 180) < 3, 'Noon sun due south');
const c = new Clock({ day: 355, mode: 'night' });
const night = c.state();
assert(night.night > .9 && night.headlights > .9 && night.sunIntensity === 0, 'Night: dark, headlights on');
c.mode = 'noon'; c.cycle();
assert(c.mode === 'sunset' && c.hour > 16 && c.hour < 17.2, `December sunset in BFC around 16 h 40 (${c.label})`);
const day = new Clock({ day: 172, hour: 14, mode: 'auto' }).state();
assert(day.day > .99 && day.headlights < .01, 'Afternoon in June: full daylight, headlights off');
const auto = new Clock({ hour: 23.9, day: 100, speed: 24 }); auto.update(60);
assert(auto.hour < 1 && auto.day === 101, 'The clock wraps to the next day');
console.log(`Sun at noon: ${june.elevation.toFixed(1)}° in June, ${december.elevation.toFixed(1)}° in December; December sunset ${c.label}.`);
