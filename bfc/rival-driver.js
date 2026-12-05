// Rupture · pilotage réaliste des rivaux de la carrière.
// Chaque rival suit le tracé avec une vitesse limitée par l'adhérence en courbe (v = √(μ·g·R)),
// freine avant les virages (décélération limitée par l'adhérence) et accélère selon la puissance
// réelle de sa voiture, moins la traînée et le roulement.
// Le niveau ("skill") est calibré pour garder exactement le temps de course de l'ancien modèle :
// la difficulté des épreuves ne change pas, seule la façon de rouler devient crédible.
(function (root, build) {
  if (typeof module === 'object') module.exports = build();
  else root.RuptureRivalDriver = build();
})(globalThis, function () {
  'use strict';
  const G = 9.81, STEP = 5, WINDOW = 14;
  const clamp = (n, a, b) => Math.min(b, Math.max(a, n));
  const wrap = a => Math.atan2(Math.sin(a), Math.cos(a));

  // Courbure (1/m) le long du tracé, lissée sur une fenêtre pour ignorer les sommets du polyligne.
  function curvature(sample, length) {
    const n = Math.max(2, Math.ceil(length / STEP) + 1), k = new Float32Array(n);
    for (let i = 0; i < n; i++) {
      const d = i * STEP, a = sample(Math.max(0, d - WINDOW / 2)).angle, b = sample(Math.min(length, d + WINDOW / 2)).angle;
      k[i] = Math.abs(wrap(b - a)) / WINDOW;
    }
    return k;
  }

  function perf(spec) {
    return { power: (spec.hp || 150) * 735.5 * .86, mass: (spec.mass || 1400) + 75, grip: spec.grip || 1, drag: spec.dragArea || .68 };
  }

  // Profil de vitesse maximale (m/s) tous les 5 m : virages, puis freinage anticipé (passe arrière).
  function speedProfile(k, car, skill, cap = 85) {
    const mu = car.grip * .98 * skill, brake = .82 * G * car.grip * skill, v = new Float32Array(k.length);
    for (let i = 0; i < k.length; i++) v[i] = Math.min(cap, Math.sqrt(mu * G / Math.max(k[i], 1e-4)));
    for (let i = k.length - 2; i >= 0; i--) v[i] = Math.min(v[i], Math.sqrt(v[i + 1] ** 2 + 2 * brake * STEP));
    return v;
  }

  // Avance d'un pas ; renvoie l'accélération longitudinale (m/s²).
  function advance(state, profile, car, skill, dt) {
    const i = Math.min(profile.length - 1, Math.max(0, state.dist / STEP)), j = Math.floor(i);
    const target = j >= profile.length - 1 ? profile[profile.length - 1] : profile[j] + (profile[j + 1] - profile[j]) * (i - j);
    const v = Math.max(0, state.vel);
    const resist = (.5 * 1.2 * car.drag * v * v) / car.mass + .014 * G;
    let a;
    if (v < target) a = Math.min(car.grip * skill * G * .9, car.power * skill / (car.mass * Math.max(v, 4))) - resist;
    else a = -Math.min(.82 * G * car.grip * skill, (v - target) / dt);
    state.vel = Math.max(0, v + a * dt);
    state.dist += state.vel * dt;
    return a;
  }

  function finishTime(profile, car, skill, length, start, dt = .05) {
    const s = { dist: start, vel: 0 }; let t = 0;
    while (s.dist < length && t < 3600) { advance(s, profile, car, skill, dt); t += dt; }
    return t;
  }

  // Ancien modèle (vitesse fixe ralentie selon l'angle sur 17 m) : sert de référence de difficulté.
  function legacyFinishTime(sample, length, pace, start, dt = .05) {
    let dist = start, vel = 0, t = 0;
    while (dist < length && t < 3600) {
      const a = sample(dist), b = sample(dist + 17);
      const angle = Math.abs(wrap(b.angle - a.angle));
      const target = pace * (1 - clamp(angle, 0, 1.1) * .45);
      vel += clamp(target - vel, -4.3 * dt, 2.65 * dt); dist += vel * dt; t += dt;
    }
    return t;
  }

  // Engagement du pilote (0 prudent → 1,4 à la limite) : adhérence exploitée et vitesse maxi sur les lignes droites.
  function effort(e, pace) { return { skill: .35 + e * .7, cap: Math.min(85, pace * (.85 + .75 * e)) }; }

  // Crée un pilote calibré : même temps final que l'ancien modèle pour ce rythme (pace en m/s).
  function create(sample, length, spec, pace, start = 0) {
    const k = curvature(sample, length), car = perf(spec);
    const goal = legacyFinishTime(sample, length, pace, start);
    let lo = 0, hi = 1.4, chosen = effort(1, pace), profile = speedProfile(k, car, chosen.skill, chosen.cap);
    for (let it = 0; it < 20; it++) {
      chosen = effort((lo + hi) / 2, pace); profile = speedProfile(k, car, chosen.skill, chosen.cap);
      if (finishTime(profile, car, chosen.skill, length, start) > goal) lo = (lo + hi) / 2; else hi = (lo + hi) / 2;
    }
    return { car, skill: chosen.skill, cap: chosen.cap, profile, goal, curvature: k };
  }

  return { create, advance, speedProfile, curvature, legacyFinishTime, finishTime, STEP };
});
