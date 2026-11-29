import fs from 'node:fs';
import vm from 'node:vm';
import assert from 'node:assert/strict';
const patch=function patch(c) {
  function swap(a,b){if(!c.includes(a))throw new Error("Missing anchor: "+a.slice(0,120));c=c.replace(a,b);}
  function replaceFunction(name,next,body){const a=c.indexOf("function "+name+"("),b=c.indexOf("\nfunction "+next+"(",a);if(a<0||b<a)throw new Error("Missing functions "+name+" / "+next);c=c.slice(0,a)+body+"\n"+c.slice(b);}
  if(c.includes("const walkPad="))return c;
  swap("const padInput={steer:0,gas:0,brake:0,hand:false};",`const padInput={steer:0,gas:0,brake:0,hand:false};
const walkPad={x:0,y:0,lookX:0,lookY:0,jump:false};
function radialWalkStick(x,y){
 const m=Math.hypot(x,y);
 if(m<=.16)return [0,0];
 const strength=clamp((m-.16)/.84,0,1);
 return [x/m*strength,y/m*strength];
}`);
  swap(" padInput.steer=padInput.gas=padInput.brake=0;padInput.hand=false;\n}",` padInput.steer=padInput.gas=padInput.brake=0;padInput.hand=false;
 walkPad.x=walkPad.y=walkPad.lookX=walkPad.lookY=0;walkPad.jump=false;
}`);
  swap(" if(status==='racing'){\n  padInput.steer=normalizeStick(stickX)",` if(status==='racing'){
  if(isBfcActive()&&bfcWalker){
   padInput.steer=padInput.gas=padInput.brake=0;padInput.hand=false;
   [walkPad.x,walkPad.y]=radialWalkStick(stickX,stickY);
   [walkPad.lookX,walkPad.lookY]=radialWalkStick(pad.axes[2]||0,pad.axes[3]||0);
   if(hit(0))walkPad.jump=true;
   if(hit(1)){bfcWalker.crouched=!bfcWalker.crouched;if(bfcWalker.crouched)bfcWalker.sprint=false;}
   if(hit(10)){bfcWalker.sprint=!bfcWalker.sprint;if(bfcWalker.sprint)bfcWalker.crouched=false;}
   if(hit(11)){bfcWalker.orbit=bfcWalker.heading;bfcWalker.pitch=.33;}
   if(hit(2))press('KeyE');
   if(hit(3)&&bfcWalker)press('KeyF');
   if(hit(8))press('KeyM');
   if(hit(9))press('Escape');
   padUsingRace=true;
   return;
  }
  walkPad.x=walkPad.y=walkPad.lookX=walkPad.lookY=0;walkPad.jump=false;
  padInput.steer=normalizeStick(stickX)`);
  swap("  const legs=[];\n  for(const side of [-1,1]){", "  const legs=[],arms=[];\n  for(const side of [-1,1]){");
  swap("    box(group,coat,.13,.53,.16,side*.263,1.18,0);","    const arm=new THREE.Group();arm.position.set(side*.263,1.43,0);group.add(arm);\n    box(arm,coat,.13,.53,.16,0,-.25,0);arms.push(arm);");
  swap("  group.userData.legs=legs;\n  return group;", "  group.userData.legs=legs;group.userData.arms=arms;\n  return group;");
  replaceFunction("stepBfcWalking","renderBfcWalking",`function stepBfcWalking(dt) {
  const point=bfcWalker;
  if(!point||dt<=0)return;
  point.orbit-=(walkPad.lookX||0)*2.65*dt;
  point.pitch=clamp((point.pitch??.33)+(walkPad.lookY||0)*1.75*dt,-.45,1.05);
  const fore=Number(down('ArrowUp','KeyW','KeyZ'))-Number(down('ArrowDown','KeyS'))-walkPad.y;
  const cross=Number(down('ArrowLeft','KeyA','KeyQ'))-Number(down('ArrowRight','KeyD'))-walkPad.x;
  const length=Math.max(1,Math.hypot(fore,cross));
  const crouched=Boolean(point.crouched);
  const running=!crouched&&(point.sprint||down('ShiftLeft','ShiftRight'));
  const speed=crouched?1.12:running?4.65+(careerProfile().training||0)*.025:2.24;
  const sin=Math.sin(point.orbit),cos=Math.cos(point.orbit);
  const vx=(sin*fore+cos*cross)*speed/length,vz=(cos*fore-sin*cross)*speed/length;
  const oldX=point.x,oldZ=point.z;
  const valid=bfcInterior?(a,b)=>Math.abs(a)<=bfcInterior.width/2-.36&&Math.abs(b)<=bfcInterior.depth/2-.37
    &&bfcRegion.scenery.roomClear(bfcInterior.furniture,a,b):(a,b)=>bfcRegion.scenery.walkingClear(a,b);
  if(vx&&valid(point.x+vx*dt,point.z))point.x+=vx*dt;
  if(vz&&valid(point.x,point.z+vz*dt))point.z+=vz*dt;
  point.speed=Math.hypot(point.x-oldX,point.z-oldZ)/dt;
  if(point.speed>.05){
    const target=Math.atan2(point.x-oldX,point.z-oldZ);
    const delta=Math.atan2(Math.sin(target-point.heading),Math.cos(target-point.heading));
    point.heading+=delta*(1-Math.exp(-18*dt));
  }
  const jumpHeld=down('Space');
  const jump=walkPad.jump||(jumpHeld&&!point.jumpHeld);
  walkPad.jump=false;point.jumpHeld=jumpHeld;
  point.jumpY=point.jumpY||0;point.jumpV=point.jumpV||0;
  if(jump&&!crouched&&point.jumpY<=0&&point.jumpV<=0)point.jumpV=4.2;
  if(point.jumpY>0||point.jumpV>0){
    point.jumpV-=9.81*dt;point.jumpY+=point.jumpV*dt;
    if(point.jumpY<=0){point.jumpY=0;point.jumpV=0;}
  }
  point.step+=dt*point.speed*(running?3.2:3.6);
  elapsed+=dt;
}
`);
  replaceFunction("renderBfcWalking","enterBfcInterior",`function renderBfcWalking(dt) {
  const p=bfcWalker,world=bfcInterior?.scene||bfcScene;
  const ground=bfcInterior?0:bfcHeight(p.x,p.z);
  const y=ground+(p.jumpY||0),s=Math.sin(p.orbit),c=Math.cos(p.orbit);
  const crouch=p.crouched?.65:1;
  bfcAvatar.position.set(p.x,y,p.z);bfcAvatar.rotation.y=p.heading;
  bfcAvatar.scale.y+=(crouch-bfcAvatar.scale.y)*(1-Math.exp(-15*dt));
  const amplitude=p.crouched?.20:p.speed>2.5?.66:.36;
  const swing=p.jumpY>0?.16:p.speed>.05?Math.sin(p.step)*amplitude:0;
  bfcAvatar.userData.legs.forEach((leg,i)=>{leg.rotation.x=swing*(i?-1:1);});
  bfcAvatar.userData.arms?.forEach((arm,i)=>{arm.rotation.x=-swing*(i?-1:1)*.9;});
  const far=bfcInterior?2.55:4.5,pitch=p.pitch??.33,reach=far*Math.cos(pitch),eye=p.crouched?.88:1.35;
  wanted.set(p.x-s*reach,y+eye+far*Math.sin(pitch),p.z-c*reach);
  if(bfcInterior){
    wanted.x=clamp(wanted.x,-bfcInterior.width/2+.13,bfcInterior.width/2-.13);
    wanted.z=clamp(wanted.z,-bfcInterior.depth/2+.13,bfcInterior.depth/2-.13);
    wanted.y=Math.max(.25,wanted.y);
  }else wanted.y=Math.max(bfcHeight(wanted.x,wanted.z)+.28,wanted.y);
  camera.position.lerp(wanted,1-Math.exp(-12*dt));
  camera.lookAt(p.x,y+eye,p.z);
  if(!bfcInterior)worldState.sky.position.copy(camera.position);
  renderer.render(world,camera);
}
`);
  swap("  const outside={...bfcWalker};","  const outside={...bfcWalker,jumpY:0,jumpV:0,jumpHeld:false};");
  swap("  if(code==='KeyP'&&bfcInterior){openBfcProperty();return true;}\n  return false;",`  if(code==='KeyP'&&bfcInterior){openBfcProperty();return true;}
  if(bfcWalker){
    if(code==='ControlLeft'||code==='ControlRight'){bfcWalker.crouched=!bfcWalker.crouched;if(bfcWalker.crouched)bfcWalker.sprint=false;return true;}
    if(code==='Space'){walkPad.jump=true;keys.add(code);return true;}
    if(code==='KeyM'){openWorldAtlas();return true;}
    if(['ArrowUp','ArrowDown','ArrowLeft','ArrowRight','KeyW','KeyZ','KeyS','KeyA','KeyQ','KeyD','ShiftLeft','ShiftRight'].includes(code)){keys.add(code);return true;}
    return true;
  }
  return false;`);
  swap("'KeyP','ShiftLeft','ShiftRight','F3'];","'KeyP','ShiftLeft','ShiftRight','ControlLeft','ControlRight','F3'];");
  swap("  const actor=bfcWalker;\n  $('event').textContent=",`  const actor=bfcWalker;
  $('speed').textContent=(actor.speed||0).toFixed(1);
  $('gear').textContent='m/s · '+(actor.jumpY>0?'Saut':actor.crouched?'Accroupi':actor.speed>2.5?'Course':'À pied');
  $('g-force').textContent='';$('vehicle-damage').textContent='';$('rev').value=0;
  $('event').textContent=`);
  swap("function drawHUD(){\n $('speed').textContent",`function drawHUD(){
 const hint=$('hint'),walking=isBfcActive()&&Boolean(bfcWalker);
 if(!hint.dataset.driveHint)hint.dataset.driveHint=hint.innerHTML;
 if(hint.dataset.walkMode!==String(walking)){
   hint.dataset.walkMode=String(walking);
   hint.innerHTML=walking?'Stick G · marcher / L3 courir · Stick D · caméra / R3 centrer<br>A · sauter · B · accroupir · X · interagir · Y · véhicule<br>Clavier : ZQSD / WASD · Maj courir · Espace sauter · Ctrl accroupir · F véhicule':hint.dataset.driveHint;
 }
 $('speed').textContent`);
  swap("Stick gauche ou croix · direction<br>RT / R2", "À pied : stick gauche · marcher · stick droit · caméra · L3 · courir · A / × · sauter · B / ○ · accroupir · X / □ · interagir · Y / △ · véhicule<br>En voiture : stick gauche ou croix · direction<br>RT / R2");
  return c;
};
const file='bfc/index.html';
const before=fs.readFileSync(file,'utf8');
const after=patch(before);
assert.equal(patch(after),after,'Patch must be idempotent');
for(const m of after.matchAll(/<script(?:\s[^>]*)?>([\s\S]*?)<\/script>/g))if(m[1].trim())new vm.Script(m[1]);
const a=after.indexOf('function radialWalkStick('),b=after.indexOf('\nlet activePadIndex',a);
const stick=new Function('clamp',after.slice(a,b)+';return radialWalkStick')((n,a,b)=>Math.min(b,Math.max(a,n)));
assert.deepEqual(stick(.1,.1),[0,0]);assert.deepEqual(stick(0,-1),[0,-1]);assert.ok(Math.abs(Math.hypot(...stick(1,1))-1)<1e-8);
const start=after.indexOf('function stepBfcWalking('),end=after.indexOf('function renderBfcWalking(',start);
const harness=new Function(after.slice(start,end)+`\nreturn function(){const walkPad={x:0,y:0,lookX:0,lookY:0,jump:false},point={x:0,z:0,orbit:0,heading:0,step:0},bfcWalker=point,bfcInterior=null,bfcRegion={scenery:{walkingClear:()=>true}},down=()=>false,clamp=(n,a,b)=>Math.max(a,Math.min(b,n)),careerProfile=()=>({}),elapsed=0;return {walkPad,point,step:()=>stepBfcWalking(1/120)};};`);
// Execute the controller with real closures, without a WebGL context.
const run=new Function('assert',`const walkPad={x:0,y:0,lookX:0,lookY:0,jump:false},point={x:0,z:0,orbit:0,heading:0,step:0},bfcWalker=point,bfcInterior=null,bfcRegion={scenery:{walkingClear:()=>true}},bfcHeight=()=>0,bfcWalkHeight=()=>0,down=()=>false,clamp=(n,a,b)=>Math.max(a,Math.min(b,n)),careerProfile=()=>({});let elapsed=0;\n`+after.slice(start,end)+`\nwalkPad.y=-1;for(let i=0;i<120;i++)stepBfcWalking(1/120);assert.ok(Math.abs(point.z-2.24)<.001);walkPad.y=0;walkPad.lookX=1;stepBfcWalking(1/120);assert.ok(Math.abs(point.orbit)>.01);walkPad.lookX=0;walkPad.jump=true;stepBfcWalking(1/120);assert.ok(point.jumpY>0);for(let i=0;i<240;i++)stepBfcWalking(1/120);assert.equal(point.jumpY,0);point.crouched=true;walkPad.jump=true;stepBfcWalking(1/120);assert.equal(point.jumpY,0);`);run(assert);
fs.writeFileSync(file,after);console.log('Character integration, syntax and controller smoke tests passed.');
