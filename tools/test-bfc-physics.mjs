import fs from 'node:fs';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require=createRequire(import.meta.url);
const P=require('../bfc/physics.js');
const html=fs.readFileSync('bfc/index.html','utf8');
const start=html.indexOf('const detailedRapier =');
const stop='return exports;})();';
const end=html.indexOf(stop,start)+stop.length;
assert(start>=0&&end>start);
const R=new Function(html.slice(start,end)+'\nreturn detailedRapier;')();
await R.init();
const cfgStart=html.indexOf('const detailedCarConfig =');
const cfgEnd=html.indexOf('const detailedInput =',cfgStart);
const cfg=new Function(html.slice(cfgStart,cfgEnd)+'\nreturn detailedCarConfig;')();
cfg.driftAssist=true;
const car=new P.Vehicle(R,cfg,{height:()=>0,surface:()=>'asphalt',buildings:()=>[]});
const input={throttle:0,brake:0,steer:0,handbrake:false,abs:true,clutch:0};
for(let i=0;i<120;i++)car.step(input);
assert.equal(car.damage.front,0,'Normal suspension must not generate damage');
assert.equal(car.damage.engine,0,'Normal ground contact must not generate damage');
car.world.createCollider(R.ColliderDesc.cuboid(5,2,.25).setTranslation(0,2,15));
car.body.setLinvel(P.v(0,0,20),true);
for(let i=0;i<180;i++){
  car.step(input);
  const position=car.current.position;
  assert([position.x,position.y,position.z].every(Number.isFinite),'Finite position after collision');
}
assert(car.damage.front>0,'Expected frontal damage from wall collision');
assert(car.damage.engine>0,'Expected engine damage from frontal collision');
console.log('Real Rapier wall collision:',JSON.stringify(car.damage));
car.reset(0,0,0);
assert.equal(car.damage.front,0);
assert.equal(car.damage.engine,0);
for(let i=0;i<120;i++)car.step({...input,throttle:.6,steer:.2});
assert(car.wheels.every(w=>Number.isFinite(w.slip)&&Number.isFinite(w.slipAngle)));
console.log('Reset and powered steering smoke test passed.');
car.dispose();

function stopFrom100(surface) {
  const braking=new P.Vehicle(R,cfg,{height:()=>0,surface:()=>surface});
  for(let tick=0;tick<120;tick++)braking.step(input);
  const speed=100/3.6;
  braking.body.setLinvel(P.v(0,0,speed),true);
  for(const wheel of braking.wheels)wheel.omega=speed/wheel.radius;
  const origin=braking.body.translation().z;
  for(let tick=0;tick<120*8&&braking.body.linvel().z>.25;tick++)braking.step({...input,brake:1});
  const distance=braking.body.translation().z-origin;
  assert(Math.abs(braking.body.linvel().z)<.25,'The service brake must stop the car');
  assert.equal(braking.damage.front,0);
  braking.dispose();
  return distance;
}

const dry=stopFrom100('asphalt'),wet=stopFrom100('wet');
assert(dry>=34&&dry<39,`Dry stopping distance was ${dry.toFixed(2)} m`);
assert(wet>dry+8&&wet<56,`Wet stopping distance was ${wet.toFixed(2)} m`);
console.log(`100–0 km/h: ${dry.toFixed(1)} m dry and ${wet.toFixed(1)} m wet.`);
