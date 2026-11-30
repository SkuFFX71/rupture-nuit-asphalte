import {safeStartup} from './world-safe.js?v=2.0.1';
// World Engine 1.9: quality budgets affect visuals only.
import {visualQuality} from './world-nature.js?v=1.3';
export const QUALITY=Object.freeze({
 low:Object.freeze({buildings:1450,details:80,candidates:65,contact:48,contactBudget:5000,hedges:180,hedgeLimit:700,clouds:0,reflectionInterval:4500,reflectionDistance:35}),
 balanced:Object.freeze({buildings:2100,details:115,candidates:115,contact:75,contactBudget:10000,hedges:280,hedgeLimit:1400,clouds:1,reflectionInterval:2800,reflectionDistance:22}),
 high:Object.freeze({buildings:2600,details:150,candidates:180,contact:105,contactBudget:18000,hedges:400,hedgeLimit:2200,clouds:1,reflectionInterval:1800,reflectionDistance:14})
});
const LEVELS=['low','balanced','high'];
export class QualityController{
 constructor({mode='auto',mobile=false}={}){
  this.mode=mode==='auto'||Object.hasOwn(QUALITY,mode)?mode:'auto';this.mobile=mobile;
  this.index=this.mode==='auto'?(mobile?0:1):LEVELS.indexOf(this.mode);
  this.samples=[];this.bad=0;this.good=0;this.lastChange=-Infinity;this.revision=0;this.last=null;this.averageMs=null;
 }
 get level(){return LEVELS[this.index]}
 get budget(){return QUALITY[this.level]}
 setMode(mode){if(mode!=='auto'&&!Object.hasOwn(QUALITY,mode))return false;this.mode=mode;this.index=mode==='auto'?(this.mobile?0:1):LEVELS.indexOf(mode);this.samples=[];this.bad=this.good=0;this.last=null;this.lastChange=-Infinity;this.revision++;this.apply?.();return true;}
 sample(now){
  const dt=this.last===null?null:now-this.last;this.last=now;
  if(this.mode!=='auto'||dt===null)return false;
  // Ignore pauses, tab switches and very short multi-pass intervals.
  if(dt<4||dt>200){if(dt>200)this.samples.length=0;return false;}
  this.samples.push(dt);if(this.samples.length<60)return false;
  const sorted=this.samples.sort((a,b)=>a-b);this.averageMs=sorted.slice(6,54).reduce((a,b)=>a+b,0)/48;this.samples=[];
  this.bad=this.averageMs>27?this.bad+1:0;this.good=this.averageMs<18?this.good+1:0;
  if(now-this.lastChange<9000)return false;
  let next=this.index;if(this.bad>=2)next=Math.max(0,next-1);else if(this.good>=5)next=Math.min(this.mobile?1:2,next+1);
  if(next===this.index)return false;
  this.index=next;this.revision++;this.lastChange=now;this.bad=this.good=0;return true;
 }
}
export function attachQuality(THREE,scene,region){
 const q=new QualityController({mode:safeStartup()?'low':new URLSearchParams(location.search).get('quality')||'auto',mobile:visualQuality()==='mobile'});
 const apply=()=>{
  const b=q.budget;
  if(region.atmosphere)region.atmosphere.material.uniforms.detail.value=b.clouds;
  if(region.reflections){region.reflections.interval=b.reflectionInterval;region.reflections.distance=b.reflectionDistance;}
  if(region.contactShadows){region.contactShadows.range=b.contact;region.contactShadows.budget=b.contactBudget;region.contactShadows.key=null;}
  if(region.buildingView)region.buildingView.revision=-1;
  if(region.hedgeView)region.hedgeView.revision=-1;
  region.buildingFocus=null;
 };
 const previous=scene.onBeforeRender;
 scene.onBeforeRender=(renderer,s,camera,...rest)=>{
  previous?.call(scene,renderer,s,camera,...rest);
  if(renderer.getRenderTarget())return;
  if(q.sample(performance.now()))apply();
 };
 q.apply=apply;return q;
}
