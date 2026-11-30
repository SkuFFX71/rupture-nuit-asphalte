// World Engine 1.3: low-cost radiance environment (not a scene reflection or photographed HDRI).
const state=new WeakMap();
export function skyRadiance(THREE,direction){
 const width=256,height=128,buf=new Float32Array(width*height*4);
 const sun=direction.clone().normalize();
 for(let j=0;j<height;j++)for(let i=0;i<width;i++){
  const theta=((i+.5)/width-.5)*2*Math.PI,phi=((j+.5)/height-.5)*Math.PI;
  const sy=Math.sin(phi),cx=Math.cos(phi),sx=Math.cos(theta)*cx,sz=Math.sin(theta)*cx;
  const horizon=Math.exp(-Math.abs(sy)*5),up=Math.max(0,sy),mu=Math.max(0,sx*sun.x+sy*sun.y+sz*sun.z);
  const glow=Math.pow(mu,42)*.85,ground=sy<0?1-Math.exp(sy*6):0;
  const r=(.42-.27*up)*(1-ground)+.16*ground+.38*horizon+glow*1.12;
  const g=(.58-.22*up)*(1-ground)+.18*ground+.28*horizon+glow*.92;
  const b=(.82-.10*up)*(1-ground)+.13*ground+.12*horizon+glow*.67;
  const n=(j*width+i)*4;buf[n]=r;buf[n+1]=g;buf[n+2]=b;buf[n+3]=1;
 }
 const tex=new THREE.DataTexture(buf,width,height,THREE.RGBAFormat,THREE.FloatType);tex.mapping=THREE.EquirectangularReflectionMapping;tex.colorSpace=THREE.LinearSRGBColorSpace;tex.minFilter=THREE.LinearFilter;tex.magFilter=THREE.LinearFilter;tex.generateMipmaps=false;tex.needsUpdate=true;return tex;
}
export function installWorldLighting(THREE,scene){
 if(state.has(scene))return state.get(scene);
 const sun=scene.children.find(o=>o.isDirectionalLight&&o.userData.ruptureSolar)||scene.children.find(o=>o.isDirectionalLight);
 const dir=sun?sun.position.clone().sub(sun.target.position).normalize():new THREE.Vector3(-150,230,94).normalize();
 // Keep the existing sky and sun alignment and shadow system; don't replace explicit environment maps.
 const env=scene.environment||skyRadiance(THREE,dir);
 const owned=!scene.environment;if(owned){scene.environment=env;scene.environmentIntensity=.58;}
 const result={owned,env,sun,dir,hemispheres:scene.children.filter(o=>o.isHemisphereLight).map(o=>({light:o,intensity:o.intensity,color:o.color.clone(),ground:o.groundColor.clone()}))};
 // A modest neutral fill, not a second sun. Existing light states are kept for night/interiors.
 for(const item of result.hemispheres){item.light.color.lerp(new THREE.Color(0xe6f1ff),.32);item.light.groundColor.lerp(new THREE.Color(0x8c806a),.35);item.light.intensity*=.86;}
 state.set(scene,result);return result;
}
