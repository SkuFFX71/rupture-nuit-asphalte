// GPS for the BFC map. IGN geocoding and routing use geographic coordinates;
// the game uses Lambert-93 metres relative to manifest.origin.
const n=.7256077650532670,c=11754255.426096,Xs=700000,Ys=12655612.049876,e=.0818191910428158;
const rad=Math.PI/180,deg=180/Math.PI;
export function project(lon,lat,origin){
  const p=lat*rad,s=Math.sin(p),L=Math.log(Math.tan(Math.PI/4+p/2)*Math.pow((1-e*s)/(1+e*s),e/2));
  const R=c*Math.exp(-n*L),g=n*(lon-3)*rad;
  return {x:Xs+R*Math.sin(g)-origin[0],z:Ys-R*Math.cos(g)-origin[1]};
}
export function unproject(x,z,origin){
  const X=x+origin[0]-Xs,Y=Ys-z-origin[1],R=Math.hypot(X,Y),L=-Math.log(R/c)/n;
  let p=2*Math.atan(Math.exp(L))-Math.PI/2;
  for(let i=0;i<8;i++){const s=Math.sin(p);p=2*Math.atan(Math.exp(L)*Math.pow((1+e*s)/(1-e*s),e/2))-Math.PI/2;}
  return [3+Math.atan2(X,Y)/n*deg,p*deg];
}
const fold=s=>String(s).normalize('NFD').replace(/\p{M}/gu,'').toLowerCase().replace(/[^a-z0-9]+/g,' ').trim();
const dist=(a,b)=>Math.hypot(a.x-b.x,a.z-b.z);
const fmt=d=>d>=1000?(d/1000).toFixed(1)+' km':Math.round(d)+' m';
const id=(x,z)=>x+'_'+z;
export function inMap(region,p){
  if(!Number.isFinite(p.x)||!Number.isFinite(p.z))return false;
  const k=id(Math.floor(p.x/region.size),Math.floor(p.z/region.size));
  return Object.hasOwn(region.config.tiles,k)||Boolean(region.neighborConfig?.tiles?.[k]);
}
export function routeMetrics(points,actor){
  let total=0,best=Infinity,at=0,next=null;
  for(let i=1;i<points.length;i++){
    const a=points[i-1],b=points[i],dx=b.x-a.x,dz=b.z-a.z,len=Math.hypot(dx,dz);
    if(!len)continue;
    const t=Math.max(0,Math.min(1,((actor.x-a.x)*dx+(actor.z-a.z)*dz)/(len*len)));
    const gap=Math.hypot(actor.x-a.x-t*dx,actor.z-a.z-t*dz);
    if(gap<best){best=gap;at=total+t*len;next=b;}
    total+=len;
  }
  return {remaining:Math.max(0,total-at),gap:best,next};
}
async function json(url,signal){
  const r=await fetch(url,{signal,headers:{Accept:'application/json'}});
  if(!r.ok)throw Error('Service IGN indisponible ('+r.status+').');
  return r.json();
}
export class GameGPS {
  constructor(region){
    this.region=region;this.points=[];this.destination=null;this.actor=null;this.lastMetric=0;
    this.searchSequence=0;this.routeSequence=0;this.open=false;this.busy=false;
    this.mount();
  }
  get adapter(){return globalThis.ruptureGpsAdapter;}
  getActor(){return this.adapter?.actor(this.region)||null;}
  mount(){
    if(typeof document==='undefined'||!document.body)return;
    document.getElementById('bfc-gps-root')?.remove();
    const root=document.createElement('div');root.id='bfc-gps-root';
    root.innerHTML='<style>#bfc-gps-root{position:fixed;right:12px;top:82px;z-index:11000;color:#f5fbff;font:14px system-ui,sans-serif;pointer-events:none;max-width:calc(100vw - 24px)}#bfc-gps-root *{box-sizing:border-box}#bfc-gps-root button,#bfc-gps-root input{font:inherit;pointer-events:auto;color:#f5fbff;background:#172b3b;border:1px solid #557487;border-radius:8px;padding:9px 12px;min-height:40px}#bfc-gps-root button{cursor:pointer}#bfc-gps-root button:disabled{opacity:.45;cursor:default}#bfc-gps-root button:focus-visible,#bfc-gps-root input:focus-visible{outline:2px solid #4ee6f0}#bfc-gps-root .gps-panel{pointer-events:auto;background:#101b25f5;border:1px solid #557487;border-radius:12px;padding:12px;width:min(365px,calc(100vw - 24px));max-height:70vh;overflow:auto;box-shadow:0 6px 24px #0009}#bfc-gps-root .gps-panel[hidden],#bfc-gps-root [hidden]{display:none!important}#bfc-gps-root .gps-row{display:flex;gap:6px;align-items:center;margin:8px 0}#bfc-gps-root input{width:100%;min-width:0}#bfc-gps-root .gps-results{display:grid;gap:5px;margin:6px 0}#bfc-gps-root .gps-results button{text-align:left}#bfc-gps-root .gps-status{margin:8px 0;overflow-wrap:anywhere}#bfc-gps-root .gps-hud{pointer-events:none;background:#101b25df;padding:7px 10px;border-radius:8px;margin:5px 0;max-width:260px}#bfc-gps-root .gps-primary{background:#176773}</style><button type="button" class="gps-toggle" aria-expanded="false">GPS · G</button><div class="gps-hud" hidden></div><section class="gps-panel" hidden aria-label="GPS"><div class="gps-row"><strong style="flex:1">Destination GPS</strong><button class="gps-close" type="button" aria-label="Fermer">×</button></div><form class="gps-row"><input type="search" aria-label="Adresse ou commune" placeholder="Adresse, commune, commerce" autocomplete="off"><button type="submit">Chercher</button></form><div class="gps-results"></div><div class="gps-status" role="status" aria-live="polite">Recherche dans la carte Bourgogne–Franche-Comté.</div><div class="gps-row"><button type="button" class="gps-drive gps-primary" disabled>Rouler</button><button type="button" class="gps-teleport" disabled>Téléporter</button></div><div class="gps-row"><button type="button" class="gps-clear">Annuler le GPS</button></div><small>Adresses et itinéraires : IGN / Géoplateforme. Les adresses saisies sont envoyées à ce service.</small></section>';
    document.body.append(root);this.root=root;
    const q=s=>root.querySelector(s);
    this.panel=q('.gps-panel');this.toggle=q('.gps-toggle');this.hud=q('.gps-hud');this.input=q('input');
    this.results=q('.gps-results');this.status=q('.gps-status');this.drive=q('.gps-drive');this.tele=q('.gps-teleport');
    this.toggle.onclick=()=>this.show(!this.open);q('.gps-close').onclick=()=>this.show(false);
    q('form').onsubmit=event=>{event.preventDefault();this.search(this.input.value);};
    this.drive.onclick=()=>this.startRoute();this.tele.onclick=()=>this.teleport();
    q('.gps-clear').onclick=()=>this.clear();
    root.addEventListener('keydown',event=>event.stopPropagation());
    root.addEventListener('keyup',event=>event.stopPropagation());
    this.keyHandler=event=>{
      if(!root.isConnected){window.removeEventListener('keydown',this.keyHandler,true);return;}
      if(!this.getActor()||event.repeat)return;
      if(event.code==='Escape'&&this.open){event.preventDefault();event.stopImmediatePropagation();this.show(false);return;}
      if(event.code==='KeyG'&&!/INPUT|TEXTAREA|SELECT/.test(event.target?.tagName||'')){event.preventDefault();event.stopImmediatePropagation();this.show(!this.open);}
    };
    window.addEventListener('keydown',this.keyHandler,true);
    const refresh=()=>{
      if(!root.isConnected)return;
      const active=Boolean(this.getActor());root.hidden=!active;
      if(!active&&this.open)this.show(false);
      this.updateButtons();
      setTimeout(refresh,350);
    };refresh();
  }
  show(open){
    if(!this.root)return;
    this.open=open;this.panel.hidden=!open;this.toggle.setAttribute('aria-expanded',String(open));
    if(open){this.input.focus();}else if(this.root.contains(document.activeElement)){document.activeElement.blur();}
  }
  say(s){if(this.status)this.status.textContent=s;}
  updateButtons(){
    if(!this.drive)return;
    this.drive.disabled=this.busy||!this.destination||!this.getActor();
    this.input.disabled=Boolean(this.teleporting);
    this.results.querySelectorAll('button').forEach(b=>b.disabled=Boolean(this.teleporting));
    this.tele.disabled=this.busy||!this.destination||!this.adapter?.canTeleport(this.region);
  }
  select(p){
    if(this.teleporting)return;
    this.routeSequence++;this.routeAbort?.abort();this.busy=false;
    this.destination=p;this.points=[];this.hud.hidden=true;
    this.say(p.label+' — choisis Rouler ou Téléporter.');this.updateButtons();
  }
  async search(value){
    if(this.teleporting)return;
    const query=value.trim();if(query.length<2){this.say('Saisis une adresse ou une commune.');return;}
    this.searchAbort?.abort();const abort=new AbortController();this.searchAbort=abort;const seq=++this.searchSequence;
    this.results.replaceChildren();this.say('Recherche…');
    const region=this.region,actor=this.getActor()||{x:0,z:0};
    const names=(region.landmarks?.search(query,null,actor.x,actor.z)||[]).map(p=>({...p,label:p.name+(p.town?' · '+p.town:'')}));
    const cities=[...(region.detailPlaces||[]),...(region.config.cities||[])].filter(p=>fold(p.name).includes(fold(query))).map(p=>({...p,label:p.name}));
    let remote=[],failed=false;
    try{
      const u=new URL('https://data.geopf.fr/geocodage/search');u.searchParams.set('q',query);u.searchParams.set('limit','12');
      const data=await json(u,abort.signal);
      remote=(data.features||[]).filter(f=>f.geometry?.type==='Point').map(f=>({...project(f.geometry.coordinates[0],f.geometry.coordinates[1],region.config.origin),label:f.properties?.label||query}));
    }catch(error){if(abort.signal.aborted)return;failed=true;}
    if(seq!==this.searchSequence)return;
    const seen=new Set(),matches=[...names,...remote,...cities].filter(p=>{const key=Math.round(p.x/4)+'_'+Math.round(p.z/4)+'_'+fold(p.label);if(!inMap(region,p)||seen.has(key))return false;seen.add(key);return true;}).slice(0,18);
    for(const p of matches){
      const b=document.createElement('button');b.type='button';b.textContent=p.label;b.onclick=()=>this.select(p);this.results.append(b);
    }
    this.say(matches.length?'Sélectionne la destination.':failed?'Service IGN indisponible et aucun repère local trouvé.':'Aucun résultat dans la carte jouable.');
  }
  async startRoute(){
    const actor=this.getActor(),destination=this.destination;if(!actor||!destination||this.busy)return;
    this.routeAbort?.abort();const abort=new AbortController();this.routeAbort=abort;const seq=++this.routeSequence;
    this.busy=true;this.updateButtons();this.say('Calcul de l’itinéraire…');
    try{
      const u=new URL('https://data.geopf.fr/navigation/itineraire');
      const origin=this.region.config.origin;
      const start=unproject(actor.x,actor.z,origin),end=unproject(destination.x,destination.z,origin);
      const params={resource:'bdtopo-osrm',start:start.join(','),end:end.join(','),profile:'car',optimization:'fastest',geometryFormat:'geojson',crs:'EPSG:4326',getSteps:'false',distanceUnit:'meter',timeUnit:'second'};
      for(const [k,v] of Object.entries(params))u.searchParams.set(k,v);
      const data=await json(u,abort.signal);
      if(seq!==this.routeSequence)return;
      const coords=data.geometry?.coordinates;
      if(!Array.isArray(coords)||coords.length<2)throw Error('Aucun itinéraire routier disponible.');
      const points=coords.map(p=>project(p[0],p[1],origin));
      if(points.some(p=>!inMap(this.region,p)))throw Error('L’itinéraire quitte la carte jouable.');
      this.points=points;this.lastMetric=0;this.say('Itinéraire actif : '+destination.label);this.show(false);
    }catch(error){if(seq===this.routeSequence&&!abort.signal.aborted)this.say(error.message);}
    finally{if(seq===this.routeSequence){this.busy=false;this.updateButtons();}}
  }
  async teleport(){
    if(this.busy||!this.destination||!this.adapter?.canTeleport(this.region))return;
    const p=this.destination;this.teleporting=true;this.busy=true;this.updateButtons();this.say('Chargement du secteur d’arrivée…');
    try{await this.adapter.teleport(this.region,p);this.points=[];this.destination=null;this.hud.hidden=true;this.say('Téléportation terminée.');this.show(false);}
    catch(error){this.say(error.message);}
    finally{this.teleporting=false;this.busy=false;this.updateButtons();}
  }
  clear(){
    if(this.teleporting)return;
    this.routeSequence++;this.routeAbort?.abort();this.busy=false;this.points=[];this.destination=null;
    this.hud.hidden=true;this.say('GPS désactivé.');this.updateButtons();
  }
  paint(ctx,x,z,actor,radar=false){
    if(!this.destination)return;
    const p=this.destination;ctx.save();
    if(radar){ctx.beginPath();ctx.rect(0,0,180,120);ctx.clip();}
    if(this.points.length>1){
      ctx.beginPath();this.points.forEach((v,i)=>i?ctx.lineTo(x(v.x),z(v.z)):ctx.moveTo(x(v.x),z(v.z)));
      ctx.lineJoin='round';ctx.lineCap='round';ctx.strokeStyle='#092732';ctx.lineWidth=radar?6:4;ctx.stroke();
      ctx.strokeStyle='#35e8f5';ctx.lineWidth=radar?3:2;ctx.stroke();
    }
    ctx.beginPath();ctx.arc(x(p.x),z(p.z),radar?5:6,0,Math.PI*2);ctx.fillStyle='#ffcb73';ctx.fill();ctx.strokeStyle='#17212a';ctx.lineWidth=2;ctx.stroke();ctx.restore();
    if(radar&&this.points.length&&performance.now()-this.lastMetric>400){
      this.lastMetric=performance.now();const m=routeMetrics(this.points,actor);
      const arrival=dist(actor,this.points[this.points.length-1])<35;
      this.hud.hidden=false;this.hud.textContent=arrival?'GPS · Destination atteinte':('GPS · '+fmt(m.remaining)+' · '+p.label+(m.gap>120?' · Hors itinéraire, ouvrir GPS pour recalculer':''));
      if(arrival){this.points=[];this.say('Destination atteinte.');}
    }
  }
}
