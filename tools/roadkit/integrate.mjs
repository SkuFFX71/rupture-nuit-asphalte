import { readFileSync, writeFileSync } from 'node:fs';

const entry = new URL('../../bfc/index.html',import.meta.url);
let html=readFileSync(entry,'utf8');
const patches=[
  ["import('./region.js?v=0.5.14')","import('./region.js?v=0.5.15-traffic')"],
  ['bfcRegion.attach(THREE, set, terrainDetail(), roadTexture);','bfcRegion.attach(THREE, set, terrainDetail(), roadTexture, new GLTFLoader());'],
];
for(const [anchor,replacement] of patches){
  if(html.split(replacement).length===2)continue;
  if(html.split(anchor).length!==2)throw new Error(`Integration anchor: ${anchor}`);
  html=html.replace(anchor,replacement);
}
writeFileSync(entry,html);
