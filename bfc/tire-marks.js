// Rupture · traces de pneus et fumée, d'après la glisse réelle de chaque roue.
// Traces : bandes sombres posées au sol (tampon circulaire, les plus anciennes disparaissent).
// Fumée : particules qui grossissent et s'estompent, seulement sur le bitume sec.
(function (root, build) {
  if (typeof module === 'object') module.exports = build();
  else root.RuptureTireMarks = build();
})(globalThis, function () {
  'use strict';
  const clamp = (n, a, b) => Math.min(b, Math.max(a, n));

  function slideAmount(wheel) {
    if (!wheel.hit || wheel.load < 300) return 0;
    const slide = Math.max(Math.abs(wheel.slip || 0) - .18, Math.abs(wheel.slipAngle || 0) - .11, wheel.flat ? .1 : 0);
    return clamp(slide / .4, 0, 1);
  }

  class TireMarks {
    constructor(THREE, { segments = 3000, smoke = 160 } = {}) {
      this.THREE = THREE; this.segments = segments; this.next = 0; this.last = [];
      const positions = new Float32Array(segments * 4 * 3), colors = new Float32Array(segments * 4 * 4), index = new Uint32Array(segments * 6);
      for (let i = 0; i < segments; i++) index.set([i * 4, i * 4 + 1, i * 4 + 2, i * 4 + 2, i * 4 + 1, i * 4 + 3], i * 6);
      this.geometry = new THREE.BufferGeometry();
      this.geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3).setUsage(THREE.DynamicDrawUsage));
      this.geometry.setAttribute('color', new THREE.BufferAttribute(colors, 4).setUsage(THREE.DynamicDrawUsage));
      this.geometry.setIndex(new THREE.BufferAttribute(index, 1));
      this.material = new THREE.MeshBasicMaterial({ vertexColors: true, transparent: true, depthWrite: false, side: THREE.DoubleSide,
        polygonOffset: true, polygonOffsetFactor: -4, polygonOffsetUnits: -4 });
      this.mesh = new THREE.Mesh(this.geometry, this.material);
      this.mesh.name = 'Traces de pneus'; this.mesh.frustumCulled = false; this.mesh.renderOrder = 2;
      // Fumée
      const canvas = typeof document !== 'undefined' ? document.createElement('canvas') : null;
      let map = null;
      if (canvas) {
        canvas.width = canvas.height = 64; const ctx = canvas.getContext('2d');
        const g = ctx.createRadialGradient(32, 32, 0, 32, 32, 32);
        g.addColorStop(0, 'rgba(235,235,235,1)'); g.addColorStop(.5, 'rgba(220,220,220,.45)'); g.addColorStop(1, 'rgba(220,220,220,0)');
        ctx.fillStyle = g; ctx.fillRect(0, 0, 64, 64); map = new THREE.CanvasTexture(canvas);
      }
      this.smokeCount = smoke; this.smokeNext = 0;
      this.smokeData = Array.from({ length: smoke }, () => ({ life: 0, max: 1, vx: 0, vy: 0, vz: 0 }));
      this.smokeGeometry = new THREE.BufferGeometry();
      this.smokeGeometry.setAttribute('position', new THREE.BufferAttribute(new Float32Array(smoke * 3), 3).setUsage(THREE.DynamicDrawUsage));
      this.smokeMaterial = new THREE.PointsMaterial({ size: 2.2, map, transparent: true, opacity: .32, depthWrite: false, sizeAttenuation: true, color: 0xdedede });
      this.smoke = new THREE.Points(this.smokeGeometry, this.smokeMaterial);
      this.smoke.name = 'Fumée de pneus'; this.smoke.frustumCulled = false;
    }
    attach(scene) {
      if (this.mesh.parent !== scene) { scene.add(this.mesh); scene.add(this.smoke); this.last = []; }
    }
    clear() {
      this.geometry.attributes.color.array.fill(0); this.geometry.attributes.color.needsUpdate = true; this.last = [];
      for (const p of this.smokeData) p.life = 0;
    }
    // vehicle : simulation RupturePhysics ; offset : décalage du repère physique vers la scène.
    update(vehicle, dt, offset = { x: 0, z: 0 }) {
      const pos = this.geometry.attributes.position.array, col = this.geometry.attributes.color.array;
      const forward = rotate(vehicle.body.rotation(), { x: 0, y: 0, z: 1 });
      const sideways = { x: forward.z, z: -forward.x };
      let wrote = false;
      vehicle.wheels.forEach((wheel, i) => {
        const amount = slideAmount(wheel);
        const loose = wheel.surface === 'grass' || wheel.surface === 'dirt';
        if (!amount || !wheel.hit) { this.last[i] = null; return; }
        const point = { x: wheel.hit.x + offset.x, y: wheel.hit.y + .02, z: wheel.hit.z + offset.z };
        const prev = this.last[i];
        if (prev && (point.x - prev.x) ** 2 + (point.z - prev.z) ** 2 > .04 && (point.x - prev.x) ** 2 + (point.z - prev.z) ** 2 < 9) {
          const half = .11, k = this.next;
          const quad = [[prev, -1], [prev, 1], [point, -1], [point, 1]];
          quad.forEach(([p, s], j) => pos.set([p.x + sideways.x * half * s, p.y, p.z + sideways.z * half * s], (k * 4 + j) * 3));
          // Brun sur la terre et l'herbe, noir sur le bitume ; plus marqué quand la glisse est forte.
          const c = loose ? [.24, .19, .13] : [.04, .04, .045], alpha = (loose ? .55 : .35) + .4 * amount;
          for (let j = 0; j < 4; j++) col.set([...c, alpha], (k * 4 + j) * 4);
          this.next = (this.next + 1) % this.segments; wrote = true;
        }
        if (!prev || (point.x - prev.x) ** 2 + (point.z - prev.z) ** 2 > .04) this.last[i] = point;
        // Fumée seulement sur bitume sec et forte glisse.
        if (wheel.surface === 'asphalt' && amount > .45 && Math.random() < amount * .6) this.emit(point, forward);
      });
      if (wrote) { this.geometry.attributes.position.needsUpdate = true; this.geometry.attributes.color.needsUpdate = true; }
      this.updateSmoke(dt);
    }
    emit(point, forward) {
      const p = this.smokeData[this.smokeNext], arr = this.smokeGeometry.attributes.position.array, k = this.smokeNext * 3;
      arr[k] = point.x; arr[k + 1] = point.y + .25; arr[k + 2] = point.z;
      Object.assign(p, { life: 1.6 + Math.random(), max: 2.4, vx: -forward.x * .6 + (Math.random() - .5) * .8, vy: .45 + Math.random() * .3, vz: -forward.z * .6 + (Math.random() - .5) * .8 });
      this.smokeNext = (this.smokeNext + 1) % this.smokeCount;
    }
    updateSmoke(dt) {
      const arr = this.smokeGeometry.attributes.position.array;
      let alive = 0;
      this.smokeData.forEach((p, i) => {
        const k = i * 3;
        if (p.life <= 0) { arr[k + 1] = -1e5; return; }
        alive++; p.life -= dt; arr[k] += p.vx * dt; arr[k + 1] += p.vy * dt; arr[k + 2] += p.vz * dt; p.vx *= .98; p.vz *= .98;
      });
      this.smoke.visible = alive > 0;
      this.smokeGeometry.attributes.position.needsUpdate = true;
    }
  }

  function rotate(q, a) {
    const tx = 2 * (q.y * a.z - q.z * a.y), ty = 2 * (q.z * a.x - q.x * a.z), tz = 2 * (q.x * a.y - q.y * a.x);
    return { x: a.x + q.w * tx + (q.y * tz - q.z * ty), y: a.y + q.w * ty + (q.z * tx - q.x * tz), z: a.z + q.w * tz + (q.x * ty - q.y * tx) };
  }

  return { TireMarks, slideAmount };
});
