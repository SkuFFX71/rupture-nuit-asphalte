// Local real-scene cubemap for vehicle paint and reflective trim.
// Captures are infrequent, never run in the middle of the main render,
// and leave the scene environment and gameplay state untouched.
import {visualQuality} from './world-nature.js?v=1.3';
export function reflectiveMaterials(root){
 const materials=new Set();
 root?.traverse(o=>{
  if(!o.isMesh)return;
  for(const m of [].concat(o.material||[])){
   if(!m||!(m.isMeshStandardMaterial||m.isMeshPhysicalMaterial)||m.transparent||m.opacity<.98)continue;
   const name=(m.name||'').toLowerCase();
   if(/tyre|tire|rubber|pneu|interior|seat|carpet|brake|disc/.test(name))continue;
   if((m.clearcoat??0)>.12||(m.metalness??0)>.12||(m.roughness??1)<.45)materials.add(m);
  }
 });
 return materials;
}
export class WorldReflections{
 constructor(THREE,scene,{enabled=true,resolution=64,interval=1800,distance=14}={}){
  this.THREE=THREE;this.scene=scene;this.enabled=enabled;this.resolution=resolution;this.interval=interval;this.distance=distance;
  this.previous=new Map();this.lastPosition=new THREE.Vector3(Infinity,Infinity,Infinity);this.position=new THREE.Vector3();
  this.lastTime=-Infinity;this.captures=0;this.failed=false;this.busy=false;this.lastRevision=-1;
 }
 attach(getVehicle,getRevision=()=>0){
  if(!this.enabled)return;
  const previous=this.scene.onBeforeRender;
  this.scene.onBeforeRender=(renderer,scene,camera,...rest)=>{
   previous?.call(this.scene,renderer,scene,camera,...rest);
   if(this.busy||this.failed||this.scheduled||camera.isCubeCamera||renderer.getRenderTarget())return;
   const root=getVehicle();if(!root?.visible||!root.parent)return;
   const now=performance.now();this.lastSeen=now;
   root.getWorldPosition(this.position);
   if(now-this.lastTime<this.interval||this.root===root&&this.lastRevision===getRevision()&&this.position.distanceTo(this.lastPosition)<this.distance)return;
   this.scheduled=true;
   // rAF executes outside the main renderer's render stack.
   requestAnimationFrame(()=>{this.scheduled=false;if(performance.now()-this.lastSeen>500)return;
    const active=getVehicle();if(active?.visible&&active.parent)this.update(renderer,active,getRevision());
   });
  };
 }
 restore(){
  for(const [m,old] of this.previous){
   m.envMap=old.map;m.envMapIntensity=old.intensity;m.needsUpdate=true;
  }
  this.previous.clear();this.root=null;
 }
 update(renderer,root,revision=0,{force=false}={}){
  if(!this.enabled||this.failed||this.busy||!root?.visible||!root.parent||renderer.getRenderTarget())return false;
  const now=performance.now();root.getWorldPosition(this.position);
  if(!force&&(now-this.lastTime<this.interval||this.root===root&&this.lastRevision===revision&&this.position.distanceTo(this.lastPosition)<this.distance))return false;
  this.lastTime=now;const materials=reflectiveMaterials(root);
  if(!materials.size)return false;
  if(this.root!==root)this.restore();
  this.busy=true;
  const visible=root.visible,shadow=renderer.shadowMap?.autoUpdate;
  try{
   if(!this.target){
    this.target=new this.THREE.WebGLCubeRenderTarget(this.resolution,{type:this.THREE.HalfFloatType,generateMipmaps:true,minFilter:this.THREE.LinearMipmapLinearFilter});
    this.target.texture.name='Rupture · reflets du décor proche';
    this.cube=new this.THREE.CubeCamera(.35,420,this.target);
   }
   this.cube.position.copy(this.position);this.cube.position.y+=1.05;
   root.visible=false;
   // Do not recalculate shadow maps six times; use the current main-camera maps.
   if(renderer.shadowMap)renderer.shadowMap.autoUpdate=false;
   // Only the nearby scene is relevant to the short-range reflection probe.
   const hidden=[];
   for(const node of this.scene.children){if(!node.visible||node===root||!node.isMesh||node.isInstancedMesh||node.name==='World Engine · ciel atmosphérique')continue;if(node.name!=='Volumes bâtis régionaux')continue;const geometry=node.geometry;if(!geometry)continue;if(!geometry.boundingSphere)geometry.computeBoundingSphere();if(!geometry.boundingSphere)continue;const center=geometry.boundingSphere.center.clone().applyMatrix4(node.matrixWorld);const radius=geometry.boundingSphere.radius*node.matrixWorld.getMaxScaleOnAxis();if(center.distanceTo(this.position)>420+radius){node.visible=false;hidden.push(node);}}
   try{this.cube.update(renderer,this.scene);}finally{for(const node of hidden)node.visible=true;}
   for(const [m,old] of this.previous)if(!materials.has(m)){m.envMap=old.map;m.envMapIntensity=old.intensity;m.needsUpdate=true;this.previous.delete(m);}
   for(const m of materials){
    if(!this.previous.has(m))this.previous.set(m,{map:m.envMap,intensity:m.envMapIntensity});
    if(m.envMap!==this.target.texture){m.envMap=this.target.texture;m.envMapIntensity=.85;m.needsUpdate=true;}
   }
   this.root=root;this.lastRevision=revision;this.lastPosition.copy(this.position);this.captures++;
   return true;
  }catch(e){this.failed=true;this.restore();console.warn('Reflets locaux désactivés :',e.message);return false;}
  finally{root.visible=visible;if(renderer.shadowMap)renderer.shadowMap.autoUpdate=shadow;this.busy=false;}
 }
 dispose(){this.restore();this.target?.dispose();this.enabled=false;}
}
export function attachWorldReflections(THREE,scene,getVehicle,getRevision){
 const settings=new URLSearchParams(location.search);
 const enabled=settings.get('reflections')!=='0'&&visualQuality()!=='mobile';
 const probe=new WorldReflections(THREE,scene,{enabled,resolution:settings.get('reflections')==='high'?128:64});
 probe.attach(getVehicle,getRevision);return probe;
}
