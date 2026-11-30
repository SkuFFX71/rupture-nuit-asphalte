// World Engine 1.7: visual weather presets, not real weather.
import {visualQuality} from './world-nature.js?v=1.3';
export const WEATHER=Object.freeze({
 clear:{coverage:.18,sun:1,ambient:1,environment:1,fog:.000095,horizon:0xb1c4d2},
 cloudy:{coverage:.47,sun:.84,ambient:1.04,environment:.96,fog:.000135,horizon:0xbac7cd},
 overcast:{coverage:.84,sun:.38,ambient:1.12,environment:.88,fog:.00023,horizon:0xb8bec3}
});
const vertexShader='varying vec3 skyDirection;void main(){skyDirection=position;vec4 clip=projectionMatrix*vec4(mat3(viewMatrix)*position,1.0);gl_Position=clip.xyww;}';
const fragmentShader="\nvarying vec3 skyDirection;\nuniform vec3 sunDirection,horizonColor;\nuniform float coverage,clockTime,detail;\nfloat hash(vec2 p){return fract(sin(dot(mod(p,4096.0),vec2(127.1,311.7)))*43758.5453);}\nfloat noise2(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.0-2.0*f);return mix(mix(hash(i),hash(i+vec2(1.,0.)),f.x),mix(hash(i+vec2(0.,1.)),hash(i+vec2(1.,1.)),f.x),f.y);}\nfloat fbm(vec2 p){float a=.51,n=0.;mat2 rot=mat2(.8,-.6,.6,.8);for(int i=0;i<4;i++){n+=a*noise2(p);p=rot*p*2.03+vec2(17.,31.);a*=.5;}return n;}\nfloat density(vec2 p){return smoothstep(.70-coverage*.42,.86-coverage*.42,fbm(p));}\nvoid main(){\n vec3 d=normalize(skyDirection);\n float y=max(0.,d.y),mu=max(0.,dot(d,sunDirection));\n float horizon=exp(-y*5.7);\n vec3 air=mix(vec3(.105,.26,.56),horizonColor,horizon)*(.75+.25*mu*mu);\n air+=vec3(.75,.49,.28)*(pow(mu,12.)*.22+pow(mu,60.)*.16)*(1.-coverage*.55);\n air=mix(air,vec3(.43,.48,.53),smoothstep(.55,1.,coverage)*.55);\n vec2 p=d.xz/max(.075,d.y+.13),wind=vec2(clockTime*.0013,clockTime*.00045);\n float horizonFade=smoothstep(.02,.16,d.y);\n vec2 low=p*2.25+wind;\n float body=density(low)*horizonFade,toward=density(low+sunDirection.xz*.19);\n float lit=clamp(.65+(body-toward)*1.25,0.,1.);\n vec3 cloud=mix(vec3(.39,.45,.53),vec3(.91,.91,.86),lit);\n cloud=mix(cloud,vec3(.48,.52,.56),smoothstep(.6,1.,coverage)*.55);\n float high=0.;\n if(detail>.5){high=smoothstep(.58,.82,fbm(p*4.6+vec2(80.,19.)+wind*.55))*horizonFade*.28*(1.-coverage*.45);}\n air=mix(air,vec3(.76,.80,.85),high);\n air=mix(air,cloud,body*.96);\n float disc=smoothstep(.99990,.99997,mu)*smoothstep(-.015,.035,d.y);\n air+=vec3(5.8,4.9,3.8)*disc*(1.-body)*(1.-smoothstep(.62,1.,coverage)*.9);\n air=mix(horizonColor*.82,air,smoothstep(-.10,.015,d.y));\n gl_FragColor=vec4(max(air,vec3(0.)),1.);\n #include <tonemapping_fragment>\n #include <colorspace_fragment>\n}";
export class WorldAtmosphere{
 constructor(THREE,scene,lighting,{preset='cloudy',mobile=visualQuality()==='mobile',getLegacySky=()=>null}={}){
  this.THREE=THREE;this.scene=scene;this.lighting=lighting;this.getLegacySky=getLegacySky;this.oldSky=null;this.oldVisibility=true;this.previousFog=scene.fog;
  this.previousEnvironmentIntensity=scene.environmentIntensity??1;
  this.sun=lighting.sun;this.sunIntensity=this.sun?.intensity??0;
  this.hemi=lighting.hemispheres.map(h=>({light:h.light,intensity:h.light.intensity}));
  const uniforms={sunDirection:{value:lighting.dir.clone()},horizonColor:{value:new THREE.Color()},coverage:{value:.47},clockTime:{value:0},detail:{value:mobile?0:1}};
  this.material=new THREE.ShaderMaterial({uniforms,vertexShader,fragmentShader,side:THREE.BackSide,depthWrite:false,depthTest:false,transparent:false,fog:false,toneMapped:true});
  this.mesh=new THREE.Mesh(new THREE.SphereGeometry(1,32,16),this.material);this.mesh.name='World Engine · ciel atmosphérique';this.mesh.frustumCulled=false;this.mesh.renderOrder=-100000;
  scene.add(this.mesh);this.fog=new THREE.FogExp2(0xbac7cd,.000135);
  this.setPreset(preset);this.started=performance.now();this.frames=0;
  this.previousHook=scene.onBeforeRender;
  this.hook=(renderer,s,camera,...rest)=>{
   this.previousHook?.call(scene,renderer,s,camera,...rest);
   const legacy=this.getLegacySky();
   if(legacy&&legacy!==this.mesh&&legacy!==this.oldSky){
    let belongs=false;for(let p=legacy;p;p=p.parent)if(p===scene){belongs=true;break;}
    if(belongs){if(this.oldSky)this.oldSky.visible=this.oldVisibility;this.oldSky=legacy;this.oldVisibility=legacy.visible;legacy.visible=false;}
   }
   if(!renderer.getRenderTarget()){uniforms.clockTime.value=(performance.now()-this.started)*.001;this.frames++;}
  };
  scene.onBeforeRender=this.hook;
 }
 setPreset(name){
  this.preset=Object.hasOwn(WEATHER,name)?name:'cloudy';const p=WEATHER[this.preset];
  this.material.uniforms.coverage.value=p.coverage;this.material.uniforms.horizonColor.value.setHex(p.horizon);
  this.fog.color.setHex(p.horizon);this.fog.density=p.fog;this.scene.fog=this.fog;
  if(this.sun)this.sun.intensity=this.sunIntensity*p.sun;
  for(const h of this.hemi)h.light.intensity=h.intensity*p.ambient;
  this.scene.environmentIntensity=this.previousEnvironmentIntensity*p.environment;
  return this.preset;
 }
 dispose(){
  if(this.scene.onBeforeRender===this.hook)this.scene.onBeforeRender=this.previousHook;
  if(this.oldSky)this.oldSky.visible=this.oldVisibility;
  this.scene.fog=this.previousFog;this.scene.environmentIntensity=this.previousEnvironmentIntensity;
  if(this.sun)this.sun.intensity=this.sunIntensity;for(const h of this.hemi)h.light.intensity=h.intensity;
  this.mesh.removeFromParent();this.mesh.geometry.dispose();this.material.dispose();
 }
}
export function attachWorldAtmosphere(THREE,scene,lighting,getLegacySky){
 const query=new URLSearchParams(location.search);
 if(query.get('atmosphere')==='0')return null;
 return new WorldAtmosphere(THREE,scene,lighting,{preset:query.get('weather')||'cloudy',getLegacySky});
}
