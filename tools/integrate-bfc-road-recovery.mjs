import fs from 'node:fs';
import vm from 'node:vm';
import assert from 'node:assert/strict';
const path='bfc/index.html';
let c=fs.readFileSync(path,'utf8');
const recovery=`function recoverBfcRoad(){
 if(!bfcRegion||!detailedVehicle||bfcWalker)return false;
 const x=player.x,z=player.z,heading=player.heading;
 let road=null;
 for(const radius of [60,170,950]){
   let best=Infinity;
   bfcRegion.eachRoad(x,z,radius,(ax,az,bx,bz,meta)=>{
     if((meta&255)>7||((meta>>>24)&4))return;
     const dx=bx-ax,dz=bz-az,len=dx*dx+dz*dz;
     if(!len)return;
     const t=Math.max(0,Math.min(1,((x-ax)*dx+(z-az)*dz)/len));
     const px=ax+dx*t,pz=az+dz*t,d=Math.hypot(px-x,pz-z);
     if(d>radius||d>=best)return;
     best=d;road={x:px,z:pz,yaw:Math.atan2(dx,dz)};
   });
   if(road)break;
 }
 if(!road)return false;
 let yaw=road.yaw;
 if(Math.cos(yaw-heading)<0)yaw+=Math.PI;
 const vehicle=detailedVehicle,damage=vehicle.damage?{...vehicle.damage}:null;
 vehicle.reset(road.x-bfcOriginX,road.z-bfcOriginZ,yaw);
 if(damage){vehicle.damage=damage;vehicle.damageRevision++;}
 player.x=road.x;player.z=road.z;player.heading=yaw;
 player.altitude=vehicle.current.position.y;player.v=player.u=0;
 player.gLat=0;player.gripLimited=false;
 resetPadInputs();
 return true;
}
`;
function swap(a,b){assert.equal(c.split(a).length,2,'Missing or ambiguous anchor: '+a.slice(0,100));c=c.replace(a,b);}
if(!c.includes('function recoverBfcRoad(){')){
 swap("function press(code){",recovery+"function press(code){");
 swap("if(code==='KeyR'&&careerRace){careerStartRace(careerRace.event);return}","if(code==='KeyR'&&!bfcWalker){recoverBfcRoad();return}");
 swap("if(hit(3)&&bfcWalker)press('KeyF');","if(hit(15)&&bfcWalker)press('KeyF');");
 swap("  padInput.steer=normalizeStick(stickX)+(Number(Boolean(padButtons[14]))-Number(Boolean(padButtons[15])));",`  if(isBfcActive()&&hit(15)){resetPadInputs();press('KeyF');return;}
  if(isBfcActive()&&hit(3)){recoverBfcRoad();return;}
  padInput.steer=normalizeStick(stickX)+(isBfcActive()?0:Number(Boolean(padButtons[14]))-Number(Boolean(padButtons[15])));`);
 swap("Y / △ · véhicule<br>En voiture : stick gauche ou croix · direction","Croix droite · véhicule<br>En voiture : stick gauche · direction");
 swap("Y / △ · remettre sur la piste","Y / △ · remettre sur la route proche · croix droite · entrer/sortir");
 swap("Y · véhicule<br>Clavier","Croix droite · véhicule<br>Clavier");
}
for(const m of c.matchAll(/<script(?:\s[^>]*)?>([\s\S]*?)<\/script>/g))if(m[1].trim())new vm.Script(m[1]);
const start=c.indexOf('function recoverBfcRoad(){'),end=c.indexOf('function press(code){',start);
assert.ok(start>=0&&end>start);
const run=new Function('assert',`const player={x:5,z:20,heading:Math.PI,v:9,u:2}, bfcOriginX=100,bfcOriginZ=200;
let bfcWalker=null,called=0,cleared=0,roads=[[0,0,0,100,1],[4,0,4,100,8],[6,0,6,100,1]];
const bfcRegion={eachRoad(x,z,r,visit){roads.forEach(a=>visit(...a));}};
const detailedVehicle={damage:{front:.5,engine:.2},damageRevision:1,current:{position:{y:12}},reset(x,z,yaw){called++;this.args=[x,z,yaw];this.damage={front:0,engine:0};this.damageRevision++;}};
function resetPadInputs(){cleared++;}
`+c.slice(start,end)+`
assert.equal(recoverBfcRoad(),true);assert.equal(player.x,6);assert.equal(player.z,20);assert.equal(player.v,0);assert.equal(player.u,0);assert.equal(detailedVehicle.args[0],-94);assert.equal(detailedVehicle.args[1],-180);assert.ok(Math.abs(detailedVehicle.args[2]-Math.PI)<1e-8);assert.equal(detailedVehicle.damage.front,.5);assert.equal(cleared,1);
roads=[];assert.equal(recoverBfcRoad(),false);assert.equal(called,1);
bfcWalker={};assert.equal(recoverBfcRoad(),false);
`);run(assert);
assert.ok(c.includes("if(isBfcActive()&&hit(3)){recoverBfcRoad();return;}"));
assert.ok(c.includes("if(hit(15)&&bfcWalker)press('KeyF');"));
fs.writeFileSync(path,c);
console.log('Road recovery, damage retention, controller mapping and syntax checks passed.');
