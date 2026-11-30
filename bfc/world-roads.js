// Shared surface codes, deterministic tileable procedural textures and sign deduplication.
export function surfaceCode(meta){const code=(meta>>>16)&255;return code===1?1:code===2?2:0}
export function texturePixels(kind,size=128){
 const data=new Uint8Array(size*size*4);const hash=(x,y)=>{let n=Math.imul(x+12345,1597334677)^Math.imul(y+56789,3812015801);return ((n^(n>>>16))>>>0)/4294967295};
 for(let y=0;y<size;y++)for(let x=0;x<size;x++){
  const t=hash(x,y),patch=.5+.5*Math.sin(2*Math.PI*x/size*3+Math.sin(2*Math.PI*y/size*2));const i=(y*size+x)*4;
  const shade=kind===1?Math.round(188+28*patch+34*t+(t>.94?20:0)):Math.round(172+32*patch+45*t);
  data[i]=Math.min(255,shade+(kind===1?9:0));data[i+1]=Math.min(255,shade+(kind===2?12:0));data[i+2]=Math.max(0,shade-(kind===1?12:18));data[i+3]=255;
 }return data;
}
export function roadTextures(THREE){
 return [1,2].map(kind=>{const t=new THREE.DataTexture(texturePixels(kind),128,128,THREE.RGBAFormat);t.colorSpace=THREE.SRGBColorSpace;t.wrapS=t.wrapT=THREE.RepeatWrapping;t.magFilter=THREE.LinearFilter;t.minFilter=THREE.LinearMipmapLinearFilter;t.generateMipmaps=true;t.anisotropy=4;t.needsUpdate=true;return t});
}
export function uniquePanels(rows){
 const map=new Map();for(const row of rows||[]){if(!Array.isArray(row)||!Number.isFinite(row[0])||!Number.isFinite(row[1])||!Number.isFinite(row[2])||!Array.isArray(row[6])||!row[6].length)continue;
 const [x,z,yaw,style,arrow,ref,names,source,exit]=row;
 const key=JSON.stringify([Math.round(x*2),Math.round(z*2),Math.round(Math.sin(yaw)*10),Math.round(Math.cos(yaw)*10),style,arrow,ref||'',names.map(n=>String(n).trim().toUpperCase()),exit||'']);
 const prior=map.get(key);const rank=s=>s==='junction'?0:1;if(!prior||rank(source)>rank(prior[7]))map.set(key,row);
 }return [...map.values()];
}
