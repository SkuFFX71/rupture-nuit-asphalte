// Rupture · pluie et état de la chaussée.
// La météo évolue d'elle-même (averses, éclaircies). La chaussée se mouille pendant la pluie
// et sèche ensuite progressivement : l'adhérence suit la quantité d'eau, et une lame d'eau
// épaisse provoque de l'aquaplaning à haute vitesse.
(function (root, build) {
  if (typeof module === 'object') module.exports = build();
  else root.RuptureRain = build();
})(globalThis, function () {
  'use strict';
  const clamp = (n, a, b) => Math.min(b, Math.max(a, n));

  // Vitesse (km/h) où l'aquaplaning commence et où il est complet, pour une lame d'eau épaisse.
  // Formule de Horne : ~ 6,35 × √(pression en kPa) ≈ 95 km/h pour un pneu de tourisme à 2,3 bar.
  const AQUAPLANE_START_KMH = 70, AQUAPLANE_FULL_KMH = 110;

  class Weather {
    constructor({ seed = Date.now(), mode = 'auto' } = {}) {
      this.random = mulberry(seed >>> 0);
      this.mode = mode;          // 'auto' | 'rain' | 'dry'
      this.intensity = 0;        // pluie actuelle 0..1
      this.target = 0;           // pluie visée
      this.wetness = 0;          // eau sur la chaussée 0..1 (0 sec, 1 détrempé)
      this.water = 0;            // lame d'eau en mm (flaques)
      this.nextChange = 90 + this.random() * 120;
      this.listeners = new Set();
      if (mode === 'rain') this.target = this.intensity = .75;
    }
    onChange(fn) { this.listeners.add(fn); return () => this.listeners.delete(fn); }
    setMode(mode) {
      this.mode = mode;
      if (mode === 'rain') this.target = .75;
      if (mode === 'dry') { this.target = 0; this.intensity = 0; this.wetness = 0; this.water = 0; }
      this.emit();
    }
    cycleMode() { this.setMode(this.mode === 'auto' ? 'rain' : this.mode === 'rain' ? 'dry' : 'auto'); return this.mode; }
    emit() { for (const fn of this.listeners) fn(this); }
    get raining() { return this.intensity > .08; }
    // Libellé lisible de l'état de la route.
    get label() {
      if (this.intensity > .6) return 'Forte pluie · chaussée détrempée';
      if (this.intensity > .08) return 'Pluie · chaussée mouillée';
      if (this.wetness > .35) return 'Chaussée mouillée';
      if (this.wetness > .08) return 'Chaussée humide';
      return 'Chaussée sèche';
    }
    update(dt) {
      if (!(dt > 0)) return;
      if (this.mode === 'auto') {
        this.nextChange -= dt;
        if (this.nextChange <= 0) {
          const wasRaining = this.target > .08;
          // Climat bourguignon : environ un tiers du temps sous la pluie, averses de quelques minutes.
          this.target = wasRaining ? (this.random() < .7 ? 0 : .2 + this.random() * .3) : (this.random() < .38 ? .25 + this.random() * .75 : 0);
          this.nextChange = (this.target > 0 ? 70 : 120) + this.random() * (this.target > 0 ? 160 : 260);
          this.emit();
        }
      }
      const before = this.raining;
      this.intensity += (this.target - this.intensity) * (1 - Math.exp(-dt / 12));
      // La chaussée se mouille en ~1 min sous la pluie, sèche en ~6 à 10 min.
      const wetRate = this.intensity * .035, dryRate = (1 - this.intensity) * .0022 * (this.intensity > .02 ? .2 : 1);
      this.wetness = clamp(this.wetness + (wetRate - dryRate * (.4 + this.wetness)) * dt, 0, 1);
      const waterTarget = this.intensity > .45 ? (this.intensity - .45) * 7 : 0;
      this.water += (waterTarget - this.water) * (1 - Math.exp(-dt / (waterTarget > this.water ? 40 : 90)));
      if (before !== this.raining) this.emit();
    }
    // Facteur d'adhérence pour une surface donnée, avec la vitesse (m/s) pour l'aquaplaning.
    gripFactor(surface, speed, table) {
      const w = this.wetness;
      if (surface === 'asphalt' || surface === 'wet') {
        const dry = table.asphalt ?? 1, wet = table.wet ?? .67;
        let grip = dry + (wet - dry) * Math.max(w, surface === 'wet' ? 1 : 0);
        const kmh = Math.abs(speed) * 3.6;
        const film = clamp((this.water - .5) / 2.5, 0, 1);
        const aqua = clamp((kmh - AQUAPLANE_START_KMH) / (AQUAPLANE_FULL_KMH - AQUAPLANE_START_KMH), 0, 1) * film;
        return grip * (1 - .72 * aqua);
      }
      if (surface === 'grass') return (table.grass ?? .45) * (1 - .4 * w);
      if (surface === 'dirt') return (table.dirt ?? .6) * (1 - .28 * w);
      return table[surface] ?? 1;
    }
  }

  // Gouttes autour de la caméra (lignes qui tombent).
  class RainView {
    constructor(THREE, count = 2600) {
      this.THREE = THREE; this.count = count;
      const positions = new Float32Array(count * 6);
      this.speeds = new Float32Array(count);
      this.geometry = new THREE.BufferGeometry();
      this.geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3));
      this.material = new THREE.LineBasicMaterial({ color: 0xaab4bf, transparent: true, opacity: 0, depthWrite: false });
      this.mesh = new THREE.LineSegments(this.geometry, this.material);
      this.mesh.frustumCulled = false; this.mesh.name = 'Pluie'; this.mesh.renderOrder = 10;
      this.box = 26; this.top = 16;
      for (let i = 0; i < count; i++) this.respawn(i, true);
    }
    respawn(i, anywhere) {
      const p = this.geometry.attributes.position.array, b = this.box;
      const x = (Math.random() * 2 - 1) * b, z = (Math.random() * 2 - 1) * b, y = anywhere ? Math.random() * this.top : this.top;
      p.set([x, y, z, x, y - .5, z], i * 6); this.speeds[i] = 8 + Math.random() * 4;
    }
    attach(scene) { if (this.mesh.parent !== scene) scene.add(this.mesh); }
    update(dt, camera, intensity, wind = { x: .6, z: .3 }) {
      this.mesh.visible = intensity > .03;
      if (!this.mesh.visible) return;
      this.mesh.position.set(camera.position.x, camera.position.y - 6, camera.position.z);
      this.material.opacity = clamp(intensity * .55, 0, .55);
      const p = this.geometry.attributes.position.array, active = Math.floor(this.count * clamp(intensity, .1, 1));
      this.geometry.setDrawRange(0, active * 2);
      const length = .35 + intensity * .45;
      for (let i = 0; i < active; i++) {
        const k = i * 6, fall = this.speeds[i] * dt;
        p[k] += wind.x * dt; p[k + 2] += wind.z * dt; p[k + 1] -= fall;
        p[k + 3] = p[k] - wind.x * .05; p[k + 5] = p[k + 2] - wind.z * .05; p[k + 4] = p[k + 1] + length;
        if (p[k + 1] < 0 || Math.abs(p[k]) > this.box || Math.abs(p[k + 2]) > this.box) this.respawn(i, false);
      }
      this.geometry.attributes.position.needsUpdate = true;
    }
  }

  // Bruit de la pluie (bruit filtré) sur le contexte audio du jeu.
  function rainAudio(ctx) {
    const buffer = ctx.createBuffer(1, ctx.sampleRate * 2, ctx.sampleRate), d = buffer.getChannelData(0);
    for (let i = 0; i < d.length; i++) d[i] = Math.random() * 2 - 1;
    const src = ctx.createBufferSource(); src.buffer = buffer; src.loop = true;
    const filter = ctx.createBiquadFilter(); filter.type = 'highpass'; filter.frequency.value = 1800;
    const gain = ctx.createGain(); gain.gain.value = 0;
    src.connect(filter).connect(gain).connect(ctx.destination); src.start();
    return { update(intensity, active) { gain.gain.setTargetAtTime(active ? intensity * .07 : 0, ctx.currentTime, .4); } };
  }

  function mulberry(a) {
    return () => { a |= 0; a = a + 0x6D2B79F5 | 0; let t = Math.imul(a ^ a >>> 15, 1 | a); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
  }

  return { Weather, RainView, rainAudio, AQUAPLANE_START_KMH, AQUAPLANE_FULL_KMH };
});
