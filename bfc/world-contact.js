// Bounded visual-only contact shading, sampled against the native terrain.
// No changes to collision, road geometry, footprints or lighting state.
import {visualQuality} from './world-nature.js?v=1.3';
export function contactGeometry(buildings,height,budget=18000){
 const positions=[],alpha=[],indices=[];
 for(const b of buildings){
  if(b.customExterior||!b.polygon||b.h<2||b.w<2||b.d<2)continue;
  const p=b.polygon,n=b.rings?.[1]??p.length/2;if(n<3||n>250)continue;
  let area=0;for(let i=0;i<n;i++){const j=(i+1)%n;area+=p[i*2]*p[j*2+1]-p[j*2]*p[i*2+1];}
  if(Math.abs(area)<1)continue;
  const sign=Math.sign(area),width=Math.max(.35,Math.min(.95,b.h*.105));
  for(let i=0;i<n;i++){
   const j=(i+1)%n,ax=b.x+p[i*2],az=b.z+p[i*2+1],bx=b.x+p[j*2],bz=b.z+p[j*2+1],dx=bx-ax,dz=bz-az,len=Math.hypot(dx,dz);
   if(len<.15)continue;
   const nx=dz/len*sign,nz=-dx/len*sign,steps=Math.min(64,Math.ceil(len/2));
   if(positions.length/3+(steps+1)*3>budget)return {positions,alpha,indices};
   const base=positions.length/3;
   for(let k=0;k<=steps;k++){
    const x=ax+dx*k/steps,z=az+dz*k/steps;
    for(const [offset,strength] of [[.035,.23],[width*.4,.095],[width,0]]){
     const px=x+nx*offset,pz=z+nz*offset,py=height(px,pz);
     positions.push(px,Number.isFinite(py)?py+.045:0,pz);alpha.push(Number.isFinite(py)?strength:0);
    }
    if(k){let a=base+(k-1)*3,b0=a+3;for(let s=0;s<2;s++)indices.push(a+s,b0+s,a+s+1,a+s+1,b0+s,b0+s+1);}
   }
  }
 }
 return {positions,alpha,indices};
}
export class WorldContactShadows{
 constructor(THREE,scene,region){
  this.THREE=THREE;this.region=region;this.range=visualQuality()==='mobile'?65:105;this.budget=visualQuality()==='mobile'?7000:18000;
  const material=new THREE.ShaderMaterial({transparent:true,depthWrite:false,side:THREE.DoubleSide,polygonOffset:true,polygonOffsetFactor:-1,polygonOffsetUnits:-1,
   uniforms:{},vertexShader:'attribute float contactAlpha; varying float opacityAt; void main(){opacityAt=contactAlpha;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.0);}',
   fragmentShader:'varying float opacityAt;void main(){gl_FragColor=vec4(0.10,0.12,0.09,opacityAt);}'});
  this.mesh=new THREE.Mesh(new THREE.BufferGeometry(),material);this.mesh.name='World Engine · ombres de contact';this.mesh.renderOrder=2;this.mesh.frustumCulled=false;scene.add(this.mesh);
 }
 update(x,z){
  const key=Math.floor(x/14)+'_'+Math.floor(z/14)+'_'+this.region.buildingRevision+'_'+this.range+'_'+this.budget;
  if(this.key===key)return;this.key=key;
  const dist=b=>Math.hypot(Math.max(0,Math.abs(b.x-x)-b.w*.5),Math.max(0,Math.abs(b.z-z)-b.d*.5));
  const buildings=this.region.nearbyBuildings(x,z,this.range).filter(b=>dist(b)<this.range).sort((a,b)=>dist(a)-dist(b)).slice(0,180);
  const a=contactGeometry(buildings,(px,pz)=>this.region.height(px,pz),this.budget),g=new this.THREE.BufferGeometry();
  // Local coordinates avoid loss of precision far from the Lambert origin.
  for(let i=0;i<a.positions.length;i+=3){a.positions[i]-=x;a.positions[i+2]-=z;}
  g.setAttribute('position',new this.THREE.Float32BufferAttribute(a.positions,3));g.setAttribute('contactAlpha',new this.THREE.Float32BufferAttribute(a.alpha,1));g.setIndex(a.indices);
  this.mesh.geometry.dispose();this.mesh.geometry=g;this.mesh.position.set(x,0,z);this.mesh.visible=a.indices.length>0;
 }
}
