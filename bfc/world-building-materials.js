// Material selection is deterministic and independent of LOD. It never changes footprints,
// measured roofs, custom geometry or facade family choices. A negative code is corrugated metal.
import {hashId} from './world-facades.js?v=0.2';
export function selectBuildingMaterials(b,wall,style){
 const hash=hashId(b.id),seed=(hash%65521)/65521;
 const variant=Number.isInteger(b.worldFacade?.variant)?b.worldFacade.variant:hash%7;
 let facade=wall===3?-2:wall===4?(variant%3===0?7:3):wall===2?(variant%3===0?6:2):wall===5?4:variant%5===0?11:variant%2===0?5:1;
 // Roofs are estimates unless explicitly surveyed. Flat surfaces and industrial roofs
 // must not use a residential clay-tile texture.
 let roof;
 if(b.belfry)roof=0;
 else if(wall===3||style?.kind==='shed'&&b.w*b.d>100)roof=-2;
 else if(b.roofProfile){
  const vertices=b.roofProfile[1];let lo=Infinity,hi=-Infinity;
  for(let i=2;i<vertices.length;i+=3){lo=Math.min(lo,vertices[i]);hi=Math.max(hi,vertices[i]);}
  roof=hi-lo<32?9:style?.label==='Pavillon enduit'&&variant%3===0?8:variant%3===0?10:0;
 }else if(b.type>1||b.h>12&&b.w*b.d>130)roof=9;
 else roof=style?.label==='Pavillon enduit'&&variant%3===0?8:variant%3===0?10:0;
 return {facade,roof,seed};
}
