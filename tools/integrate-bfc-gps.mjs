import fs from 'node:fs';
import vm from 'node:vm';
import assert from 'node:assert/strict';
const path='bfc/index.html';
let c=fs.readFileSync(path,'utf8');
const adapter = `globalThis.ruptureGpsAdapter={
 actor(region){
   if(!isBfcActive()||bfcRegion!==region||status!=='racing'||bfcWalker||careerRace)return null;
   return player;
 },
 canTeleport(region){return Boolean(this.actor(region)&&detailedVehicle&&!bfcInterior);},
 async teleport(region,p){
   if(!this.canTeleport(region))throw Error('Téléportation disponible en exploration, en voiture.');
   const vehicle=detailedVehicle;
   await region.preload(p.x,p.z);
   if(!this.canTeleport(region)||vehicle!==detailedVehicle)throw Error('Le mode de jeu a changé.');
   const spawn=region.chooseSpawn(p.x,p.z);
   if(Math.hypot(spawn.x-p.x,spawn.z-p.z)>950)throw Error('Aucune route suffisamment proche.');
   const damage=vehicle.damage?{...vehicle.damage}:null;
   vehicle.reset(spawn.x-bfcOriginX,spawn.z-bfcOriginZ,spawn.angle);
   if(damage){vehicle.damage=damage;vehicle.damageRevision++;}
   player.x=spawn.x;player.z=spawn.z;player.heading=spawn.angle;
   player.altitude=vehicle.current.position.y;player.v=player.u=0;
   player.gLat=0;player.gripLimited=false;
   resetPadInputs();
   region.update(spawn.x,spawn.z,true);
 }
};
`;
if(!c.includes('globalThis.ruptureGpsAdapter={')){
 const anchor='function press(code){';
 assert.equal(c.split(anchor).length,2,'GPS integration anchor changed');
 c=c.replace(anchor,adapter+anchor);
 // Refresh the existing dynamic region import when the browser loads this build.
 c=c.replace(/region\.js\?v=[a-zA-Z0-9._-]+/g,'region.js?v=0.5.22-gps');
}
for(const m of c.matchAll(/<script(?:\s[^>]*)?>([\s\S]*?)<\/script>/g))if(m[1].trim())new vm.Script(m[1]);
const gps=await import('data:text/javascript;base64,'+Buffer.from(fs.readFileSync('bfc/gps.js','utf8')).toString('base64'));
const origin=[850000,6670000],p=gps.project(4.85,46.78,origin),ll=gps.unproject(p.x,p.z,origin);
assert.ok(Math.abs(ll[0]-4.85)<1e-8&&Math.abs(ll[1]-46.78)<1e-8);
const centre=gps.project(3,46.5,[0,0]);assert.ok(Math.abs(centre.x-700000)<.01&&Math.abs(centre.z-6600000)<.01);
const m=gps.routeMetrics([{x:0,z:0},{x:0,z:100},{x:100,z:100}],{x:0,z:40});
assert.equal(m.remaining,160);assert.equal(m.gap,0);
const run=new Function('assert',`const region={preload:async()=>{},chooseSpawn:()=>({x:100,z:200,angle:1}),update(){this.updated=true}};
const bfcRegion=region,bfcOriginX=10,bfcOriginZ=20,player={x:0,z:0};
let status='racing',bfcWalker=null,careerRace=null,bfcInterior=null;
const isBfcActive=()=>true,resetPadInputs=()=>{};
const detailedVehicle={damage:{front:.5},damageRevision:0,current:{position:{y:12}},reset(x,z,a){this.args=[x,z,a];this.damage={front:0}}};
`+adapter+`return (async()=>{const a=globalThis.ruptureGpsAdapter;assert.ok(a.canTeleport(region));await a.teleport(region,{x:100,z:200});assert.deepEqual(detailedVehicle.args,[90,180,1]);assert.equal(detailedVehicle.damage.front,.5);assert.equal(player.x,100);assert.equal(player.altitude,12);assert.ok(region.updated);careerRace={};assert.equal(a.canTeleport(region),false);})()`);
await run(assert);delete globalThis.ruptureGpsAdapter;
fs.writeFileSync(path,c);
console.log('GPS syntax, Lambert-93, distance and teleport adapter checks passed.');
