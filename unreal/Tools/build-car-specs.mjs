// Builds unreal/Career/cars.json: real manufacturer figures for every playable car,
// taken from the browser version's catalogue (bfc/index.html, with sources), plus the
// garage upgrade catalogue. Run: node unreal/Tools/build-car-specs.mjs
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';

const root = path.resolve(path.dirname(new URL(import.meta.url).pathname), '../..');
const html = fs.readFileSync(path.join(root, 'bfc/index.html'), 'utf8');
const between = (start, end) => {
  const a = html.indexOf(start); if (a < 0) throw Error('Missing ' + start);
  const b = html.indexOf(end, a); if (b < 0) throw Error('Missing end of ' + start);
  return html.slice(a + start.length, b);
};
const catalog = JSON.parse(between('const careerCatalog=', ';\n'));
const transmission = vm.runInNewContext('(' + between('const transmission=', ';\n') + ')');
const cars = vm.runInNewContext('[' + between('const cars=[', '].concat(') + ']');
cars.push(catalog.starter);
// Missing from the browser catalogue: BMW 316i E46 (N42, 2001-2005 saloon).
cars.push({id:'bmw-316i', name:'BMW 316i E46', brand:'BMW', year:2002, engine:'N42 · 4 en ligne 1,8 L atmosphérique', cyl:4,
  hp:115, torque:175, torqueRpm:3750, powerRpm:5500, red:6500, mass:1300, top:206, length:4.471, width:1.739, height:1.415,
  wheelbase:2.725, final:3.38, box:'manual5', ratios:[4.23,2.52,1.66,1.22,1.0], grip:.97, frontWeight:.50, dragArea:.64,
  source:'https://zeperfs.com/en/fiche2187-bmw-316-i.htm'});

const stems = {'m3-e46':'bmw-m3-e46','m2-f87':'bmw-m2-f87','m4-g82':'bmw-m4-g82','m3-e92':'bmw-m3-e92','m5-f90':'bmw-m5-f90',
  'golf-r20':'volkswagen-golf-r','rs3-8y':'audi-rs3-8y','c63-s':'mercedes-amg-c63-s','911-gt3':'porsche-911-gt3',
  'a110-s':'alpine-a110-s','supra-a90':'toyota-gr-supra-a90','mustang-dh':'ford-mustang-dark-horse','corvette-c8':'chevrolet-corvette-c8',
  'm3-e30':'bmw-m3-e30','mx5-nd':'mazda-mx5-nd','emira-v6':'lotus-emira-v6','458-italia':'ferrari-458-italia',
  'bmw-116i':'bmw-116i-e87','bmw-316i':'bmw-316i-e46'};
const prices = {...catalog.prices, 'bmw-316i': 2900};
const turbo = c => /turbo|compresseur/i.test(c.engine);

const out = {};
for (const c of cars) {
  const stem = stems[c.id]; if (!stem) continue;
  const ratios = c.ratios || transmission[c.box];
  if (!ratios) throw Error('No gearbox for ' + c.id);
  // Torque curve (rpm, Nm) from the published peak torque band and peak power.
  const powerTorque = c.hp * 735.5 / (2 * Math.PI * c.powerRpm / 60);
  const idle = 850, peakEnd = Math.max(c.torqueEnd || c.torqueRpm, c.torqueRpm);
  const curve = [[idle, Math.round(c.torque * (turbo(c) ? .55 : .5))], [c.torqueRpm, c.torque]];
  if (peakEnd > c.torqueRpm + 50) curve.push([peakEnd, c.torque]);
  if (c.powerRpm > peakEnd + 50) curve.push([c.powerRpm, Math.round(powerTorque)]);
  if (c.red > c.powerRpm + 50) curve.push([c.red, Math.round(powerTorque * .93)]);
  const frontDrive = c.frontDrive ?? 0;
  out[stem] = {
    name: c.name, brand: c.brand, year: c.year, engine: c.engine, cylinders: c.cyl || 4, turbo: turbo(c), hp: c.hp, torque: c.torque, mass: c.mass,
    top: c.top, limited: !!c.limited, redline: c.red, ratios, final: c.final, tyreRadius: c.radius || .329,
    frontDrive, drive: frontDrive > .9 ? 'Traction' : frontDrive > 0 ? 'Intégrale' : 'Propulsion',
    gearbox: c.box || 'manual6', grip: c.grip || 1, frontWeight: c.frontWeight || .5, dragArea: c.dragArea || .72,
    downforce: (c.frontAero || 0) + (c.rearAero || 0), torqueCurve: curve,
    price: Math.round((prices[c.id] || 20000) / 10) * 10, source: c.source,
  };
}
const missing = Object.values(stems).filter(s => !out[s]);
if (missing.length) throw Error('Missing specs: ' + missing.join(', '));

// Garage upgrades: each level gives multipliers; price scales with the car's value.
const upgrades = [
  {id:'engine', label:'Moteur', levels:[
    {name:'De série', price:0, torque:1},
    {name:'Admission et échappement sport', price:1800, torque:1.06},
    {name:'Reprogrammation stage 1', price:3400, torque:1.12},
    {name:'Préparation stage 2', price:6800, torque:1.22}]},
  {id:'transmission', label:'Transmission', levels:[
    {name:'De série', price:0, final:1},
    {name:'Embrayage renforcé et pont court', price:1400, final:1.07},
    {name:'Boîte à rapports rapprochés', price:3600, final:1.12, shift:.6}]},
  {id:'weight', label:'Allègement', levels:[
    {name:'De série', price:0, mass:1},
    {name:'Sièges baquets et batterie légère', price:1200, mass:.97},
    {name:'Allègement course', price:4200, mass:.92}]},
  {id:'tires', label:'Pneus', levels:[
    {name:'Route', price:0, grip:1},
    {name:'Sport', price:950, grip:1.05},
    {name:'Semi-slick', price:2300, grip:1.11}]},
  {id:'brakes', label:'Freins', levels:[
    {name:'De série', price:0, brake:1},
    {name:'Disques et plaquettes sport', price:850, brake:1.15},
    {name:'Kit piste 6 pistons', price:2400, brake:1.32}]},
  {id:'suspension', label:'Suspension', levels:[
    {name:'De série', price:0, grip:1},
    {name:'Ressorts courts et amortisseurs sport', price:1300, grip:1.03},
    {name:'Combinés filetés piste', price:2900, grip:1.06}]},
];
const result = {version: 1, cars: out, upgrades, priceScale: catalog.carPriceMultiplier || 1};
fs.writeFileSync(path.join(root, 'unreal/Career/cars.json'), JSON.stringify(result, null, 1) + '\n');
console.log('Car specs:', Object.keys(out).length, 'cars,', upgrades.length, 'upgrade groups');
