// Optional shared PBR atlas; procedural fallback when unavailable.
export function worldPbr(THREE,fallback){
 const ready={value:0},maps={color:{value:fallback.color},normal:{value:fallback.normal},rough:{value:fallback.rough}};
 const base=new URL('./data/world-materials/',import.meta.url),loader=new THREE.TextureLoader();
 Promise.all(Object.keys(maps).map(name=>new Promise((resolve,reject)=>{
  loader.load(new URL('atlas-'+name+'.jpg?v=1.2',base).href,t=>{
   t.colorSpace=name==='color'?THREE.SRGBColorSpace:THREE.NoColorSpace;
   t.wrapS=t.wrapT=THREE.ClampToEdgeWrapping;t.minFilter=THREE.LinearMipmapLinearFilter;t.magFilter=THREE.LinearFilter;t.anisotropy=4;
   t.generateMipmaps=true;t.flipY=false;t.needsUpdate=true;resolve([name,t]);
  },undefined,reject);
 }))).then(entries=>{for(const [name,t] of entries)maps[name].value=t;ready.value=1;}).catch(()=>{});
 return {ready,maps};
}
export const atlasGLSL=`
vec2 worldAtlasUV(vec2 uv,float wall) {
 float id=wall<.5?0.0:wall<1.5?1.0:wall<2.5?2.0:wall<4.5?3.0:4.0;
 vec2 cell=vec2(mod(id,3.0),floor(id/3.0));
 return (cell+vec2(.0166)+vec2(fract(uv.x),1.0-fract(uv.y))*.9668)/vec2(3.0,2.0);
}
vec2 worldMaterialUv(vec2 uv,float wall) {
 return uv*(wall>3.5&&wall<4.5?1.55:wall>4.5?1.15:1.0);
}
vec4 worldAtlasSample(sampler2D tex,vec2 uv,float wall){
 vec2 p=worldMaterialUv(uv,wall);
 vec2 dx=dFdx(p)*vec2(.9668/3.0,-.9668/2.0),dy=dFdy(p)*vec2(.9668/3.0,-.9668/2.0);
 float m=max(length(dx*vec2(3.0,2.0)),length(dy*vec2(3.0,2.0)));
 float safe=min(1.0,.012/max(m,.000001));
 return textureGrad(tex,worldAtlasUV(p,wall),dx*safe,dy*safe);
}
float worldPhoto(float wall) {return worldPbrReady*(1.0-step(2.5,wall)+step(3.5,wall));}
`;

// Shared photograph-backed texture, with original image or neutral fallback until loaded.
export function photographicSurface(THREE,name,fallback,repeat=1){
 const canvas=document.createElement('canvas');canvas.width=canvas.height=128;
 const ctx=canvas.getContext('2d');ctx.fillStyle='#b8b8b8';ctx.fillRect(0,0,128,128);
 try{const im=fallback?.image;if(im?.data&&im.width&&im.height){const p=document.createElement('canvas');p.width=im.width;p.height=im.height;const g=p.getContext('2d'),src=im.data,n=im.width*im.height,rgba=new Uint8ClampedArray(n*4);if(src.length===n*4){rgba.set(src);g.putImageData(new ImageData(rgba,im.width,im.height),0,0);ctx.drawImage(p,0,0,128,128)}}else if(im&&im.width)ctx.drawImage(im,0,0,128,128)}catch{}
 const tex=new THREE.CanvasTexture(canvas);tex.colorSpace=THREE.SRGBColorSpace;tex.wrapS=tex.wrapT=THREE.RepeatWrapping;tex.minFilter=THREE.LinearMipmapLinearFilter;tex.magFilter=THREE.LinearFilter;tex.anisotropy=4;tex.repeat.set(repeat,repeat);
 const image=new Image();image.onload=()=>{canvas.width=image.width;canvas.height=image.height;ctx.drawImage(image,0,0);tex.needsUpdate=true;};image.src=new URL('./data/world-materials/surface-'+name+'.jpg?v=1.2',import.meta.url).href;return tex;
}
