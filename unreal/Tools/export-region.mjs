// Plan the entire existing BFC dataset in non-overlapping 2x2 tile packs.
// Exports are explicit, sequential, resumable and independent of the Unreal editor.
import fs from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {execFileSync} from 'node:child_process';
const root=fileURLToPath(new URL('../..',import.meta.url));
const args=process.argv.slice(2),arg=(k,d)=>args.includes(k)?args[args.indexOf(k)+1]:d;
const out=path.resolve(arg('--out',path.join(root,'unreal','Generated','Region')));
const resolution=arg('--resolution','2K');
if(!['1K','2K','4K'].includes(resolution))throw Error('Invalid resolution');
const cfg=JSON.parse(await fs.readFile(path.join(root,'bfc/data/manifest.json'),'utf8'));
const buildings=JSON.parse(await fs.readFile(path.join(root,'bfc/data/buildings/manifest.json'),'utf8'));
const groups=new Map();
for(const k of Object.keys(cfg.tiles)){
 const [x,z]=k.split('_').map(Number),gx=Math.floor(x/2),gz=Math.floor(z/2),id='S_'+String(gx).replace('-','m')+'_'+String(gz).replace('-','m');
 if(!groups.has(id))groups.set(id,{id,tiles:[],roads:0,buildings:0});
 const g=groups.get(id);g.tiles.push(k);g.roads+=cfg.tiles[k];g.buildings+=buildings.tiles[k]||0;
}
const packs=[...groups.values()].map(g=>({...g,tiles:g.tiles.sort(),origin:[3277,-40012,190]})).sort((a,b)=>a.id.localeCompare(b.id));
const all=packs.flatMap(g=>g.tiles);if(new Set(all).size!==Object.keys(cfg.tiles).length||all.length!==Object.keys(cfg.tiles).length)throw Error('Incomplete or duplicate tile partition');
await fs.mkdir(out,{recursive:true});
await fs.writeFile(path.join(out,'plan.json'),JSON.stringify({crs:'EPSG:2154',sourceOrigin:cfg.origin,areaKm2:cfg.areaKm2,tiles:all.length,packs,resolution,coordinates:'Common origin across all packs; no continuous world assembled yet'},null,2));
console.log('Regional plan:',all.length,'tiles in',packs.length,'packs; buildings',packs.reduce((n,g)=>n+g.buildings,0));
if(!args.includes('--execute'))process.exit(0);
const limit=Number(arg('--limit','1'));if(!Number.isInteger(limit)||limit<1||limit>packs.length)throw Error('Invalid limit');
const wanted=arg('--sector',null),selected=wanted?packs.filter(g=>g.id===wanted):packs;if(!selected.length)throw Error('Unknown sector');
const python=arg('--python',process.platform==='win32'?'python':'python3');
let completed=0,skipped=0;
for(const g of selected){
 const destination=path.join(out,g.id+'_'+resolution);
 const marker=path.join(destination,'verified.json');
 let valid=false;
 try{const old=JSON.parse(await fs.readFile(marker,'utf8'));const manifest=JSON.parse(await fs.readFile(path.join(destination,'manifest.json'),'utf8'));valid=old.signature===JSON.stringify([g.tiles,resolution,cfg.origin,g.origin])&&manifest.tiles.map(t=>t.key).join(',')===g.tiles.join(',');if(valid)execFileSync(python,[path.join(root,'unreal/Tools/verify-export.py'),destination],{stdio:'ignore'});}catch{valid=false}
 if(valid){skipped++;continue}
 execFileSync(process.execPath,['--experimental-default-type=module',path.join(root,'unreal/Tools/export-bfc.mjs'),'--tiles',g.tiles.join(','),'--origin',g.origin.join(','),'--resolution',resolution,'--cache',path.join(out,'cache'),'--python',python,'--out',destination],{stdio:'inherit'});
 execFileSync(python,[path.join(root,'unreal/Tools/verify-export.py'),destination],{stdio:'inherit'});
 await fs.writeFile(marker,JSON.stringify({signature:JSON.stringify([g.tiles,resolution,cfg.origin,g.origin]),verifiedAt:new Date().toISOString()}));
 completed++;if(completed>=limit)break;
}
console.log('Regional export:',completed,'new packs,',skipped,'verified packs reused');
