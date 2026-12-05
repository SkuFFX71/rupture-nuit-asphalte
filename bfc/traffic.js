// Rupture · circulation civile dans la région BFC.
// Les voitures suivent le réseau routier cartographié autour du joueur, roulent à droite,
// respectent une vitesse selon le type de voie, ralentissent avant les virages et carrefours,
// gardent leurs distances (y compris avec le joueur) et sont solides : le joueur peut les percuter.
(function (root, build) {
  if (typeof module === 'object') module.exports = build();
  else root.RuptureTraffic = build();
})(globalThis, function () {
  'use strict';
  const clamp = (n, a, b) => Math.min(b, Math.max(a, n));
  const G = 9.81;
  // Catégories OSM du jeu : 0 autoroute, 1 voie rapide, 2 primaire, 3 secondaire, 4 tertiaire,
  // 5 route ordinaire, 6 rue, 7 voie de service. Vitesses usuelles en France (km/h).
  const SPEED_KMH = [130, 110, 80, 80, 70, 50, 40, 20];
  const key = (x, z) => `${Math.round(x * 2)}_${Math.round(z * 2)}`;

  // Réseau local : nœuds aux extrémités des tronçons, arêtes orientées.
  function buildGraph(eachRoad, x, z, radius) {
    const nodes = new Map(), edges = [];
    const node = (px, pz) => { const k = key(px, pz); let n = nodes.get(k); if (!n) { n = { k, x: px, z: pz, out: [] }; nodes.set(k, n); } return n; };
    eachRoad(x, z, radius, (ax, az, bx, bz, meta) => {
      const kind = meta & 255, width = ((meta >> 8) & 255) * .1, surface = (meta >> 16) & 255, flags = meta >>> 24;
      if (kind > 7 || surface !== 0 || flags & 4 || flags & 2 || width < 3) return;
      const length = Math.hypot(bx - ax, bz - az);
      if (length < .5) return;
      const a = node(ax, az), b = node(bx, bz);
      if (a === b) return;
      // Autoroutes et voies rapides : chaussées séparées, sens de circulation = sens du tracé.
      const oneWay = kind <= 1;
      const lane = oneWay ? Math.min(1.9, width * .22) : Math.min(1.75, width * .27);
      const limit = SPEED_KMH[kind] / 3.6;
      const add = (from, to) => { const e = { from, to, length, limit, lane, kind, cars: 0 }; from.out.push(e); edges.push(e); return e; };
      const ab = add(a, b); if (!oneWay) { const ba = add(b, a); ab.reverse = ba; ba.reverse = ab; }
    });
    return { nodes, edges };
  }

  function heading(e) { return Math.atan2(e.to.x - e.from.x, e.to.z - e.from.z); }
  function turnAngle(a, b) { return Math.abs(Math.atan2(Math.sin(heading(b) - heading(a)), Math.cos(heading(b) - heading(a)))); }

  function nextEdge(edge, random) {
    const options = edge.to.out.filter(e => e !== edge.reverse);
    if (!options.length) return edge.reverse || null;
    // Préférence pour continuer tout droit, mais on tourne parfois.
    const weights = options.map(e => Math.exp(-turnAngle(edge, e) * 1.6) + .05);
    let r = random() * weights.reduce((s, w) => s + w, 0);
    for (let i = 0; i < options.length; i++) { r -= weights[i]; if (r <= 0) return options[i]; }
    return options[0];
  }

  class Traffic {
    // signals(x, z, r) : feux tricolores proches {x, z, yaw (face visible), junction, phase, count} ;
    // aspect(secondes, junction, phase, count) : 0 rouge, 1 orange, 2 vert ; clock() : secondes.
    constructor({ THREE, scene, eachRoad, roadHeight, makeModel, removeModel, specs, random = Math.random, signals = null, aspect = null, clock = () => Math.floor(Date.now() / 1000) }) {
      Object.assign(this, { THREE, scene, eachRoad, roadHeight, makeModel, removeModel, specs, random, signals, aspect, clock });
      this.lights = [];
      this.cars = []; this.graph = null; this.graphAt = null; this.graphAge = 1e9; this.world = null; this.enabled = true;
    }
    setEnabled(on) { this.enabled = on; if (!on) this.clear(); }
    clear() {
      for (const car of this.cars) this.dropCar(car);
      this.cars.length = 0;
    }
    dropCar(car) {
      if (car.model) this.removeModel(car.model);
      if (car.body && this.world) try { this.world.removeRigidBody(car.body); } catch {}
      if (car.edge) car.edge.cars--;
    }
    spawn(player, graph) {
      const candidates = graph.edges.filter(e => {
        const mx = (e.from.x + e.to.x) / 2, mz = (e.from.z + e.to.z) / 2, d = Math.hypot(mx - player.x, mz - player.z);
        return d > 70 && d < 320 && e.cars === 0 && e.length > 12;
      });
      if (!candidates.length) return null;
      const edge = candidates[Math.floor(this.random() * candidates.length)];
      const spec = this.specs[Math.floor(this.random() * this.specs.length)];
      const model = this.makeModel(spec);
      const car = { edge, t: this.random() * edge.length * .6, speed: edge.limit * .7, spec, model, body: null, stopped: 0, x: 0, z: 0, yaw: 0, wheelAngle: 0, desire: .85 + this.random() * .25 };
      edge.cars++;
      return car;
    }
    // Corps physiques (cinématiques) dans le monde Rapier de la voiture du joueur : le joueur peut les percuter.
    syncBodies(physics) {
      const world = physics?.world || null;
      if (world !== this.world) { for (const car of this.cars) car.body = null; this.world = world; }
      if (!world) return;
      const R = physics.rapier;
      for (const car of this.cars) {
        if (!car.body) {
          car.body = world.createRigidBody(R.RigidBodyDesc.kinematicPositionBased());
          world.createCollider(R.ColliderDesc.cuboid(.88, .62, 2.15).setTranslation(0, .72, 0).setFriction(.5), car.body);
        }
        const q = { x: 0, y: Math.sin(car.yaw / 2), z: 0, w: Math.cos(car.yaw / 2) };
        car.body.setNextKinematicTranslation({ x: car.x - physics.originX, y: car.y, z: car.z - physics.originZ });
        car.body.setNextKinematicRotation(q);
      }
    }
    update(dt, { player, physics = null, density = 12 }) {
      if (!this.enabled || !player) return;
      this.graphAge += dt;
      if (!this.graph || this.graphAge > 3 || Math.hypot(player.x - this.graphAt.x, player.z - this.graphAt.z) > 120) {
        // Les voitures existantes gardent leur arête ; le nouveau réseau sert aux prochains choix.
        this.graph = buildGraph(this.eachRoad, player.x, player.z, 480);
        this.graphAt = { x: player.x, z: player.z }; this.graphAge = 0;
        this.lights = this.signals ? this.signals(player.x, player.z, 480) : [];
      }
      // Retirer les voitures trop loin, en ajouter jusqu'à la densité voulue (une par image au plus).
      for (let i = this.cars.length - 1; i >= 0; i--) {
        const car = this.cars[i];
        if (Math.hypot(car.x - player.x, car.z - player.z) > 460 || !car.edge) { this.dropCar(car); this.cars.splice(i, 1); }
      }
      if (this.cars.length < density) { const car = this.spawn(player, this.graph); if (car) { this.cars.push(car); this.place(car); } }

      for (const car of this.cars) {
        if (car.stopped > 0) { car.stopped -= dt; car.speed = Math.max(0, car.speed - 8 * dt); }
        const edge = car.edge, remaining = edge.length - car.t;
        // Vitesse visée : limite de la voie × tempérament du conducteur, réduite avant un virage marqué.
        if (!car.next) car.next = nextEdge(edge, this.random);
        const angle = car.next ? turnAngle(edge, car.next) : Math.PI;
        const radius = 4 + 18 * Math.max(0, 1.2 - angle);
        const corner = Math.min(edge.limit, Math.sqrt(.32 * G * radius) + (angle < .25 ? edge.limit : 0));
        let target = Math.min(edge.limit * car.desire, Math.sqrt(corner * corner + 2 * 2.6 * remaining));
        // Distance de sécurité : voiture devant (ou joueur) dans un cône de 30 m.
        const gap = this.gapAhead(car, player);
        if (gap < 30) target = Math.min(target, Math.max(0, (gap - 7) * .9));
        // Feux : arrêt au rouge, et à l'orange si l'arrêt reste confortable.
        const stopAt = this.stopDistance(car);
        if (stopAt < Infinity) target = Math.min(target, Math.max(0, (stopAt - 1.5) * .8));
        if (car.stopped > 0) target = 0;
        const accel = target > car.speed ? 1.8 : -Math.min(7, (car.speed - target) / Math.max(dt, .016));
        car.speed = clamp(car.speed + accel * dt, 0, 40);
        car.t += car.speed * dt;
        while (car.t >= car.edge.length) {
          car.t -= car.edge.length;
          const next = car.next || nextEdge(car.edge, this.random);
          car.edge.cars--; car.edge = next; car.next = null;
          if (!next) break;
          next.cars++;
        }
        if (car.edge) this.place(car, dt);
      }
      this.syncBodies(physics);
      // Accrochage avec le joueur : la voiture touchée s'arrête quelques secondes.
      for (const car of this.cars) if (Math.hypot(car.x - player.x, car.z - player.z) < 3.2 && player.speed > 3) {
        if (car.stopped <= 0) this.crashes = (this.crashes || 0) + 1;
        car.stopped = 6;
      }
    }
    stopDistance(car) {
      if (!this.aspect || !this.lights.length) return Infinity;
      const fx = Math.sin(car.yaw), fz = Math.cos(car.yaw), now = this.clock();
      let best = Infinity;
      for (const l of this.lights) {
        const dx = l.x - car.x, dz = l.z - car.z, along = dx * fx + dz * fz;
        if (along < 1 || along > 45 || Math.abs(dx * fz - dz * fx) > 7) continue;
        // La face visible du feu doit regarder la voiture (orientation opposée à son cap).
        const facing = Math.atan2(Math.sin(l.yaw - car.yaw - Math.PI), Math.cos(l.yaw - car.yaw - Math.PI));
        if (Math.abs(facing) > .9) continue;
        const state = this.aspect(now, l.junction, l.phase, l.count);
        if (state === 2) continue;
        const braking = car.speed * car.speed / (2 * 3.2);
        if (state === 1 && braking > along - 2) continue; // trop près pour s'arrêter à l'orange : on passe
        best = Math.min(best, along);
      }
      return best;
    }
    gapAhead(car, player) {
      const fx = Math.sin(car.yaw), fz = Math.cos(car.yaw);
      let best = Infinity;
      const check = (x, z) => {
        const dx = x - car.x, dz = z - car.z, along = dx * fx + dz * fz, across = Math.abs(dx * fz - dz * fx);
        if (along > 0 && along < best && across < 2.6) best = along;
      };
      for (const other of this.cars) if (other !== car) check(other.x, other.z);
      check(player.x, player.z);
      return best;
    }
    place(car, dt = 0) {
      const e = car.edge, f = clamp(car.t / e.length, 0, 1);
      const hx = (e.to.x - e.from.x) / e.length, hz = (e.to.z - e.from.z) / e.length;
      // Conduite à droite : décalage vers la droite du sens de marche (repère est/nord).
      const x = e.from.x + (e.to.x - e.from.x) * f + hz * e.lane, z = e.from.z + (e.to.z - e.from.z) * f - hx * e.lane;
      const yaw = Math.atan2(hx, hz);
      // Lissage du cap aux changements de tronçon.
      let delta = Math.atan2(Math.sin(yaw - car.yaw), Math.cos(yaw - car.yaw));
      car.yaw = dt ? car.yaw + delta * Math.min(1, dt * 6) : yaw;
      car.x = x; car.z = z; car.y = this.roadHeight(x, z, car.yaw);
      if (car.model) {
        const root = car.model.root;
        root.position.set(x, car.y + .05, z); root.rotation.set(0, car.yaw, 0);
        root.scale.x = -Math.abs(root.scale.x);
        car.wheelAngle += car.speed * dt / .32;
        for (const wheel of car.model.wheels || []) if (wheel.spin) wheel.spin.rotation.x = car.wheelAngle;
      }
    }
  }

  return { Traffic, buildGraph, nextEdge, SPEED_KMH };
});
