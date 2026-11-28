import fs from 'node:fs';
import assert from 'node:assert/strict';
import vm from 'node:vm';
const path='bfc/index.html';
let c=fs.readFileSync(path,'utf8');
if(c.includes('physics.js?v=0.5.14')) { console.log('Integration already applied'); process.exit(0); }
const start=c.indexOf('(function (root, build) {',c.indexOf('const detailedRapier'));
const end=c.indexOf('\nconst detailedCarConfig',start);
assert(start>=0&&end>start&&end-start<40000,'Physics boundary mismatch');
c=c.slice(0,start)+'</script><script src="physics.js?v=0.5.14"></script><script src="damage-visual.js?v=0.5.14"></script><script>\n'+c.slice(end);
function swap(a,b){assert(c.includes(a),'Missing anchor: '+a.slice(0,100));c=c.replace(a,b);}
swap("import('./region.js?v=0.5.13')","import('./region.js?v=0.5.14')");
swap("  return isBfcActive()?applyWorkshopEngine(cfg,cars[selected]):cfg;",`  cfg.driftAssist = parts.tires === 3;
  if(cfg.driftAssist){
    cfg.tires.muX *= 1.10;
    cfg.tires.muYRear *= 1.17;
    cfg.tires.muYFront *= 1.03;
    cfg.tires.combinedSlideLoss = .24;
    cfg.steering.counterSteerMinimumFraction = Math.max(.80,cfg.steering.counterSteerMinimumFraction);
    cfg.steering.rackRate = Math.max(4.5,cfg.steering.rackRate);
    cfg.steering.maxWheelAngle = Math.max(.84,cfg.steering.maxWheelAngle);
  }
  return isBfcActive()?applyWorkshopEngine(cfg,cars[selected]):cfg;`);
swap("  return car.root.position.y;\n}\n\nlet detailedDebugArrows","  RuptureDamageVisual.updateImpactBody(car, detailedVehicle, cars[selected], THREE);\n  return car.root.position.y;\n}\n\nlet detailedDebugArrows");
swap('<div id="g-force"></div>','<div id="g-force"></div><small id="vehicle-damage" style="color:#ffb38a"></small>');
swap("$('g-force').classList.toggle('at-limit',player.gripLimited);",`$('g-force').classList.toggle('at-limit',player.gripLimited);
 const damage=detailedVehicle?.damage;
 $('vehicle-damage').textContent=damage&&Math.max(damage.front,damage.rear,damage.left,damage.right,damage.engine)>0 ? 'Dégâts '+Math.round(Math.max(damage.front,damage.rear,damage.left,damage.right)*100)+' % · moteur '+Math.round(damage.engine*100)+' %' : '';`);
for(const match of c.matchAll(/<script(?:\s[^>]*)?>([\s\S]*?)<\/script>/g))if(match[1].trim())new vm.Script(match[1]);
for(const name of ['physics.js','damage-visual.js'])new vm.Script(fs.readFileSync('bfc/'+name,'utf8'));
fs.writeFileSync(path,c);
console.log('Integrated external physics, drift calibration, damage visual and road fix; JavaScript syntax OK.');
