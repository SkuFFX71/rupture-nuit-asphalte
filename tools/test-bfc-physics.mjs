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

function brakingRun(config, surface, kmh, steer=0) {
  const braking=new P.Vehicle(R,config,{height:()=>0,surface:()=>surface});
  for(let tick=0;tick<120;tick++)braking.step(input);
  const speed=kmh/3.6, gear=kmh<=100?3:4;
  braking.body.setLinvel(P.v(0,0,speed),true);
  for(const wheel of braking.wheels)wheel.omega=speed/wheel.radius;
  braking.transmission.gear=gear;
  braking.engine.omega=braking.wheels[2].omega*config.transmission.forwardRatios[gear-1]*config.transmission.finalDrive;
  const origin=braking.body.translation();
  let distance=0, maxSideslip=0, position=origin;
  const brakingInput={...input,brake:1,steer};
  for(let tick=0;tick<120*10;tick++){
    braking.step(brakingInput);
    const after=braking.body.translation();
    distance+=Math.hypot(after.x-position.x,after.z-position.z);
    position=after;
    const velocity=braking.body.linvel(), horizontalSpeed=Math.hypot(velocity.x,velocity.z);
    if(horizontalSpeed<.25)break;
    if(horizontalSpeed>5){
      const heading=P.rotate(braking.body.rotation(),P.v(0,0,1));
      const angle=Math.atan2(velocity.x*heading.z-velocity.z*heading.x,velocity.x*heading.x+velocity.z*heading.z);
      maxSideslip=Math.max(maxSideslip,Math.abs(angle));
    }
  }
  const velocity=braking.body.linvel();
  assert(Math.hypot(velocity.x,velocity.z)<.25,'The service brake must stop the car');
  assert.equal(braking.damage.front,0);
  braking.dispose();
  return {distance, lateral:position.x-origin.x, maxSideslip};
}

const dry=brakingRun(cfg,'asphalt',100), wet=brakingRun(cfg,'wet',100), grass=brakingRun(cfg,'grass',100);
const fast=brakingRun(cfg,'asphalt',160), turning=brakingRun(cfg,'asphalt',100,.15);
console.log(`100–0 km/h: ${dry.distance.toFixed(1)} m dry, ${wet.distance.toFixed(1)} m wet, ${grass.distance.toFixed(1)} m grass.`);
console.log(`160–0 km/h: ${fast.distance.toFixed(1)} m dry. Braking while steering: ${(turning.maxSideslip*180/Math.PI).toFixed(1)}° maximum sideslip.`);
// Valeurs réelles : une M3 E46 s'arrête de 100 km/h en 35 à 37 m environ sur sec.
assert(dry.distance>=33&&dry.distance<39,`Dry stopping distance was ${dry.distance.toFixed(2)} m`);
assert(fast.distance>=85&&fast.distance<105,`160 km/h stopping distance was ${fast.distance.toFixed(2)} m`);
assert(wet.distance>dry.distance+8&&wet.distance<65,`Wet stopping distance was ${wet.distance.toFixed(2)} m`);
assert(grass.distance>wet.distance+5,`Grass stopping distance was ${grass.distance.toFixed(2)} m`);
assert(Math.abs(dry.lateral)<.1&&Math.abs(fast.lateral)<.1,'Straight braking must hold a line');
assert(Math.abs(turning.lateral)>.5&&turning.maxSideslip<.2,'The car must follow steering under braking without spinning');

function tractionRun({surface=()=>'grass', height=()=>0, seconds=4, throttle=1, steer=0, reverse=false}) {
  const vehicle=new P.Vehicle(R,cfg,{height,surface});
  for(let tick=0;tick<P.HZ;tick++)vehicle.step(input);
  const origin=vehicle.body.translation(), contacted=new Set();
  let peakSlip=0,timeTo50=Infinity,timeTo80=Infinity;
  for(let tick=0;tick<P.HZ*seconds;tick++){
    vehicle.step({...input,throttle,steer:tick<P.HZ?0:steer,reverse});
    const speed=vehicle.body.linvel();
    const kmh=Math.hypot(speed.x,speed.z)*3.6;
    if(kmh>=50&&timeTo50===Infinity)timeTo50=(tick+1)/P.HZ;
    if(kmh>=80&&timeTo80===Infinity)timeTo80=(tick+1)/P.HZ;
    for(const wheel of vehicle.wheels){
      if(!wheel.hit||wheel.load<300)continue;
      contacted.add(wheel.surface);
      if(!wheel.front)peakSlip=Math.max(peakSlip,Math.abs(wheel.slip));
    }
  }
  const velocity=vehicle.body.linvel(),position=vehicle.body.translation();
  const heading=P.rotate(vehicle.body.rotation(),P.v(0,0,1));
  vehicle.dispose();
  return {kmh:Math.hypot(velocity.x,velocity.z)*3.6,x:position.x-origin.x,z:position.z-origin.z,
    yaw:Math.atan2(heading.x,heading.z),peakSlip,timeTo50,timeTo80,contacted};
}

const roadLaunch=tractionRun({surface:()=>'asphalt',seconds:6});
const grassLaunch=tractionRun({seconds:6});
const hill=tractionRun({height:(x,z)=>.16*z+.08*x});
const grassTurn=tractionRun({throttle:.65,steer:.38});
const grassReverse=tractionRun({throttle:.6,reverse:true,seconds:2});
const crossing=tractionRun({surface:(x,z)=>z<7?'grass':'asphalt',throttle:.67});
// Herbe réelle : adhérence ~0,45 et résistance au roulement plus forte que le bitume.
assert(grassLaunch.kmh<roadLaunch.kmh*.7&&grassLaunch.kmh>30,
  `Grass must be clearly slower than asphalt but still drivable (${grassLaunch.kmh.toFixed(1)} vs ${roadLaunch.kmh.toFixed(1)} km/h after 6 s)`);
assert(hill.z>2.5&&hill.peakSlip<.5,'The car must climb a grassy slope from rest');
assert(grassTurn.x>3&&grassTurn.yaw>.35&&grassTurn.yaw<1.5,'Steering must remain effective on grass');
assert(grassReverse.z<-2&&grassReverse.peakSlip<.35,'Reverse must develop traction on grass');
assert(crossing.contacted.has('grass')&&crossing.contacted.has('asphalt')&&crossing.peakSlip<.40,
  'Returning to asphalt with the throttle pressed must avoid a large surge in rear-wheel slip');
console.log(`After 6 s: ${roadLaunch.kmh.toFixed(1)} km/h on asphalt, ${grassLaunch.kmh.toFixed(1)} km/h on grass.`);
console.log(`Grass traction: ${hill.kmh.toFixed(1)} km/h after 4 s on a 16% grassy climb, `+
  `${(crossing.peakSlip*100).toFixed(0)}% peak rear slip through the transition.`);


// Actual Rapier high-speed steering sweep, including a deliberate rear-slip disturbance.
function cornerRun(kmh,command,{drift=false,disturb=false,throttle=.35,esc='on',directSteer=false}={}){
 const config=structuredClone(cfg);config.driftAssist=drift;
 const v=new P.Vehicle(R,config,{height:()=>0,surface:()=>'asphalt',buildings:()=>[]});
 for(let i=0;i<120;i++)v.step(input);
 const speed=kmh/3.6;
 v.body.setLinvel(P.v(disturb?speed*.15:0,0,speed),true);
 if(disturb)v.body.setAngvel(P.v(0,-.55,0),true);
 for(const wheel of v.wheels)wheel.omega=speed/wheel.radius;
 const gear=Math.min(config.transmission.forwardRatios.length,kmh>120?4:3);
 v.transmission.gear=gear;
 v.engine.omega=v.wheels[2].omega*config.transmission.forwardRatios[gear-1]*config.transmission.finalDrive;
 let peak=0,settled=0,maxRack=0,final=0,heading=0;
 for(let i=0;i<360;i++){
  v.step({...input,steer:disturb?0:command,throttle,esc,directSteer});
  const velocity=v.body.linvel(),f=P.rotate(v.body.rotation(),P.v(0,0,1));
  final=Math.abs(Math.atan2(velocity.x*f.z-velocity.z*f.x,velocity.x*f.x+velocity.z*f.z));
  peak=Math.max(peak,final);if(i>=240)settled=Math.max(settled,final);
  maxRack=Math.max(maxRack,Math.abs(v.rack));heading=Math.atan2(f.x,f.z);
  assert(Number.isFinite(final)&&Number.isFinite(v.rack),'High speed finite');
 }
 const finalSpeed=Math.hypot(v.body.linvel().x,v.body.linvel().z)*3.6;
 v.dispose();return {kmh,command,peak,settled,final,maxRack,heading,finalSpeed};
}
for(const speed of [90,130,160]){
 const run=cornerRun(speed,.8);
 console.log('Road corner:',JSON.stringify(run));
 assert(run.peak<.30,'High-speed road sideslip exceeds 17 degrees');
 assert(run.settled<.23,'Persistent high-speed sideslip');
 assert(run.finalSpeed>speed*.60,'Stability must not simply stop the vehicle');
 assert(Math.abs(run.heading)>.12,'Vehicle must still turn');
}
const disturbed=cornerRun(130,0,{disturb:true,throttle:.1});
console.log('Rear-slide recovery:',JSON.stringify(disturbed));
assert(disturbed.final<.10,'Slide must recover to less than 6 degrees');
assert.equal(disturbed.maxRack,0,'ESP must never steer for the driver: it only brakes and cuts power');
const disturbedOff=cornerRun(130,0,{disturb:true,throttle:.1,esc:'off'});
console.log('Rear-slide with ESP off:',JSON.stringify(disturbedOff));
assert(disturbedOff.peak>disturbed.peak,'With ESP off the slide must grow more than with ESP on');
const keyboard=cornerRun(130,.5), wheel=cornerRun(130,.05,{directSteer:true});
console.log(`Steering at 130 km/h: keyboard 50% -> ${(keyboard.maxRack*180/Math.PI).toFixed(2)}°, wheel 5% -> ${(wheel.maxRack*180/Math.PI).toFixed(2)}°`);
assert(Math.abs(wheel.maxRack-.05*cfg.steering.maxWheelAngle)<.004,'A physical wheel must steer 1:1 like a fixed-ratio rack');
console.log('High-speed road stability checks passed');

// Turbo : la pression (donc le couple) arrive avec un temps de réponse, pas instantanément.
{
 const config=structuredClone(cfg);config.driftAssist=false;
 config.engine.turbo={share:.46,spoolRpm:1100,fullRpm:1500,response:.4};
 const v=new P.Vehicle(R,config,{height:()=>0,surface:()=>'asphalt',buildings:()=>[]});
 for(let i=0;i<120;i++)v.step(input);
 const speed=60/3.6;v.body.setLinvel(P.v(0,0,speed),true);for(const w of v.wheels)w.omega=speed/w.radius;
 v.transmission.gear=3;v.engine.omega=v.wheels[2].omega*config.transmission.forwardRatios[2]*config.transmission.finalDrive;
 const boostAt=[];for(let i=1;i<=240;i++){v.step({...input,throttle:1});if(i===12||i===60||i===240)boostAt.push(v.engine.boost)}
 v.dispose();
 console.log(`Turbo pressure after 0.1 s / 0.5 s / 2 s: ${boostAt.map(b=>(b*100).toFixed(0)+'%').join(' / ')}`);
 assert(boostAt[0]<.4&&boostAt[1]>.6&&boostAt[2]>.95,'Turbo pressure must build up over a few tenths of a second');
}

// Radiateur détruit : le moteur surchauffe en charge et passe en puissance réduite.
{
 const config=structuredClone(cfg);config.driftAssist=false;
 const v=new P.Vehicle(R,config,{height:()=>0,surface:()=>'asphalt',buildings:()=>[]});
 for(let i=0;i<120;i++)v.step(input);
 v.damage.radiator=1;let seconds=0;
 // Moteur en charge : pédale d'accélérateur enfoncée, embrayage débrayé.
 for(let i=0;i<P.HZ*120&&!v.engine.overheating;i++){v.step({...input,throttle:1,clutch:1});seconds=(i+1)/P.HZ;}
 console.log(`Destroyed radiator: overheating after ${seconds.toFixed(0)} s at ${v.engine.temperature.toFixed(0)} °C`);
 assert(v.engine.overheating&&seconds>10,'A destroyed radiator must overheat the engine after a while, not instantly');
 const healthy=new P.Vehicle(R,config,{height:()=>0,surface:()=>'asphalt',buildings:()=>[]});
 for(let i=0;i<P.HZ*60;i++)healthy.step({...input,throttle:1,clutch:1});
 assert(!healthy.engine.overheating&&healthy.engine.temperature<95,'A healthy engine stays around 90 °C');
 v.dispose();healthy.dispose();
}
