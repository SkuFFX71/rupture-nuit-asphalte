import { signalAspect } from './traffic-signals.js';

const COLLISION={bollard:[.185,.72,.185],lamp:[.24,7.58,.24],camera:[.24,4.58,.24],
  call_box:[.25,1.39,.21],toll_booth:[1.36,2.12,2.44],j11:[.174,.72,.174],j12:[.174,.72,.174],
  j14a:[.42,1.03,.42],j14b:[.42,1.03,.42],traffic_light:[.10,2.7,.10],stop:[.10,2.2,.10],yield:[.10,2.2,.10],
  fence:[2.48,1.91,.071],screen_concrete:[2.98,2.92,.15],screen_wood:[2.98,2.92,.15],screen_glass:[2.98,2.92,.15]};

const cellSize=320;
const faceSigns=/^(?:d(?:20|21|30|40|60)|sign_twin|service_board|town_(?:in|out)|stop|yield|no_entry|priority|bend_(?:left|right)|roundabout|motorway(?:_end)?|shield_[ande]|exit|work_warning|zone_(?:end_)?30|restrictions_end|(?:end_)?speed_\d+|vms)$/;
const lensIndex=new Map([['rouge',0],['orange',1],['vert',2]]);
const lensOn=[0xfc2215,0xffac10,0x23da66];
const lensOff=[0x2d1112,0x2d1c0c,0x0b291a];
// Local bounds of the galvanized beam and the two posts in gs4-meshy.glb.
const railBoxes=[
  [-.0525,.6105,0,.275,.409,4.004],
  [-.064,.2025,-1.03,.210,.405,.109],
  [-.064,.2025,1.03,.210,.405,.109],
];

function compact(THREE,model,keepSymbolOrientation) {
  const parts=new Map();
  const p=new THREE.Vector3(),n=new THREE.Vector3(),transform=new THREE.Matrix3();
  model.traverse(object=>{
    if(!object.isMesh)return;
    const material=object.material;
    if(!parts.has(material))parts.set(material,{p:[],n:[],uv:[],f:[]});
    const batch=parts.get(material),geometry=object.geometry;
    const position=geometry.attributes.position,normal=geometry.attributes.normal,uv=geometry.attributes.uv;
    const start=batch.p.length/3;
    transform.getNormalMatrix(object.matrixWorld);
    for(let i=0;i<position.count;i++){
      p.fromBufferAttribute(position,i).applyMatrix4(object.matrixWorld);
      batch.p.push(keepSymbolOrientation?-p.x:p.x,p.y,p.z);
      if(normal)n.fromBufferAttribute(normal,i).applyMatrix3(transform).normalize();else n.set(0,1,0);
      batch.n.push(keepSymbolOrientation?-n.x:n.x,n.y,n.z);
      batch.uv.push(uv?uv.getX(i):0,uv?uv.getY(i):0);
    }
    const at=i=>start+(geometry.index?geometry.index.getX(i):i);
    const count=geometry.index?.count??position.count;
    for(let i=0;i<count;i+=3){
      batch.f.push(at(i),at(i+(keepSymbolOrientation?2:1)),at(i+(keepSymbolOrientation?1:2)));
    }
  });
  return [...parts].map(([material,source])=>{
    const geometry=new THREE.BufferGeometry();
    geometry.setAttribute('position',new THREE.Float32BufferAttribute(source.p,3));
    geometry.setAttribute('normal',new THREE.Float32BufferAttribute(source.n,3));
    geometry.setAttribute('uv',new THREE.Float32BufferAttribute(source.uv,2));
    geometry.setIndex(source.f);
    return {geometry,material};
  });
}

export class RoadKitModels {
  constructor(THREE,scene,base,loader,onReady,hasTraffic=false) {
    this.THREE=THREE;
    this.scene=scene;
    this.tiles=new Map();
    this.compacted=new Map();
    this.raw=null;
    this.hasTraffic=hasTraffic;
    this.lensMaterial=new THREE.MeshBasicMaterial({toneMapped:false});
    const main=loader.loadAsync(new URL('roadkit/roadkit.glb?v=0.5.15-traffic',base).href);
    const rail=Promise.all([
      loader.loadAsync(new URL('roadkit/gs4-meshy.glb',base).href),
      fetch(new URL('roadkit/gs4-meshy.json',base)).then(response=>{
        if(!response.ok)throw new Error(`Implantation GS4 (${response.status})`);
        return response.json();
      }),
    ]).catch(error=>{console.warn('Glissière Meshy',error);return null;});
    this.load=Promise.all([main,rail]).then(([asset,meshRail])=>{
      this.raw=asset.scene;
      if(meshRail){
        this.raw.add(meshRail[0].scene);
        this.meshRail=meshRail[1];
      }
      this.raw.updateMatrixWorld(true);
      onReady();
    }).catch(error=>console.warn('Catalogue RoadKit',error));
  }

  model(name,lod) {
    const key=`${name}__lod${lod}`;
    if(!this.compacted.has(key)){
      const node=this.raw?.getObjectByName(key);
      this.compacted.set(key,node?compact(this.THREE,node,faceSigns.test(name)):[]);
    }
    return this.compacted.get(key);
  }

  add(tile,height,roadAt) {
    if(!this.raw||(!tile.roadKit&&!tile.traffic))return [];
    if(this.tiles.has(tile))return this.tiles.get(tile).blocks;
    const cells=new Map(), blocks=[], gates=[];
    const place=(name,x,y,z,yaw,sx=1,sz=1,pitch=0,control=false,signal=null)=>{
      const ix=Math.floor(x/cellSize),iz=Math.floor(z/cellSize),key=`${ix}:${iz}:${control}`;
      if(!cells.has(key))cells.set(key,{x:tile.originX+(ix+.5)*cellSize,z:tile.originZ+(iz+.5)*cellSize,control,groups:new Map(),level:-1,meshes:[],lenses:[]});
      const cell=cells.get(key);
      if(!cell.groups.has(name))cell.groups.set(name,[]);
      cell.groups.get(name).push([x+tile.originX,y,z+tile.originZ,yaw,sx,sz,pitch,signal]);
    };
    const signs=tile.traffic?.signs||[];
    const mappedSigns=new Set(signs.map(([, , ,kind,id])=>`${id}:${kind}`));
    for(const [x,z,yaw,kind,id,length] of tile.roadKit?.props||[]){
      if((this.hasTraffic&&kind==='traffic_light')||mappedSigns.has(`${id}:${kind}`))continue;
      const name=kind==='toll'?'toll_booth':kind;
      const model=this.raw.getObjectByName(`${name}__lod0`);
      if(!model)continue;
      const road=roadAt(x,z);
      if(kind==='toll_barrier'){
        if(road.kind<=1&&road.gap<-.8)gates.push({x:tile.originX+x,y:height(x,z),z:tile.originZ+z,yaw,scale:length/3.2,view:null});
        continue;
      }
      if(kind==='crosswalk'&&road.kind>7)continue;
      if(kind!=='crosswalk'&&road.gap<.60)continue;
      const y=height(x,z)+(kind==='crosswalk'?.092:0);
      const sx=length?length/(kind==='fence'?2.51:3):kind==='crosswalk'?(road.width||6.2)/6.2:1;
      place(name,x,y,z,yaw,sx);
      const shape=COLLISION[name];
      if(!shape)continue;
      blocks.push([x,y+shape[1]*.5,z,shape[0]*sx,shape[1],shape[2],0,yaw,0]);
    }
    for(const [x,z,yaw,kind,,stack] of signs){
      if(!this.raw.getObjectByName(`${kind}__lod0`)||roadAt(x,z).gap<.60)continue;
      const ground=height(x,z),shift=stack*.67;
      place(kind,x,ground+shift,z,yaw,1,1,0,true);
      if(stack===0)blocks.push([x,ground+1.1,z,.10,2.2,.10,0,yaw,0]);
    }
    for(const [x,z,yaw,junction,phase,count] of tile.traffic?.lights||[]){
      if(roadAt(x,z).gap<.60)continue;
      const y=height(x,z);
      place('traffic_light',x,y,z,yaw,1,1,0,true,[junction,phase,count]);
      blocks.push([x,y+1.35,z,.10,2.7,.10,0,yaw,0]);
    }
    if(this.meshRail?.tile===`${tile.x}_${tile.z}`){
      const rotation=new this.THREE.Euler(),center=new this.THREE.Vector3();
      for(const [ax,az,bx,bz] of this.meshRail.sections){
        const x=(ax+bx)*.5,z=(az+bz)*.5;
        if(Math.min(roadAt(ax,az).gap,roadAt(x,z).gap,roadAt(bx,bz).gap)<.60)continue;
        const dx=ax-bx,dz=az-bz,ay=height(ax,az),by=height(bx,bz);
        const run=Math.hypot(dx,dz),y=(ay+by)*.5;
        const dy=ay-by,yaw=Math.atan2(dx,dz),pitch=-Math.atan2(dy,run);
        const sz=Math.hypot(run,dy)/4;
        place('gs4_meshy',x,y,z,yaw,1,sz,pitch);
        rotation.set(pitch,yaw,0,'YXZ');
        for(const [px,py,pz,w,h,d] of railBoxes){
          center.set(px,py,pz*sz).applyEuler(rotation);
          blocks.push([x+center.x,y+center.y,z+center.z,w,h,d*sz,0,yaw,pitch]);
        }
      }
    }
    this.tiles.set(tile,{cells,blocks,gates});
    return blocks;
  }

  update(x,z,seconds=Math.floor(performance.now()/1000)) {
    if(!this.raw)return;
    const {THREE,scene}=this;
    const pose=new THREE.Object3D(),colour=new THREE.Color();
    for(const {cells} of this.tiles.values())for(const cell of cells.values()){
      const range=Math.hypot(x-cell.x,z-cell.z);
      const level=cell.control ? (range<420?0:range<680?1:range<950?2:-1) :
        (range<490?0:range<1050?1:range<2050?2:-1);
      if(cell.level===level){
        this.updateLights(cell,seconds,colour);
        continue;
      }
      for(const mesh of cell.meshes){mesh.removeFromParent();mesh.dispose();}
      cell.level=level;cell.meshes=[];cell.lenses=[];cell.signalTime=null;
      if(level<0)continue;
      for(const [model,placements] of cell.groups){
        for(const {geometry,material} of this.model(model,level)){
          const lens=cell.control&&model==='traffic_light'?lensIndex.get(material.name):undefined;
          const batch=new THREE.InstancedMesh(geometry,lens===undefined?material:this.lensMaterial,placements.length);
          batch.name=`RoadKit ${model} · LOD ${level}`;
          for(const [i,[px,py,pz,yaw,sx,sz,pitch]] of placements.entries()){
            pose.position.set(px,py,pz);
            pose.rotation.set(pitch,yaw,0,'YXZ');
            pose.scale.set(sx,1,sz);
            pose.updateMatrix();
            batch.setMatrixAt(i,pose.matrix);
          }
          batch.computeBoundingSphere();scene.add(batch);cell.meshes.push(batch);
          if(lens!==undefined)cell.lenses.push({batch,lens,placements});
        }
      }
      this.updateLights(cell,seconds,colour);
    }
    for(const {gates} of this.tiles.values())for(const gate of gates){
      const range=Math.hypot(x-gate.x,z-gate.z);
      if(range>230){gate.view?.removeFromParent();gate.view=null;continue;}
      if(!gate.view){
        const view=this.raw.getObjectByName('toll_barrier__lod0').clone(true);
        const hinge=new THREE.Group(),arm=[];
        view.traverse(object=>{if(object.isMesh&&/Lisse[ _]levante|Bande[ _]rouge/i.test(object.name))arm.push(object);});
        view.add(hinge);hinge.position.set(-1.63,.89,0);
        view.updateMatrixWorld(true);
        for(const item of arm)hinge.attach(item);
        view.position.set(gate.x,gate.y,gate.z);view.rotation.y=gate.yaw;view.scale.x=gate.scale;
        gate.view=view;gate.hinge=hinge;scene.add(view);
      }
      const target=range<32?1.47:0;
      gate.hinge.rotation.z+=(target-gate.hinge.rotation.z)*.30;
    }
  }

  updateLights(cell,seconds,colour) {
    if(!cell.lenses.length||cell.signalTime===seconds)return;
    cell.signalTime=seconds;
    for(const {batch,lens,placements} of cell.lenses){
      for(const [i,placement] of placements.entries()){
        const active=signalAspect(seconds,...placement[7])===lens;
        batch.setColorAt(i,colour.setHex((active?lensOn:lensOff)[lens]));
      }
      batch.instanceColor.needsUpdate=true;
    }
  }

  remove(tile) {
    const entry=this.tiles.get(tile);
    if(!entry)return;
    for(const {meshes} of entry.cells.values())for(const mesh of meshes){mesh.removeFromParent();mesh.dispose();}
    for(const gate of entry.gates)gate.view?.removeFromParent();
    this.tiles.delete(tile);
  }
}
