// Regional World Engine v1.1. Node 22+, no npm dependencies.
// Partial native tile patches in an isolated output directory. No automatic push.
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {gunzipSync,gzipSync} from 'node:zlib';
import {createHash} from 'node:crypto';
import {spawnSync} from 'node:child_process';
import {unpackBuildings,usesCorrugatedCladding} from '../bfc/building-mesh.js';
import {makeProfile,GENERATION_VERSION} from '../bfc/world-generation.js';
import {inferFacade,resolveFacade} from '../bfc/world-facades.js';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..'),data=path.join(root,'bfc/data');
const args=process.argv.slice(2),opts={out:path.join(root,'world-engine-output'),limit:Infinity,tiles:[],apply:false};
for(let i=0;i<args.length;i++){const a=args[i];if(a==='--out')opts.out=path.resolve(args[++i]);else if(a==='--limit')opts.limit=Number(args[++i]);else if(a==='--tile')opts.tiles.push(args[++i]);else if(a==='--apply')opts.apply=true;else throw Error('Option inconnue '+a)}
if(!(opts.limit===Infinity||Number.isSafeInteger(opts.limit)&&opts.limit>0))throw Error('Limite invalide');
const json=p=>JSON.parse(fs.readFileSync(p,'utf8')),hash=(...parts)=>{const h=createHash('sha256');for(const p of parts)h.update(p);return h.digest('hex')};
const atomic=(p,bytes)=>{fs.writeFileSync(p+'.tmp',bytes);fs.renameSync(p+'.tmp',p)};
const bm=json(path.join(data,'buildings/manifest.json')),cfg=json(path.join(data,'manifest.json')),rm=json(path.join(data,'roofs/manifest.json'));
const keys=(opts.tiles.length?[...new Set(opts.tiles)]:Object.keys(bm.tiles)).filter(k=>bm.tiles[k]>0).sort();
if(opts.tiles.some(k=>!Object.hasOwn(bm.tiles,k)))throw Error('Tuile inconnue');
if(!keys.length)throw Error('Aucune tuile');
const out=opts.out;fs.mkdirSync(path.join(out,'tiles'),{recursive:true});fs.mkdirSync(path.join(out,'patches'),{recursive:true});
const statePath=path.join(out,'progress.json');const state=fs.existsSync(statePath)?json(statePath):{version:GENERATION_VERSION,tiles:{}};
if(state.version!==GENERATION_VERSION)throw Error('Version de reprise différente : choisir un autre --out');
let stop=false;process.on('SIGINT',()=>{stop=true;console.log('Arrêt demandé, sauvegarde de la tuile en cours…')});
const codeVersion=hash(...['building-mesh.js','world-generation.js','world-facades.js'].map(n=>fs.readFileSync(path.join(root,'bfc',n))));
let completed=0,created=0,errors=0;
for(const k of keys){if(stop)break;const dest=path.join(out,'tiles',k+'.json.gz');
 try{
  const footprints=fs.readFileSync(path.join(data,'buildings',k+'.bin.gz'));
  const rpath=path.join(data,'roofs',k+'.json.gz'),old=fs.existsSync(rpath)?fs.readFileSync(rpath):Buffer.alloc(0);
  if(Object.hasOwn(rm.tiles,k)&&!old.length)throw Error('Profil existant annoncé mais absent');
  const model=bm.models?.[k]||[],signature=hash(codeVersion,footprints,old,JSON.stringify([bm.scale,bm.pad,cfg.tileSize,model]));
  const saved=state.tiles[k];if(saved?.signature===signature&&fs.existsSync(dest)&&saved.outputHash===hash(fs.readFileSync(dest))){completed++;continue}
  if(created>=opts.limit)break;
  const raw=gunzipSync(footprints),existing=old.length?JSON.parse(gunzipSync(old)):{},[x,z]=k.split('_').map(Number);
  const items=unpackBuildings(raw.buffer.slice(raw.byteOffset,raw.byteOffset+raw.byteLength),{...bm,models:model},x*cfg.tileSize,z*cfg.tileSize,()=>0,null);
  const protectedIds=new Set((Array.isArray(model)?model:[model]).flatMap(m=>m.parts||[]).map(String));
  const result={},styles={};let roofs=0,facades=0,protectedCount=0;
  for(const b of items){if(protectedIds.has(b.id)||usesCorrugatedCladding(b)||b.id==='159850797056'){protectedCount++;continue}
   if(!Object.hasOwn(existing,b.id)){const p=makeProfile(b);if(p){result[b.id]=p;roofs++}}
   if(!Object.hasOwn(existing.__facades||{},b.id)){const f=inferFacade(b);if(resolveFacade(f)){styles[b.id]=f;facades++}}
  }
  if(facades)result.__facades=styles;
  const bytes=gzipSync(JSON.stringify(result));atomic(dest,bytes);
  state.tiles[k]={signature,outputHash:hash(bytes),buildings:items.length,roofs,facades,protected:protectedCount};
  atomic(statePath,JSON.stringify(state,null,2));completed++;created++;
  console.log(completed+'/'+keys.length+' · '+k+' : '+roofs+' toits, '+facades+' façades');
 }catch(e){errors++;console.error(k+': '+e.message);break}
 // Yield so Ctrl+C can be handled between tiles.
 await new Promise(resolve=>setImmediate(resolve));
}
if(stop||errors||completed!==keys.length){console.log('Sauvegarde disponible : '+completed+'/'+keys.length+'. Relancer la même commande. Aucun fichier du jeu modifié.');process.exitCode=errors?1:0}else{
 const crcTable=Array.from({length:256},(_,i)=>{let c=i;for(let j=0;j<8;j++)c=c&1?0xedb88320^(c>>>1):c>>>1;return c>>>0});
 function crc(b){let c=0xffffffff;for(const x of b)c=crcTable[(c^x)&255]^(c>>>8);return (c^0xffffffff)>>>0}
 function zip(entries){const out=[],central=[];let off=0,cs=0;for(const [name,bytes] of entries){const n=Buffer.from(name),sum=crc(bytes),h=Buffer.alloc(30+n.length);h.writeUInt32LE(0x04034b50,0);h.writeUInt16LE(20,4);h.writeUInt16LE(0x800,6);h.writeUInt16LE(33,12);h.writeUInt32LE(sum,14);h.writeUInt32LE(bytes.length,18);h.writeUInt32LE(bytes.length,22);h.writeUInt16LE(n.length,26);n.copy(h,30);out.push(h,bytes);const c=Buffer.alloc(46+n.length);c.writeUInt32LE(0x02014b50,0);c.writeUInt16LE(20,4);c.writeUInt16LE(20,6);c.writeUInt16LE(0x800,8);c.writeUInt16LE(33,14);c.writeUInt32LE(sum,16);c.writeUInt32LE(bytes.length,20);c.writeUInt32LE(bytes.length,24);c.writeUInt16LE(n.length,28);c.writeUInt32LE(off,42);n.copy(c,46);central.push(c);cs+=c.length;off+=h.length+bytes.length}const end=Buffer.alloc(22);end.writeUInt32LE(0x06054b50,0);end.writeUInt16LE(entries.length,8);end.writeUInt16LE(entries.length,10);end.writeUInt32LE(cs,12);end.writeUInt32LE(off,16);return Buffer.concat([...out,...central,end])}
 const changed=keys.filter(k=>state.tiles[k].roofs||state.tiles[k].facades),patches=[];
 for(let i=0;i<changed.length;i+=48){const batch=changed.slice(i,i+48),entries=batch.map(k=>['bfc/data/roofs/'+k+'.json.gz',fs.readFileSync(path.join(out,'tiles',k+'.json.gz'))]);entries.push(['world-engine-report.json',Buffer.from(JSON.stringify({version:GENERATION_VERSION,tiles:batch,estimated:true}))]);const p=path.join(out,'patches','batch-'+String(i/48+1).padStart(3,'0')+'.zip');atomic(p,zip(entries));patches.push(p)}
 const totals=keys.reduce((a,k)=>{for(const n of Object.keys(a))a[n]+=state.tiles[k][n]||0;return a},{buildings:0,roofs:0,facades:0,protected:0});
 for(const name of fs.readdirSync(path.join(out,'patches'))){if(/^batch-\d{3}\.zip$/.test(name)&&!patches.some(p=>path.basename(p)===name))fs.unlinkSync(path.join(out,'patches',name))}
 atomic(path.join(out,'report.json'),JSON.stringify({version:GENERATION_VERSION,completed:keys.length,totals,patches:patches.map(p=>path.basename(p)),limitations:['Estimated architectural geometry only','Existing road and sign layers unchanged','Missing surveys not fabricated']},null,2));
 console.log(JSON.stringify(totals));console.log(patches.length+' ZIP prêts : '+path.join(out,'patches'));
 if(opts.apply){const py=process.platform==='win32'?'py':'python3',prefix=process.platform==='win32'?['-3']:[];for(const apply of [false,true])for(const p of patches){const r=spawnSync(py,[...prefix,path.join(root,'tools/apply-world-patch.py'),p,...(apply?['--apply']:[])],{stdio:'inherit'});if(r.status!==0)throw Error('Fusion interrompue : '+p)}console.log('Fusion locale terminée. Aucun envoi GitHub automatique.')}
}
