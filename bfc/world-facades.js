// Rupture World Engine 0.2. Deterministic, estimated architectural styles.
// Wall codes: 1 plaster, 2 brick, 3 corrugated, 4 stone, 5 timber.
export const FAMILIES=Object.freeze({
 stone:{label:'Maison en pierre',wall:4,color:[.64,.57,.45],roof:[.34,.19,.12],spacing:2.8,window:1.04,wh:1.24,shutters:true,door:1.02,kind:'house'},
 bresse:{label:'Ferme bressane estimée',wall:5,color:[.62,.49,.35],roof:[.32,.15,.09],spacing:3.4,window:.84,wh:1.05,shutters:true,door:1.35,kind:'house'},
 brick:{label:'Maison en brique',wall:2,color:[.51,.27,.19],roof:[.32,.17,.10],spacing:2.8,window:1.02,wh:1.25,shutters:true,door:1.02,kind:'house'},
 modern:{label:'Pavillon enduit',wall:1,color:[.78,.74,.66],roof:[.23,.23,.22],spacing:3.1,window:1.3,wh:1.12,shutters:false,door:1.0,kind:'house'},
 urban:{label:'Immeuble urbain',wall:1,color:[.66,.61,.53],roof:[.29,.21,.17],spacing:2.5,window:1.12,wh:1.48,shutters:false,door:1.35,kind:'house'},
 workshop:{label:'Atelier / grand bâtiment',wall:3,color:[.61,.64,.65],roof:[.30,.32,.33],spacing:5.0,window:1.8,wh:.8,shutters:false,door:2.8,kind:'shed'},
 barn:{label:'Annexe / hangar estimé',wall:5,color:[.48,.36,.25],roof:[.35,.20,.13],spacing:4.7,window:.7,wh:.65,shutters:false,door:2.4,kind:'shed'},
 civic:{label:'Grand bâtiment minéral',wall:4,color:[.69,.66,.58],roof:[.31,.26,.23],spacing:3.5,window:1.35,wh:1.35,shutters:false,door:1.6,kind:'public'}
});
export function hashId(id){let n=2166136261;for(const c of String(id)){n=Math.imul(n^c.charCodeAt(0),16777619)}return n>>>0}
export function inferFacade(b,preference='auto'){
 if(!b||b.belfry||b.industrialCladding||String(b.id)==='159850797056'||b.w<2.8||b.d<2.8||b.h<2.4)return null;
 const n=hashId(b.id),area=b.w*b.d,small=Math.min(b.w,b.d),long=Math.max(b.w,b.d);
 let family;
 // Unknown regional type codes are deliberately not interpreted as exact use.
 if(b.type===8)family='barn';
 else if(b.type<=1){
  if(b.h>10.5&&area>70)family='urban';
  else if(b.h<8&&area>100&&long/small>2.0)family='bresse';
  else if(b.h<4.2&&area<32)family='barn';
  else family=['stone','brick','modern','modern','stone'][n%5];
  if(['stone','brick','modern','bresse'].includes(preference)&&!['urban','barn'].includes(family))family=preference;
 }else if(area>450&&b.h<12)family='workshop';
 else if(area<45&&b.h<5)family='barn';
 else family='civic';
 return {family,variant:n%7,source:'estimated'};
}
export function resolveFacade(spec){
 if(!spec||!Object.hasOwn(FAMILIES,spec.family)||!Number.isInteger(spec.variant)||spec.variant<0||spec.variant>6)return null;
 const f=FAMILIES[spec.family],tone=.91+spec.variant*.03;
 return {...f,color:f.color.map(c=>Math.min(1,c*tone)),roof:f.roof.map(c=>Math.min(1,c*tone))};
}
