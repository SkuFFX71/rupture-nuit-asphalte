// Optional shared PBR atlas; procedural fallback when unavailable.
export function worldPbr(THREE,fallback){
 const ready={value:0},maps={color:{value:fallback.color},normal:{value:fallback.normal},rough:{value:fallback.rough}};
 const base=new URL('./data/world-materials/',import.meta.url),loader=new THREE.TextureLoader();
 Promise.all(Object.keys(maps).map(name=>new Promise((resolve,reject)=>{
  loader.load(new URL('atlas-'+name+'.jpg',base).href,t=>{
   t.colorSpace=name==='color'?THREE.SRGBColorSpace:THREE.NoColorSpace;
   t.wrapS=t.wrapT=THREE.ClampToEdgeWrapping;t.minFilter=THREE.LinearFilter;t.magFilter=THREE.LinearFilter;
   t.generateMipmaps=false;t.flipY=false;t.needsUpdate=true;resolve([name,t]);
  },undefined,reject);
 }))).then(entries=>{for(const [name,t] of entries)maps[name].value=t;ready.value=1;}).catch(()=>{});
 return {ready,maps};
}
export const atlasGLSL=`
vec2 worldAtlasUV(vec2 uv,float wall) {
 float id=wall<.5?0.0:wall<1.5?1.0:wall<2.5?2.0:wall<4.5?3.0:4.0;
 vec2 cell=vec2(mod(id,3.0),floor(id/3.0));
 return (cell*512.0+vec2(8.5)+vec2(fract(uv.x),1.0-fract(uv.y))*495.0)/vec2(1536.0,1024.0);
}
float worldPhoto(float wall) {return worldPbrReady*(1.0-step(2.5,wall)+step(3.5,wall));}
`;
