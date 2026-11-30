import {visualQuality} from './world-nature.js?v=1.3';
// Optional shared PBR atlas; procedural fallback when unavailable.
export function worldPbr(THREE,fallback){
 const ready={value:0},maps={color:{value:fallback.color},normal:{value:fallback.normal},rough:{value:fallback.rough}};
 const base=new URL('./data/world-materials/',import.meta.url),loader=new THREE.TextureLoader();
 Promise.all(Object.keys(maps).map(name=>new Promise((resolve,reject)=>{
  loader.load(new URL('atlas-'+name+'.jpg?v=1.2',base).href,t=>{
   if(visualQuality()==='mobile'&&t.image.width>1536){const c=document.createElement('canvas');c.width=t.image.width/2;c.height=t.image.height/2;c.getContext('2d').drawImage(t.image,0,0,c.width,c.height);t.image=c;}
   t.colorSpace=name==='color'?THREE.SRGBColorSpace:THREE.NoColorSpace;
   t.wrapS=t.wrapT=THREE.ClampToEdgeWrapping;t.minFilter=THREE.LinearMipmapLinearFilter;t.magFilter=THREE.LinearFilter;t.anisotropy=1;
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
 const size=visualQuality()==='mobile'?512:1024;
 const canvas=document.createElement('canvas');canvas.width=canvas.height=size;
 const ctx=canvas.getContext('2d');ctx.fillStyle='#b8b8b8';ctx.fillRect(0,0,size,size);
 try{const im=fallback?.image;if(im?.data&&im.width&&im.height){const p=document.createElement('canvas');p.width=im.width;p.height=im.height;const g=p.getContext('2d'),src=im.data,n=im.width*im.height,rgba=new Uint8ClampedArray(n*4);if(src.length===n*4){rgba.set(src);g.putImageData(new ImageData(rgba,im.width,im.height),0,0);ctx.drawImage(p,0,0,size,size)}}else if(im&&im.width)ctx.drawImage(im,0,0,size,size)}catch{}
 const tex=new THREE.CanvasTexture(canvas);tex.colorSpace=THREE.SRGBColorSpace;tex.wrapS=tex.wrapT=THREE.RepeatWrapping;tex.minFilter=THREE.LinearMipmapLinearFilter;tex.magFilter=THREE.LinearFilter;tex.anisotropy=4;tex.repeat.set(repeat,repeat);
 const image=new Image();image.onload=()=>{ctx.clearRect(0,0,size,size);ctx.drawImage(image,0,0,size,size);tex.needsUpdate=true;};image.src=new URL('./data/world-materials/surface-'+name+'.jpg?v=1.2',import.meta.url).href;return tex;
}

// Blend two rotated scales of the same photographic texture in geographic coordinates.
// Attach after the forest/parcel/orthophoto hooks, preserving all of them.
const terrainMaterials=new WeakSet();
export function applyWorldGroundDetail(material){
 if(terrainMaterials.has(material))return material;terrainMaterials.add(material);
 const inherited=material.onBeforeCompile.bind(material),key=material.customProgramCacheKey();
 material.customProgramCacheKey=()=>key+'|world-ground-1.3';
 material.onBeforeCompile=shader=>{
  inherited(shader);
  shader.vertexShader='varying vec2 worldGroundPos;\n'+shader.vertexShader;
  shader.vertexShader=shader.vertexShader.replace('#include <begin_vertex>','#include <begin_vertex>\nworldGroundPos=position.xz+modelMatrix[3].xz;');
  shader.fragmentShader='varying vec2 worldGroundPos;\n'+shader.fragmentShader;
  shader.fragmentShader=shader.fragmentShader.replace('#include <map_fragment>',`
   #ifdef USE_MAP
    vec2 p=worldGroundPos;
    vec2 uv1=p*.65,uv2=mat2(.8,-.6,.6,.8)*p*.24+vec2(.31,.67);
    float blend=smoothstep(-.75,.75,sin(p.x*.11+p.y*.037)+.58*sin(p.y*.067-p.x*.023));
    vec3 a=texture2D(map,uv1).rgb,b=texture2D(map,uv2).rgb;
    float macro=.96+.035*sin(p.x*.037+p.y*.069)+.022*cos(p.y*.19-p.x*.084);
    diffuseColor.rgb*=mix(a,b,blend)*macro;
   #endif
  `);
 };
 return material;
}
