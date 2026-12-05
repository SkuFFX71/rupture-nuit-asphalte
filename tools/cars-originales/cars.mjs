// Voitures originales de Rupture : générateur paramétrique de carrosseries (références pour Meshy).
// Aucun modèle réel n'est reproduit : chaque voiture est définie par des proportions inventées
// propres à sa catégorie (roadster, berlinette, GT, muscle car…).
import * as THREE from 'three';
import { RoomEnvironment } from './node_modules/three/examples/jsm/environments/RoomEnvironment.js';

// x : fraction de la longueur depuis l'avant. Hauteurs en mètres.
export const CARS = [
  { id: 'mx5-nd', name: 'Kestrel R2', L: 3.95, W: 1.74, H: 1.22, wb: .60, paint: 0xb0121c, r: .31,
    nose: .62, cowl: .86, ws0: .40, ws1: .55, roof: 1.20, r1: .63, bw: .70, deck: .88, tail: .82, cabinW: .84, softTop: true },
  { id: 'a110-s', name: 'Orbe Berlinette', L: 4.18, W: 1.80, H: 1.25, wb: .60, paint: 0x1d4fa8, r: .32,
    nose: .58, cowl: .78, ws0: .30, ws1: .46, roof: 1.25, r1: .60, bw: .86, deck: .92, tail: .88, cabinW: .8 },
  { id: 'supra-a90', name: 'Raiden GT', L: 4.38, W: 1.85, H: 1.29, wb: .57, paint: 0xe0640e, r: .34,
    nose: .62, cowl: .90, ws0: .44, ws1: .58, roof: 1.29, r1: .70, bw: .90, deck: .98, tail: .95, cabinW: .76, ducktail: true },
  { id: 'mustang-dh', name: 'Halston 500', L: 4.81, W: 1.92, H: 1.38, wb: .58, paint: 0x174a2c, r: .35,
    nose: .82, cowl: 1.00, ws0: .42, ws1: .55, roof: 1.38, r1: .66, bw: .88, deck: 1.02, tail: 1.00, cabinW: .8, boxy: true },
  { id: '458-italia', name: 'Vespera V8', L: 4.53, W: 1.94, H: 1.20, wb: .59, paint: 0xc81e10, r: .34,
    nose: .52, cowl: .80, ws0: .30, ws1: .47, roof: 1.20, r1: .58, bw: .88, deck: .98, tail: .96, cabinW: .74, intakes: true },
  { id: '911-gt3', name: 'Strale RS', L: 4.57, W: 1.85, H: 1.28, wb: .54, paint: 0xe9e9e4, r: .34,
    nose: .64, cowl: .84, ws0: .36, ws1: .50, roof: 1.28, r1: .62, bw: .92, deck: .96, tail: .88, cabinW: .76, wing: true, roundNose: true },
  { id: 'corvette-c8', name: 'Talon C', L: 4.63, W: 1.93, H: 1.23, wb: .59, paint: 0xe8c214, r: .34,
    nose: .55, cowl: .80, ws0: .30, ws1: .46, roof: 1.23, r1: .57, bw: .86, deck: 1.02, tail: 1.02, cabinW: .76, intakes: true, sharp: true },
  { id: 'rs3-8y', name: 'Aster S5', L: 4.39, W: 1.85, H: 1.41, wb: .61, paint: 0x5d6168, r: .33,
    nose: .72, cowl: .96, ws0: .36, ws1: .50, roof: 1.41, r1: .78, bw: .94, deck: 1.02, tail: 1.00, cabinW: .86, boxy: true },
  { id: 'c63-s', name: 'Norden 63', L: 4.75, W: 1.84, H: 1.43, wb: .60, paint: 0x1a1f2e, r: .34,
    nose: .72, cowl: .98, ws0: .36, ws1: .48, roof: 1.43, r1: .66, bw: .80, deck: 1.04, tail: 1.02, cabinW: .86, sedan: true },
  { id: 'emira-v6', name: 'Lumen V6', L: 4.41, W: 1.90, H: 1.23, wb: .59, paint: 0x1f7f73, r: .34,
    nose: .56, cowl: .80, ws0: .31, ws1: .47, roof: 1.23, r1: .59, bw: .87, deck: .99, tail: .97, cabinW: .76, intakes: true }
];

const smooth = (a, b, t) => { t = Math.min(1, Math.max(0, (t - a) / (b - a))); return t * t * (3 - 2 * t); };
function piecewise(points, x) {
  for (let i = 1; i < points.length; i++) if (x <= points[i][0]) {
    const [x0, y0] = points[i - 1], [x1, y1] = points[i], t = smooth(0, 1, (x - x0) / (x1 - x0 || 1));
    return y0 + (y1 - y0) * t;
  }
  return points.at(-1)[1];
}
function superRing(cx, cy, w, h, n, seg, topScale = 1) {
  const out = [];
  for (let i = 0; i < seg; i++) {
    const a = i / seg * Math.PI * 2, c = Math.cos(a), s = Math.sin(a);
    const x = Math.sign(c) * Math.abs(c) ** (2 / n) * w * (s > 0 ? 1 - (1 - topScale) * s : 1);
    const y = Math.sign(s) * Math.abs(s) ** (2 / n) * h;
    out.push([x, cy + y]);
  }
  return out;
}
// Surface lissée à partir d'anneaux (x latéral, y hauteur) répartis le long de z.
function loft(rings, zs, material) {
  const seg = rings[0].length, pos = [], idx = [];
  rings.forEach((ring, i) => ring.forEach(([x, y]) => pos.push(x, y, zs[i])));
  for (let i = 0; i < rings.length - 1; i++) for (let j = 0; j < seg; j++) {
    const a = i * seg + j, b = i * seg + (j + 1) % seg, c = a + seg, d = b + seg;
    idx.push(a, c, b, b, c, d);
  }
  // Bouchons avant et arrière
  for (const [i, flip] of [[0, true], [rings.length - 1, false]]) {
    const center = pos.length / 3; let cx = 0, cy = 0;
    rings[i].forEach(([x, y]) => { cx += x / seg; cy += y / seg; });
    pos.push(cx, cy, zs[i]);
    for (let j = 0; j < seg; j++) { const a = i * seg + j, b = i * seg + (j + 1) % seg; flip ? idx.push(center, b, a) : idx.push(center, a, b); }
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); g.setIndex(idx); g.computeVertexNormals();
  return new THREE.Mesh(g, material);
}

export function buildCar(spec) {
  const car = new THREE.Group(); car.name = spec.name;
  const { L, W, r } = spec, half = W / 2, N = 72, seg = 48;
  const paint = new THREE.MeshPhysicalMaterial({ color: spec.paint, metalness: .55, roughness: .28, clearcoat: 1, clearcoatRoughness: .08 });
  const glass = new THREE.MeshPhysicalMaterial({ color: 0x0c1218, metalness: .2, roughness: .05, clearcoat: 1 });
  const black = new THREE.MeshStandardMaterial({ color: 0x0b0b0c, roughness: .7 });
  const trim = new THREE.MeshStandardMaterial({ color: 0x1b1c1f, roughness: .45, metalness: .3 });
  const chrome = new THREE.MeshStandardMaterial({ color: 0xb8bcc2, roughness: .22, metalness: 1 });
  const lamp = new THREE.MeshStandardMaterial({ color: 0xffffff, emissive: 0xf4f7ff, emissiveIntensity: 1.4, roughness: .1 });
  const tail = new THREE.MeshStandardMaterial({ color: 0x8a0606, emissive: 0xd01010, emissiveIntensity: 1.2, roughness: .2 });
  const z = x => L / 2 - x * L; // avant vers +Z
  const fx = (1 - spec.wb) / 2 + .02, rx = fx + spec.wb; // essieux (fraction de longueur)
  const clear = .13;
  const belt = x => piecewise([[0, spec.nose], [.07, spec.nose + .06], [spec.ws0, spec.cowl], [spec.bw, spec.deck], [.97, spec.tail + .02], [1, spec.tail - .04]], x);
  const bottom = x => clear + .10 * (1 - smooth(0, .12, x)) + .08 * smooth(.9, 1, x);
  const widthAt = x => {
    const ends = smooth(0, spec.roundNose ? .16 : spec.sharp ? .06 : .10, x) * (1 - .55 * smooth(.92, 1, x));
    const fenders = 1 + .035 * Math.exp(-(((x - fx) / .07) ** 2)) + .05 * Math.exp(-(((x - rx) / .08) ** 2));
    return half * (.55 + .45 * ends) * fenders * .97;
  };
  const n = spec.boxy || spec.sedan ? 5.5 : spec.sharp ? 4.6 : 3.6;
  const rings = [], zs = [];
  for (let i = 0; i <= N; i++) {
    const x = i / N, b = bottom(x), t = belt(x);
    rings.push(superRing(0, (b + t) / 2, widthAt(x), (t - b) / 2, n, seg, .92)); zs.push(z(x));
  }
  car.add(loft(rings, zs, paint));
  // Habitacle
  const cab = [], czs = [], CN = 40;
  for (let i = 0; i <= CN; i++) {
    const x = spec.ws0 + (spec.bw - spec.ws0) * i / CN;
    const roof = piecewise([[spec.ws0, belt(spec.ws0) + .02], [spec.ws1, spec.roof], [spec.r1, spec.roof - .015], [spec.bw, belt(spec.bw) + .02]], x);
    const b0 = belt(x) - .04, h = Math.max(.02, roof - b0);
    cab.push(superRing(0, b0 + h / 2, widthAt(x) * spec.cabinW, h / 2, 3.2, seg, .74)); czs.push(z(x));
  }
  const cabin = loft(cab, czs, glass); car.add(cabin);
  // Toit couleur carrosserie (ou capote) au-dessus de l'habitacle
  const roofRings = [], rzs = [];
  for (let i = 0; i <= 16; i++) {
    const x = spec.ws1 + .01 + (spec.r1 - spec.ws1 - .02) * i / 16;
    roofRings.push(superRing(0, spec.roof - .03, widthAt(x) * spec.cabinW * .68, .035, 3, seg)); rzs.push(z(x));
  }
  car.add(loft(roofRings, rzs, spec.softTop ? black : paint));
  // Montants de pare-brise
  for (const s of [-1, 1]) {
    const a = new THREE.Vector3(s * widthAt(spec.ws0) * spec.cabinW * .97, belt(spec.ws0), z(spec.ws0));
    const b = new THREE.Vector3(s * widthAt(spec.ws1) * spec.cabinW * .70, spec.roof - .02, z(spec.ws1));
    const pillar = new THREE.Mesh(new THREE.CylinderGeometry(.028, .035, a.distanceTo(b), 8), paint);
    pillar.position.copy(a).add(b).multiplyScalar(.5); pillar.lookAt(b); pillar.rotateX(Math.PI / 2);
    // Rétroviseurs
    const mirror = new THREE.Mesh(new THREE.BoxGeometry(.06, .09, .16), paint);
    mirror.position.set(s * (widthAt(spec.ws0) * spec.cabinW + .09), belt(spec.ws0) + .1, z(spec.ws0) - .06);
  }
  // Roues et passages de roue
  for (const x of [fx, rx]) for (const s of [-1, 1]) {
    const wheel = new THREE.Group();
    const tire = new THREE.Mesh(new THREE.TorusGeometry(r * .78, r * .24, 16, 40), black); tire.rotation.y = Math.PI / 2; tire.scale.z = 1.2; wheel.add(tire);
    const rim = new THREE.Mesh(new THREE.CylinderGeometry(r * .62, r * .62, .2, 32), chrome); rim.rotation.z = Math.PI / 2; wheel.add(rim);
    for (let k = 0; k < 5; k++) {
      const spoke = new THREE.Mesh(new THREE.BoxGeometry(.205, r * 1.1, .05), trim);
      spoke.rotation.x = k / 5 * Math.PI * 2; wheel.add(spoke);
    }
    const hub = new THREE.Mesh(new THREE.CylinderGeometry(r * .14, r * .14, .21, 16), trim); hub.rotation.z = Math.PI / 2; wheel.add(hub);
    wheel.position.set(s * (widthAt(x) - .1), r, z(x)); car.add(wheel);
    rim.position.x = s * .015;
    const well = new THREE.Mesh(new THREE.CylinderGeometry(r * 1.12, r * 1.12, .3, 32, 1, true, 0, Math.PI), black);
    well.rotation.z = Math.PI / 2; well.rotation.y = 0; well.position.set(s * (widthAt(x) - .14), r + .02, z(x));
  }
  // Optiques
  for (const s of [-1, 1]) {
    const head = new THREE.Mesh(new THREE.BoxGeometry(.34, .055, .05), lamp);
    head.position.set(s * widthAt(.05) * .66, belt(.05) - .045, z(.05) + .02); head.rotation.y = s * -.35; car.add(head);
  }
  const tl = new THREE.Mesh(new THREE.BoxGeometry(W * .82, .06, .04), tail); tl.position.set(0, belt(.99) - .08, z(1) - .01); car.add(tl);
  // Calandre et diffuseur
  const grille = new THREE.Mesh(new THREE.BoxGeometry(W * (spec.boxy || spec.sedan ? .5 : .62), spec.boxy ? .2 : .13, .06), trim);
  grille.position.set(0, bottom(.03) + .12, z(.03) + .02); car.add(grille);
  const diff = new THREE.Mesh(new THREE.BoxGeometry(W * .7, .1, .1), trim); diff.position.set(0, bottom(1) + .06, z(1) + .03); car.add(diff);
  // Prises d'air latérales (moteur central)
  if (spec.intakes) for (const s of [-1, 1]) {
    const intake = new THREE.Mesh(new THREE.BoxGeometry(.03, .16, .42), trim);
    intake.position.set(s * (widthAt(.62) - .005), (belt(.62) + bottom(.62)) / 2 + .02, z(.62)); car.add(intake);
  }
  if (spec.wing) {
    const wing = new THREE.Mesh(new THREE.BoxGeometry(W * .82, .03, .26), trim); wing.position.set(0, spec.deck + .26, z(.95)); car.add(wing);
    for (const s of [-1, 1]) { const post = new THREE.Mesh(new THREE.BoxGeometry(.03, .26, .1), trim); post.position.set(s * .35, spec.deck + .13, z(.94)); car.add(post); }
  }
  if (spec.ducktail) { const lip = new THREE.Mesh(new THREE.BoxGeometry(W * .8, .035, .14), paint); lip.position.set(0, spec.tail + .03, z(.985)); lip.rotation.x = .25; car.add(lip); }
  // Échappements
  for (const s of spec.sedan || spec.boxy ? [-1, 1] : [-.25, .25]) {
    const pipe = new THREE.Mesh(new THREE.CylinderGeometry(.045, .045, .14, 16), chrome); pipe.rotation.x = Math.PI / 2;
    pipe.position.set(s * (spec.sedan || spec.boxy ? half * .6 : 1), bottom(1) + .07, z(1) - .02); car.add(pipe);
  }
  car.traverse(o => { if (o.isMesh) { o.castShadow = true; o.receiveShadow = true; } });
  return car;
}

export function render(renderer, spec, { size = 1024, view = 'three-quarter' } = {}) {
  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0xf2f2f2);
  const pmrem = new THREE.PMREMGenerator(renderer);
  scene.environment = pmrem.fromScene(new RoomEnvironment(renderer), .04).texture;
  const key = new THREE.DirectionalLight(0xffffff, 2.2); key.position.set(4, 7, 5); key.castShadow = true;
  key.shadow.mapSize.set(2048, 2048); Object.assign(key.shadow.camera, { left: -4, right: 4, top: 4, bottom: -4 }); scene.add(key);
  scene.add(new THREE.HemisphereLight(0xffffff, 0xd8d8d8, .6));
  const floor = new THREE.Mesh(new THREE.PlaneGeometry(40, 40), new THREE.ShadowMaterial({ opacity: .22 }));
  floor.rotation.x = -Math.PI / 2; floor.receiveShadow = true; scene.add(floor);
  const car = buildCar(spec); scene.add(car);
  const camera = new THREE.PerspectiveCamera(31, 1, .1, 100);
  const d = spec.L * 1.5;
  if (view === 'side') camera.position.set(d * 1.15, .75, 0);
  else camera.position.set(d * .80, 1.55, d * .95);
  camera.lookAt(0, .5, spec.L * .1);
  renderer.setSize(size, size); renderer.render(scene, camera);
  pmrem.dispose();
}
