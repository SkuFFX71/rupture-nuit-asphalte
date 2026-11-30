// World Engine 1.3: shared leaf clusters. Geometry and texture are bounded, deterministic.
const leafTextures=new WeakMap();
export function visualQuality(){
 if(typeof navigator==='undefined')return 'high';
 return /iPhone|iPad|Android/i.test(navigator.userAgent)||(navigator.maxTouchPoints>1&&/Macintosh/.test(navigator.userAgent))?'mobile':'high';
}
function random(seed){let s=seed>>>0;return ()=>{s=(Math.imul(s,1664525)+1013904223)>>>0;return s/4294967296}}
export function leafTexture(THREE){
 if(leafTextures.has(THREE))return leafTextures.get(THREE);
 const canvas=document.createElement('canvas');canvas.width=canvas.height=512;
 const g=canvas.getContext('2d'),rng=random(50231);
 // A legible alpha-cutout fallback, replaced by an imported cluster of scanned leaves.
 for(let i=0;i<110;i++){
  const a=rng()*Math.PI*2,r=Math.sqrt(rng())*.85;
  const x=256+Math.cos(a)*r*260,y=256+Math.sin(a)*r*220,w=18+rng()*27,l=w*(1.4+rng()*.7);
  g.save();g.translate(x,y);g.rotate(rng()*Math.PI*2);
  g.fillStyle='hsl('+(83+rng()*30)+','+(27+rng()*20)+'%,'+(26+rng()*19)+'%)';
  g.beginPath();g.moveTo(0,-l);g.bezierCurveTo(w,-l*.5,w,l*.35,0,l);g.bezierCurveTo(-w,l*.35,-w,-l*.5,0,-l);g.fill();
  g.strokeStyle='rgba(194,204,120,.25)';g.lineWidth=1.5;g.beginPath();g.moveTo(0,-l);g.lineTo(0,l);g.stroke();g.restore();
 }
 const t=new THREE.CanvasTexture(canvas);t.colorSpace=THREE.SRGBColorSpace;t.minFilter=THREE.LinearMipmapLinearFilter;t.magFilter=THREE.LinearFilter;t.generateMipmaps=true;t.anisotropy=2;
 t.userData.worldLeafSource='procedural fallback';
 const im=new Image();im.onload=()=>{g.clearRect(0,0,512,512);g.drawImage(im,0,0,512,512);t.needsUpdate=true;t.userData.worldLeafSource='LeafSet023 / ambientCG CC0'};im.src=new URL('./data/world-materials/foliage-cluster.png?v=1.3',import.meta.url).href;
 leafTextures.set(THREE,t);return t;
}
export function foliageGeometry(THREE,{cards=64,seed=12,shape='tree'}={}){
 const positions=[],normals=[],uv=[],colors=[],indices=[],rng=random(seed);
 for(let i=0;i<cards;i++){
  const a=i*2.39996323+rng()*.35,y=(i+.5)/cards*2-1;
  const ring=Math.sqrt(Math.max(0,1-y*y)),radius=(.43+.4*rng())*ring;
  const cx=Math.cos(a)*radius,cy=y*(shape==='hedge'?.49:.84),cz=Math.sin(a)*radius;
  const angle=a+Math.PI*.5+(rng()-.5)*1.6,ux=Math.cos(angle),uz=Math.sin(angle);
  const tilt=(rng()-.5)*1.8,vx=-uz*Math.sin(tilt),vy=Math.cos(tilt),vz=ux*Math.sin(tilt);
  const size=(shape==='hedge'?.37:.43)+rng()*(shape==='hedge'?.22:.30);
  const start=positions.length/3,shade=.72+.20*(y+1)/2+.12*rng();
  // Outward blended normals soften the appearance of intersecting cards.
  const nl=Math.hypot(cx,cy,cz)||1,nx=cx/nl,ny=cy/nl,nz=cz/nl;
  for(const [u,v] of [[-1,-1],[1,-1],[1,1],[-1,1]]){
   positions.push(cx+(ux*u+vx*v)*size,cy+vy*v*size,cz+(uz*u+vz*v)*size);
   normals.push(nx,ny,nz);uv.push((u+1)*.5,(v+1)*.5);colors.push(shade,shade,shade);
  }
  indices.push(start,start+1,start+2,start,start+2,start+3);
 }
 const g=new THREE.BufferGeometry();g.setAttribute('position',new THREE.Float32BufferAttribute(positions,3));g.setAttribute('normal',new THREE.Float32BufferAttribute(normals,3));g.setAttribute('uv',new THREE.Float32BufferAttribute(uv,2));g.setAttribute('color',new THREE.Float32BufferAttribute(colors,3));g.setIndex(indices);g.computeBoundingSphere();g.userData.worldFoliage=true;return g;
}
export function foliageMaterial(THREE){
 const m=new THREE.MeshStandardMaterial({map:leafTexture(THREE),alphaTest:.40,side:THREE.DoubleSide,roughness:.88,metalness:0,vertexColors:true,envMapIntensity:.35});
 m.onBeforeCompile=shader=>{shader.fragmentShader=shader.fragmentShader.replace('#include <emissivemap_fragment>','#include <emissivemap_fragment>\ntotalEmissiveRadiance+=diffuseColor.rgb*0.075;')};m.customProgramCacheKey=()=> 'world-leaf-transmission-1';return m;
}
