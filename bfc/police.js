// Rupture · patrouilles et courses-poursuites.
// Une patrouille circule sur le réseau routier. Si elle voit le joueur rouler nettement au-dessus de la
// limite ou percuter une voiture, la poursuite commence. Les voitures de police suivent les routes
// (chemin le plus court sur le réseau) puis passent en poursuite directe à courte distance.
// Arrêté : une voiture de police au contact et le joueur presque immobile pendant 3 s.
// Évadé : plus aucune voiture de police à moins de 230 m pendant 12 s.
(function (root, build) {
  if (typeof module === 'object') module.exports = build();
  else root.RupturePolice = build();
})(globalThis, function () {
  'use strict';
  const clamp = (n, a, b) => Math.min(b, Math.max(a, n));
  const wrap = a => Math.atan2(Math.sin(a), Math.cos(a));
  const SEE_RANGE = 110, CHASE_LOST = 230, EVADE_SECONDS = 12, BUST_SECONDS = 3, BUST_RANGE = 7.5;
  const SPEEDING_MARGIN = 25 / 3.6;

  // Chemin le plus court (A*) sur le réseau de la circulation, d'un nœud à un autre.
  function route(graph, from, to, limit = 4000) {
    if (!from || !to) return null;
    const open = new Map([[from.k, { node: from, g: 0, f: 0, prev: null }]]), closed = new Map();
    let steps = 0;
    while (open.size && steps++ < limit) {
      let best = null; for (const v of open.values()) if (!best || v.f < best.f) best = v;
      open.delete(best.node.k); closed.set(best.node.k, best);
      if (best.node === to) { const path = []; for (let v = best; v; v = v.prev) path.push(v.node); return path.reverse(); }
      for (const e of best.node.out) {
        if (closed.has(e.to.k)) continue;
        const g = best.g + e.length, h = Math.hypot(e.to.x - to.x, e.to.z - to.z), old = open.get(e.to.k);
        if (!old || g < old.g) open.set(e.to.k, { node: e.to, g, f: g + h, prev: best });
      }
    }
    return null;
  }
  function nearestNode(graph, x, z, maxDist = 60) {
    let best = null, bd = maxDist * maxDist;
    for (const n of graph.nodes.values()) { const d = (n.x - x) ** 2 + (n.z - z) ** 2; if (d < bd) { bd = d; best = n; } }
    return best;
  }
  // Limite de vitesse de la voie la plus proche du joueur.
  function speedLimitAt(graph, x, z) {
    let best = null, bd = 12 * 12;
    for (const e of graph.edges) {
      const ax = e.from.x, az = e.from.z, dx = e.to.x - ax, dz = e.to.z - az, l2 = dx * dx + dz * dz || 1;
      const t = clamp(((x - ax) * dx + (z - az) * dz) / l2, 0, 1), d = (ax + dx * t - x) ** 2 + (az + dz * t - z) ** 2;
      if (d < bd) { bd = d; best = e; }
    }
    return best ? best.limit : null;
  }

  class Police {
    constructor({ makeModel, removeModel, roadHeight, notify = () => {}, onBusted = () => {}, onEscaped = () => {}, random = Math.random }) {
      Object.assign(this, { makeModel, removeModel, roadHeight, notify, onBusted, onEscaped, random });
      this.units = []; this.heat = 0; this.pursuit = false; this.evade = 0; this.bust = 0; this.time = 0;
      this.world = null; this.cooldown = 0; this.speedingFor = 0; this.flash = 0;
    }
    get status() {
      return { pursuit: this.pursuit, heat: this.heat, evade: this.evade / EVADE_SECONDS, bust: this.bust / BUST_SECONDS, units: this.units.length,
        nearest: this.units.reduce((m, u) => Math.min(m, u.dist ?? Infinity), Infinity) };
    }
    clear() { for (const u of this.units) this.drop(u); this.units.length = 0; this.pursuit = false; this.heat = 0; this.evade = this.bust = 0; }
    drop(u) { if (u.model) this.removeModel(u.model); if (u.body && this.world) try { this.world.removeRigidBody(u.body); } catch {} }
    spawnUnit(graph, player, { patrol = false } = {}) {
      // Apparition sur une route hors de vue immédiate (entre 140 et 300 m).
      const nodes = [...graph.nodes.values()].filter(n => { const d = Math.hypot(n.x - player.x, n.z - player.z); return d > 140 && d < 300 && n.out.length; });
      if (!nodes.length) return null;
      const node = nodes[Math.floor(this.random() * nodes.length)], edge = node.out[0];
      const u = { x: node.x, z: node.z, y: this.roadHeight(node.x, node.z, 0), yaw: Math.atan2(edge.to.x - node.x, edge.to.z - node.z), speed: 0,
        patrol, edge, t: 0, path: null, pathAge: 9, model: this.makeModel(), body: null, wheel: 0, dist: Infinity };
      this.units.push(u); return u;
    }
    startPursuit(reason) {
      if (this.pursuit) { this.heat = Math.min(5, this.heat + 1); return; }
      this.pursuit = true; this.heat = Math.max(1, this.heat); this.evade = this.bust = 0; this.time = 0;
      for (const u of this.units) u.patrol = false;
      this.notify(`Poursuite : ${reason}`);
    }
    update(dt, { graph, player, physics = null, enabled = true, offenses = {} }) {
      this.flash += dt;
      if (!enabled || !graph) { if (this.units.length || this.pursuit) this.clear(); return; }
      this.cooldown = Math.max(0, this.cooldown - dt);
      // Patrouille : une voiture qui circule tant qu'il n'y a pas de poursuite.
      if (!this.pursuit && this.cooldown === 0 && !this.units.some(u => u.patrol)) this.spawnUnit(graph, player, { patrol: true });
      for (let i = this.units.length - 1; i >= 0; i--) {
        const u = this.units[i]; u.dist = Math.hypot(u.x - player.x, u.z - player.z);
        if (u.dist > 520) { this.drop(u); this.units.splice(i, 1); }
      }
      // Infractions vues par une patrouille.
      const limit = speedLimitAt(graph, player.x, player.z);
      const seen = this.units.some(u => u.dist < SEE_RANGE);
      this.speedingFor = limit !== null && player.speed > limit + SPEEDING_MARGIN ? this.speedingFor + dt : 0;
      if (!this.pursuit && seen && this.speedingFor > 1.2) this.startPursuit(`excès de vitesse (${Math.round(player.speed * 3.6)} km/h pour ${Math.round(limit * 3.6)})`);
      if (seen && offenses.crash) this.startPursuit('accident provoqué');
      if (this.units.some(u => u.dist < 4 && player.speed > 4)) this.startPursuit('voiture de police percutée');

      if (this.pursuit) {
        this.time += dt;
        if (this.time > 40 * this.heat && this.heat < 5) { this.heat++; this.notify(`Niveau de recherche ${this.heat}`); }
        const wanted = Math.min(4, 1 + this.heat);
        if (this.units.length < wanted && this.random() < dt * .6) this.spawnUnit(graph, player);
        const nearest = this.status.nearest;
        this.evade = nearest > CHASE_LOST ? this.evade + dt : Math.max(0, this.evade - dt * 2);
        const contact = this.units.some(u => u.dist < BUST_RANGE);
        this.bust = contact && player.speed < 2.8 ? this.bust + dt : Math.max(0, this.bust - dt * 1.5);
        if (this.bust >= BUST_SECONDS) { const heat = this.heat; this.end(); this.onBusted(heat); return; }
        if (this.evade >= EVADE_SECONDS) { const heat = this.heat; this.end(); this.onEscaped(heat); return; }
      }
      const playerNode = this.pursuit ? nearestNode(graph, player.x, player.z, 80) : null;
      for (const u of this.units) this.drive(u, dt, graph, player, playerNode);
      this.syncBodies(physics);
    }
    end() { for (const u of this.units) this.drop(u); this.units.length = 0; this.pursuit = false; this.heat = 0; this.evade = this.bust = 0; this.cooldown = 25; this.speedingFor = 0; }
    drive(u, dt, graph, player, playerNode) {
      let target, maxSpeed;
      if (u.patrol || !this.pursuit) {
        // Patrouille au rythme de la circulation, le long des arêtes.
        const e = u.edge; if (!e) return;
        maxSpeed = e.limit * .9; u.t += u.speed * dt;
        if (u.t >= e.length) { const opts = e.to.out.filter(o => o !== e.reverse); u.edge = opts.length ? opts[Math.floor(this.random() * opts.length)] : e.reverse || e; u.t = 0; }
        const f = clamp(u.t / (u.edge.length || 1), 0, 1);
        target = { x: u.edge.from.x + (u.edge.to.x - u.edge.from.x) * Math.min(1, f + 8 / (u.edge.length || 1)), z: u.edge.from.z + (u.edge.to.z - u.edge.from.z) * Math.min(1, f + 8 / (u.edge.length || 1)) };
      } else {
        // Poursuite : chemin sur le réseau, puis direct à moins de 45 m.
        maxSpeed = (150 + 18 * this.heat) / 3.6;
        if (u.dist < 45 || !playerNode) target = { x: player.x + Math.sin(player.heading) * player.speed * .5, z: player.z + Math.cos(player.heading) * player.speed * .5 };
        else {
          u.pathAge += dt;
          if (!u.path || u.pathAge > 1.5) {
            // Départ depuis le carrefour le plus proche situé devant la voiture (pas de demi-tour inutile).
            const fx = Math.sin(u.yaw), fz = Math.cos(u.yaw);
            let start = null, bd = Infinity;
            for (const n of graph.nodes.values()) {
              const dx = n.x - u.x, dz = n.z - u.z, d = dx * dx + dz * dz;
              if (d < bd && d < 120 * 120 && (dx * fx + dz * fz > 2 || d < 16)) { bd = d; start = n; }
            }
            u.path = route(graph, start || nearestNode(graph, u.x, u.z, 120), playerNode); u.pathAge = 0;
          }
          while (u.path && u.path.length > 1 && (Math.hypot(u.path[0].x - u.x, u.path[0].z - u.z) < 10 ||
            Math.hypot(u.path[1].x - u.x, u.path[1].z - u.z) < Math.hypot(u.path[1].x - u.path[0].x, u.path[1].z - u.path[0].z))) u.path.shift();
          target = u.path?.[0] || player;
        }
      }
      const want = Math.atan2(target.x - u.x, target.z - u.z), turn = wrap(want - u.yaw);
      // Virage limité par l'adhérence (≈ 9 m/s² latéral) : ralentir dans les courbes serrées.
      const maxYaw = 9 / Math.max(u.speed, 4);
      u.yaw += clamp(turn, -maxYaw * dt, maxYaw * dt);
      const cornerSpeed = Math.abs(turn) > .3 ? Math.max(4, maxSpeed * (1 - Math.min(1, Math.abs(turn)) * .85)) : maxSpeed;
      // Au contact : se caler sur la vitesse du joueur et s'arrêter à quelques mètres pour le bloquer.
      const close = !u.patrol && this.pursuit && u.dist < 30 ? player.speed + Math.max(0, (u.dist - 4) * .8) : Infinity;
      const desired = Math.min(cornerSpeed, close);
      u.speed += clamp(desired - u.speed, -9 * dt, (u.patrol ? 2.5 : 6) * dt);
      u.x += Math.sin(u.yaw) * u.speed * dt; u.z += Math.cos(u.yaw) * u.speed * dt;
      u.y = this.roadHeight(u.x, u.z, u.yaw);
      if (u.model) {
        const r = u.model.root; r.position.set(u.x, u.y + .05, u.z); r.rotation.set(0, u.yaw, 0); r.scale.x = -Math.abs(r.scale.x);
        u.wheel += u.speed * dt / .33; for (const w of u.model.wheels || []) if (w.spin) w.spin.rotation.x = u.wheel;
        // Gyrophares : allumés en poursuite, alternance bleu/rouge rapide.
        (r.flash || []).forEach((f, i) => { f.material.emissiveIntensity = this.pursuit ? ((Math.floor(this.flash * 8) + i) % 2 ? 4.5 : .15) : .15; });
      }
    }
    syncBodies(physics) {
      const world = physics?.world || null;
      if (world !== this.world) { for (const u of this.units) u.body = null; this.world = world; }
      if (!world) return;
      const R = physics.rapier;
      for (const u of this.units) {
        if (!u.body) { u.body = world.createRigidBody(R.RigidBodyDesc.kinematicPositionBased()); world.createCollider(R.ColliderDesc.cuboid(.9, .65, 2.3).setTranslation(0, .72, 0), u.body); }
        u.body.setNextKinematicTranslation({ x: u.x - physics.originX, y: u.y, z: u.z - physics.originZ });
        u.body.setNextKinematicRotation({ x: 0, y: Math.sin(u.yaw / 2), z: 0, w: Math.cos(u.yaw / 2) });
      }
    }
  }

  // Sirène : modulation deux tons, volume selon la distance de la voiture de police la plus proche.
  function siren(ctx) {
    const osc = ctx.createOscillator(), lfo = ctx.createOscillator(), depth = ctx.createGain(), gain = ctx.createGain(), filter = ctx.createBiquadFilter();
    osc.type = 'square'; osc.frequency.value = 900; lfo.type = 'square'; lfo.frequency.value = .9; depth.gain.value = 220;
    filter.type = 'lowpass'; filter.frequency.value = 2400; gain.gain.value = 0;
    lfo.connect(depth).connect(osc.frequency); osc.connect(filter).connect(gain).connect(ctx.destination); osc.start(); lfo.start();
    return { update(on, distance) { gain.gain.setTargetAtTime(on ? clamp(30 / Math.max(distance, 30), 0, 1) * .05 : 0, ctx.currentTime, .2); } };
  }

  return { Police, route, nearestNode, speedLimitAt, siren, SEE_RANGE, EVADE_SECONDS, BUST_SECONDS };
});
