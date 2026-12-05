export const LANDMARK_TYPES = {
  school:['École','#e7c77d'], sport:['Équipement sportif','#8dce95'], cemetery:['Cimetière','#b3bab7'], parking:['Parking','#9ebbe6'],
  townhall:['Mairie','#d5d9ff'], community:['Salle des fêtes','#ffcfa2'],
  bakery:['Boulangerie','#ffbf72'], tobacco:['Tabac','#ff8f87'], church:['Église ou chapelle','#d7baff'],
  grocery:['Commerce alimentaire','#a3e8a0'], shop:['Magasin','#9dd8ff'], food:['Bar ou restaurant','#ffc4e5'],
  fuel:['Station-service','#9be4f3'], pharmacy:['Pharmacie','#8decbd'], marketplace:['Marché','#f4dc91'],
};

const CELL = 512;
const FACADE_RANGE = 70;
const FACADE_LIMIT = 12;
const gridKey = (x,z) => `${Math.floor(x/CELL)}_${Math.floor(z/CELL)}`;
const fold = text => text.toLowerCase().normalize('NFD').replace(/\p{M}/gu,'').replace(/[^a-z0-9]+/g,' ').trim();
const priority = {church:0,bakery:0,tobacco:0,grocery:1,fuel:1,pharmacy:1,marketplace:1};

export class Landmarks {
  constructor(places) {
    this.cells = new Map();
    this.places = places.map(([id,x,z,type,name,town,photo]) => {
      const label = LANDMARK_TYPES[type][0];
      const place = {id,x,z,type,name:name||label,town,photo,hasName:Boolean(name),label};
      place.search = fold(`${name} ${label} ${town} ${type==='church'?'église chapelle cathédrale basilique':''}`);
      const key=gridKey(x,z);
      if(!this.cells.has(key))this.cells.set(key,[]);
      this.cells.get(key).push(place);
      return place;
    });
  }

  nearby(x,z,radius) {
    const result=[];
    for(let i=Math.floor((x-radius)/CELL);i<=Math.floor((x+radius)/CELL);i++){
      for(let j=Math.floor((z-radius)/CELL);j<=Math.floor((z+radius)/CELL);j++){
        for(const place of this.cells.get(`${i}_${j}`)||[]){
          if((place.x-x)**2+(place.z-z)**2<=radius**2)result.push(place);
        }
      }
    }
    return result;
  }

  search(query,type,x,z) {
    const normalized=fold(query);
    const words=normalized.split(' ').filter(Boolean);
    const rank=place=>place.search.startsWith(normalized)?0:1;
    const byDistance=place=>(place.x-x)**2+(place.z-z)**2;
    const source=words.length||type?this.places:this.nearby(x,z,12000);
    return source.filter(place=>(!type||place.type===type)&&words.every(word=>place.search.includes(word)))
      .sort((a,b)=>(words.length?rank(a)-rank(b):0)||byDistance(a)-byDistance(b)).slice(0,14);
  }

  radar(ctx,player,x,z) {
    const cells=new Set();
    const distance=place=>(place.x-player.x)**2+(place.z-player.z)**2;
    const ordered=this.nearby(player.x,player.z,620).sort((a,b)=>(priority[a.type]??2)-(priority[b.type]??2)||distance(a)-distance(b));
    for(const place of ordered){
      const px=x(place.x),pz=z(place.z);
      if(px<3||px>177||pz<3||pz>117)continue;
      const cell=`${Math.round(px/12)}_${Math.round(pz/12)}`;
      if(cells.has(cell))continue;
      cells.add(cell);
      ctx.fillStyle=LANDMARK_TYPES[place.type][1];ctx.strokeStyle='#141e22';ctx.lineWidth=1.25;
      ctx.beginPath();ctx.arc(px,pz,2.8,0,Math.PI*2);ctx.fill();ctx.stroke();
      if(cells.size===14)break;
    }
  }
}

function facade(place,region) {
  const road=region.nearest(place.x,place.z,52,true).point;
  if(!road)return null;
  let best=null;
  for(const building of region.nearbyBuildings(place.x,place.z,18)){
    if(building.customExterior||building.type===6||building.h<2.3)continue;
    const {polygon,rings}=building;
    const limit=rings[1]??polygon.length/2;
    let inside=false, gap=Infinity, face=null;
    for(let i=0,j=limit-1;i<limit;j=i++){
      const ax=building.x+polygon[2*j],az=building.z+polygon[2*j+1];
      const bx=building.x+polygon[2*i],bz=building.z+polygon[2*i+1];
      const dx=bx-ax,dz=bz-az,length=Math.hypot(dx,dz);
      if(length<.01)continue;
      if((az>place.z)!==(bz>place.z)&&place.x<(place.z-az)*dx/dz+ax)inside=!inside;
      const t=((place.x-ax)*dx+(place.z-az)*dz)/(length*length);
      const nearest=Math.min(1,Math.max(0,t));
      gap=Math.min(gap,Math.hypot(ax+dx*nearest-place.x,az+dz*nearest-place.z));
      if(length<2.4)continue;
      const width=Math.min(isCarrefourPilot(place)?6:4.4,length*.76), margin=width/(2*length);
      const along=Math.min(1-margin,Math.max(margin,t));
      const x=ax+dx*along,z=az+dz*along;
      let nx=dz/length,nz=-dx/length;
      if(nx*(x-building.x)+nz*(z-building.z)<0){nx=-nx;nz=-nz;}
      const toRoad=Math.hypot(road.x-x,road.z-z);
      if(toRoad<1||(nx*(road.x-x)+nz*(road.z-z))/toRoad<.24)continue;
      const score=Math.hypot(x-place.x,z-place.z)+toRoad*.24;
      if(!face||score<face.score)face={building,x,z,nx,nz,width,score};
    }
    if(face&&(inside||gap<=2.5)){
      face.score+=(inside?0:12)+gap*.35;
      if(!best||face.score<best.score)best=face;
    }
  }
  return best;
}

function isCarrefourPilot(place){
  return place.type!=='fuel'&&/carrefour\s+contact/i.test(place.name||'');
}

// Carrefour symbol: Simple Icons, https://github.com/simple-icons/simple-icons/blob/develop/icons/carrefour.svg
// Contact lettering is a local approximation, not the official wordmark artwork.
function drawCarrefourContact(ctx){
  ctx.fillStyle='#f8f8f4';ctx.fillRect(0,0,768,256);
  ctx.fillStyle='#237844';ctx.textAlign='center';ctx.textBaseline='middle';
  ctx.font='bold 92px Georgia, serif';ctx.fillText('Carrefour',270,93,480);
  ctx.font='italic 76px Georgia, serif';ctx.fillText('contact',270,185,470);
  ctx.save();ctx.translate(530,24);ctx.scale(8.7,8.7);
  ctx.fill(new Path2D('M12.14 4.045c-2.569 0-3.572 3.64-3.572 7.979 0 4.34 1.003 7.931 3.572 7.931 1.541 0 2.855-.903 2.86-1.645a.625.625 0 0 0-.199-.453c-.73-.706-1.016-1.412-1.018-2.034-.005-1.189 1.026-2.074 1.977-2.074 1.306 0 2.077 1.027 2.077 2.357 0 1.26-.537 2.31-1.121 3.15a.193.193 0 0 0-.034.107c0 .065.04.12.098.12.035 0 .076-.02.122-.065l6.561-6.344c.328-.28.537-.608.537-1.073 0-.468-.21-.794-.537-1.073l-6.561-6.346c-.045-.045-.087-.064-.122-.064-.059 0-.097.055-.098.12 0 .035.01.073.034.107.584.84 1.12 1.89 1.12 3.15 0 1.329-.77 2.356-2.076 2.356-.95 0-1.982-.884-1.977-2.073.002-.622.288-1.328 1.018-2.033A.624.624 0 0 0 15 5.69c-.004-.743-1.319-1.646-2.86-1.646m-5.043.537L.537 10.93C.209 11.207 0 11.534 0 12c0 .465.21.793.537 1.073l6.56 6.345c.042.043.083.06.117.06.062 0 .105-.057.103-.123a.188.188 0 0 0-.057-.123C5.72 17.32 4.6 15.126 4.6 12.024c0-3.104 1.12-5.341 2.66-7.255a.185.185 0 0 0 .057-.123c.002-.068-.04-.123-.103-.123-.034 0-.075.017-.117.06'));ctx.restore();
}

export class LandmarkSigns {
  constructor(THREE,scene,region) {
    Object.assign(this,{THREE,scene,region,active:new Map()});
    this.geometry=new THREE.PlaneGeometry(1,1);
  }

  update(x,z) {
    if(!this.region.landmarks)return;
    const key=`${Math.floor(x/20)}_${Math.floor(z/20)}_${this.region.buildingRevision}`;
    if(key===this.key)return;
    this.key=key;
    const distance=place=>(place.x-x)**2+(place.z-z)**2;
    const nearby=this.region.landmarks.nearby(x,z,FACADE_RANGE)
      .filter(place=>place.hasName&&!['n286213288','n1270431356','n286213265','n12129531201'].includes(place.id)&&place.type!=='church'&&place.type!=='marketplace'&&!place.id.startsWith('aberg-')&&place.type!=='sport'&&place.type!=='cemetery'&&place.type!=='parking')
      .sort((a,b)=>distance(a)-distance(b));
    const keep=new Set();
    for(const place of nearby){
      const base=facade(place,this.region);
      if(!base)continue;
      keep.add(place.id);
      const old=this.active.get(place.id);
      if(old&&old.userData.building===base.building)continue;
      if(old)this.remove(place.id,old);
      this.add(place,base);
      if(keep.size===FACADE_LIMIT)break;
    }
    for(const [id,mesh] of this.active)if(!keep.has(id))this.remove(id,mesh);
  }

  remove(id,mesh) {
    mesh.removeFromParent();
    mesh.material.map.dispose();
    mesh.material.dispose();
    this.active.delete(id);
  }

  add(place,face) {
    const {THREE,region}=this,{building,x,z,nx,nz,width}=face;
    const branded=isCarrefourPilot(place);
    const canvas=document.createElement('canvas');canvas.width=branded?768:512;canvas.height=branded?256:112;
    const ctx=canvas.getContext('2d');
    // The geographic scene is mirrored by the display canvas (scaleX(-1)),
    // so the lettering is mirrored in the texture to read correctly on screen.
    if(branded)drawCarrefourContact(ctx);
    else{
    const color=LANDMARK_TYPES[place.type][1];
    ctx.fillStyle='#222624';ctx.fillRect(0,0,512,112);
    ctx.fillStyle=color;ctx.fillRect(0,0,512,7);
    ctx.textAlign='center';ctx.textBaseline='middle';
    ctx.font='bold 49px system-ui';ctx.fillText(place.name,256,55,474);
    ctx.font='18px system-ui';ctx.fillStyle='#f2e9da';ctx.fillText(place.label.toUpperCase(),256,91,470);
    }
    const texture=new THREE.CanvasTexture(canvas);texture.colorSpace=THREE.SRGBColorSpace;texture.anisotropy=4;texture.repeat.x=-1;texture.offset.x=1;
    const mesh=new THREE.Mesh(this.geometry,new THREE.MeshStandardMaterial({map:texture,roughness:.75}));
    mesh.name=`Enseigne · ${place.name}`;mesh.userData.building=building;
    const signWidth=branded?Math.min(width,Math.max(1.2,(building.h-.45)*3)):width;
    const signHeight=branded?signWidth/3:Math.min(.65,width*.22);
    const y=Math.min(region.height(x,z)+(branded?3.5:2.85),building.y+building.h-signHeight*.5-.18);
    mesh.position.set(x+nx*.075,y,z+nz*.075);mesh.rotation.y=Math.atan2(nx,nz);
    mesh.scale.set(signWidth,signHeight,1);
    this.scene.add(mesh);this.active.set(place.id,mesh);
  }
}
