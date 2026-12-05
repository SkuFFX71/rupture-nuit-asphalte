// Rupture · cycle jour/nuit.
// Position réelle du soleil pour la Bourgogne–Franche-Comté (latitude ≈ 47° N) selon l'heure et
// la date, couleurs du ciel et de la lumière, lune la nuit. L'horloge avance plus vite que le
// temps réel (une journée complète en une heure par défaut).
(function (root, build) {
  if (typeof module === 'object') module.exports = build();
  else root.RuptureDayNight = build();
})(globalThis, function () {
  'use strict';
  const clamp = (n, a, b) => Math.min(b, Math.max(a, n));
  const smooth = (a, b, t) => { t = clamp((t - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
  const rad = Math.PI / 180, LATITUDE = 47;

  // Hauteur et azimut du soleil (degrés). hour en heure solaire locale, day = jour de l'année.
  function sunAngles(hour, day, latitude = LATITUDE) {
    const decl = -23.44 * Math.cos(2 * Math.PI / 365 * (day + 10)) * rad;
    const ha = (hour - 12) * 15 * rad, lat = latitude * rad;
    const sinEl = Math.sin(lat) * Math.sin(decl) + Math.cos(lat) * Math.cos(decl) * Math.cos(ha);
    const el = Math.asin(clamp(sinEl, -1, 1));
    const cosAz = (Math.sin(decl) - Math.sin(el) * Math.sin(lat)) / (Math.cos(el) * Math.cos(lat) || 1e-6);
    let az = Math.acos(clamp(cosAz, -1, 1));
    if (ha > 0) az = 2 * Math.PI - az; // après midi : à l'ouest
    return { elevation: el / rad, azimuth: az / rad };
  }
  // Direction vers le soleil dans le repère du jeu (x est, y haut, z nord).
  function direction(elevation, azimuth) {
    const el = elevation * rad, az = azimuth * rad;
    return { x: Math.cos(el) * Math.sin(az), y: Math.sin(el), z: Math.cos(el) * Math.cos(az) };
  }
  const mix = (a, b, t) => {
    const ca = [(a >> 16) & 255, (a >> 8) & 255, a & 255], cb = [(b >> 16) & 255, (b >> 8) & 255, b & 255];
    return ca.map((v, i) => Math.round(v + (cb[i] - v) * t)).reduce((c, v) => c * 256 + v, 0);
  };
  // Ambiance lumineuse selon la hauteur du soleil.
  function lighting(elevation) {
    const day = smooth(-4, 12, elevation);          // 0 nuit noire, 1 plein jour
    const golden = smooth(-4, 2, elevation) * (1 - smooth(4, 16, elevation)); // aube / crépuscule
    const night = 1 - smooth(-10, 2, elevation);
    return {
      day, golden, night,
      sunIntensity: smooth(-2, 8, elevation),
      sunColor: mix(mix(0xffefda, 0xff9a52, golden), 0xffefda, smooth(16, 30, elevation)),
      moonIntensity: night * .28, moonColor: 0x9fb4ff,
      ambient: .1 + .9 * day,
      environment: .08 + .92 * day,
      fog: mix(mix(0x0a1120, 0xd08a5a, golden), 0x95aeb5, day * (1 - golden * .6)),
      veil: night * .9 + golden * .38,                // voile sombre sur le ciel de jour
      veilColor: mix(0x050a16, 0x7a3a24, golden * (1 - night)),
      headlights: 1 - smooth(-1, 6, elevation)         // allumage des phares
    };
  }

  const PRESETS = [
    { id: 'auto', label: 'Heure automatique' },
    { id: 'morning', label: 'Matin (7 h 30)', hour: 7.5 },
    { id: 'noon', label: 'Midi', hour: 13.5 },
    { id: 'sunset', label: 'Coucher de soleil', hour: 20.4 },
    { id: 'night', label: 'Nuit (23 h)', hour: 23 },
  ];

  class Clock {
    constructor({ hour = 14, day = 172, speed = 24, mode = 'auto' } = {}) {
      Object.assign(this, { hour, day, speed, mode });
      const preset = PRESETS.find(p => p.id === mode);
      if (preset?.hour !== undefined) this.hour = preset.hour;
    }
    update(dt) {
      if (this.mode !== 'auto' || !(dt > 0)) return;
      this.hour += dt * this.speed / 3600;
      if (this.hour >= 24) { this.hour -= 24; this.day = this.day % 365 + 1; }
    }
    cycle() {
      const i = (PRESETS.findIndex(p => p.id === this.mode) + 1) % PRESETS.length, p = PRESETS[i];
      this.mode = p.id; if (p.hour !== undefined) this.hour = p.hour;
      // Coucher de soleil réel du jour : on cherche l'heure où le soleil passe à 2° au-dessus de l'horizon.
      if (p.id === 'sunset') for (let h = 15; h < 23; h += 1 / 60) { this.hour = h; if (this.state().elevation < 2) break; }
      return p;
    }
    get label() { const h = Math.floor(this.hour), m = Math.floor((this.hour - h) * 60); return `${h} h ${String(m).padStart(2, '0')}`; }
    state() {
      // Heure légale française (UTC+2 l'été, UTC+1 l'hiver) vers heure solaire en BFC (longitude ≈ 5° E).
      const summer = this.day >= 87 && this.day < 300;
      const solar = this.hour - (summer ? 2 : 1) + 5 / 15;
      const sun = sunAngles(solar, this.day), dir = direction(sun.elevation, sun.azimuth);
      return { ...sun, direction: dir, ...lighting(sun.elevation) };
    }
  }

  return { Clock, sunAngles, direction, lighting, PRESETS };
});
