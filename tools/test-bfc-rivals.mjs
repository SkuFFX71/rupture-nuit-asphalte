// Rivaux de la carrière : conduite réaliste (freinage avant les virages, vitesse limitée en courbe)
// et même temps de course que l'ancien modèle, pour ne pas changer la difficulté.
import fs from 'node:fs';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const D = createRequire(import.meta.url)('../bfc/rival-driver.js');
const races = JSON.parse(fs.readFileSync(new URL('../bfc/data/career-races.json', import.meta.url)));
const spec = { hp: 343, mass: 1570, grip: 1.02, dragArea: .70 };
for (const race of races.slice(0, 6)) {
  const pts = race.points.map(([x, z]) => ({ x, z })), off = [0];
  for (let i = 1; i < pts.length; i++) off.push(off[i - 1] + Math.hypot(pts[i].x - pts[i - 1].x, pts[i].z - pts[i - 1].z));
  const length = off.at(-1);
  const sample = d => { d = Math.min(Math.max(d, 0), length); let lo = 0, hi = off.length - 1; while (hi - lo > 1) { const m = (hi + lo) >> 1; if (off[m] <= d) lo = m; else hi = m; }
    const a = pts[lo], b = pts[hi]; return { angle: Math.atan2(b.x - a.x, b.z - a.z) }; };
  const pace = (race.pace || 120) / 3.6;
  const driver = D.create(sample, length, spec, pace, -5);
  const t = D.finishTime(driver.profile, driver.car, driver.skill, length, -5);
  assert(Math.abs(t - driver.goal) / driver.goal < .02, `${race.id}: same race time as before (${t.toFixed(1)} vs ${driver.goal.toFixed(1)} s)`);
  // Dans le virage le plus serré, la vitesse est limitée par l'adhérence : v ≤ √(μ g / k).
  let tight = 0; driver.curvature.forEach((k, i) => { if (k > driver.curvature[tight]) tight = i; });
  const limit = Math.sqrt(driver.car.grip * driver.skill * 9.81 / driver.curvature[tight]);
  assert(driver.profile[tight] <= limit + .01, `${race.id}: corner speed within grip`);
  // Freinage anticipé : la vitesse cible commence à baisser avant le virage serré.
  if (tight > 6 && driver.profile[tight] < driver.cap - .01) assert(driver.profile[tight - 6] > driver.profile[tight], `${race.id}: braking before the tight corner`);
  console.log(`${race.id}: ${(length / 1000).toFixed(1)} km, ${t.toFixed(1)} s (référence ${driver.goal.toFixed(1)} s), virage le plus serré ${(driver.profile[tight] * 3.6).toFixed(0)} km/h, niveau ${driver.skill.toFixed(2)}`);
}
