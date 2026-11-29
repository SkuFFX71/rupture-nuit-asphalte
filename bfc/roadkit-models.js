const COLLISION={bollard:[.185,.72,.185],lamp:[.24,7.58,.24],camera:[.24,4.58,.24],
  call_box:[.25,1.39,.21],toll_booth:[1.36,2.12,2.44],j11:[.174,.72,.174],j12:[.174,.72,.174],
  j14a:[.42,1.03,.42],j14b:[.42,1.03,.42],traffic_light:[.10,2.7,.10],stop:[.10,2.2,.10],yield:[.10,2.2,.10],
  fence:[2.48,1.91,.071],screen_concrete:[2.98,2.92,.15],screen_wood:[2.98,2.92,.15],screen_glass:[2.98,2.92,.15]};

const cellSize=320;

function compact(THREE,model) {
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
      batch.p.push(p.x,p.y,p.z);
      if(normal)n.fromBufferAttribute(normal,i).applyMatrix3(transform).normalize();else n.set(0,1,0);
      batch.n.push(n.x,n.y,n.z);
      batch.uv.push(uv?uv.getX(i):0,uv?uv.getY(i):0);
    }
    if(geometry.index)for(let i=0;i<geometry.index.count;i++)batch.f.push(start+geometry.index.getX(i));
    else for(let i=0;i<position.count;i++)batch.f.push(start+i);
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
  constructor(THREE,scene,base,loader,onReady) {
    this.THREE=THREE;
    this.scene=scene;
    this.tiles=new Map();
    this.compacted=new Map();
    this.raw=null;
    this.load=loader.loadAsync(new URL('roadkit/roadkit.glb?v=0.5.15-rc1',base).href).then(asset=>{
      this.raw=asset.scene;
      this.raw.updateMatrixWorld(true);
      onReady();
    }).catch(error=>console.warn('Catalogue RoadKit',error));
  }

  model(name,lod) {
    const key=`${name}__lod${lod}`;
    if(!this.compacted.has(key)){
      const node=this.raw?.getObjectByName(key);
      this.compacted.set(key,node?compact(this.THREE,node):[]);
    }
    return this.compacted.get(key);
  }

  add(tile,height,roadAt) {
    if(!this.raw||!tile.roadKit?.props.length)return [];
    if(this.tiles.has(tile))return this.tiles.get(tile).blocks;
    const cells=new Map(), blocks=[], gates=[];
    for(const [x,z,yaw,kind,,length] of tile.roadKit.props){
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
      const ix=Math.floor(x/cellSize),iz=Math.floor(z/cellSize),key=`${ix}:${iz}`;
      if(!cells.has(key))cells.set(key,{x:tile.originX+(ix+.5)*cellSize,z:tile.originZ+(iz+.5)*cellSize,groups:new Map(),level:-1,meshes:[]});
      const cell=cells.get(key);
      if(!cell.groups.has(name))cell.groups.set(name,[]);
      const y=height(x,z)+(kind==='crosswalk'?.092:0);
      const sx=length?length/(kind==='fence'?2.51:3):kind==='crosswalk'?(road.width||6.2)/6.2:1;
      cell.groups.get(name).push([x+tile.originX,y,z+tile.originZ,yaw,sx]);
      const shape=COLLISION[name];
      if(!shape)continue;
      blocks.push([x,y+shape[1]*.5,z,shape[0]*sx,shape[1],shape[2],0,yaw,0]);
    }
    this.tiles.set(tile,{cells,blocks,gates});
    return blocks;
  }

  update(x,z) {
    if(!this.raw)return;
    const {THREE,scene}=this;
    const pose=new THREE.Object3D();
    for(const {cells} of this.tiles.values())for(const cell of cells.values()){
      const range=Math.hypot(x-cell.x,z-cell.z);
      const level=range<490?0:range<1050?1:range<2050?2:-1;
      if(cell.level===level)continue;
      for(const mesh of cell.meshes){mesh.removeFromParent();mesh.dispose();}
      cell.level=level;cell.meshes=[];
      if(level<0)continue;
      for(const [model,placements] of cell.groups){
        for(const {geometry,material} of this.model(model,level)){
          const batch=new THREE.InstancedMesh(geometry,material,placements.length);
          batch.name=`RoadKit ${model} · LOD ${level}`;
          for(const [i,[px,py,pz,yaw,sx]] of placements.entries()){
            pose.position.set(px,py,pz);pose.rotation.y=yaw;pose.scale.set(sx,1,1);pose.updateMatrix();batch.setMatrixAt(i,pose.matrix);
          }
          batch.computeBoundingSphere();scene.add(batch);cell.meshes.push(batch);
        }
      }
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

  remove(tile) {
    const entry=this.tiles.get(tile);
    if(!entry)return;
    for(const {meshes} of entry.cells.values())for(const mesh of meshes){mesh.removeFromParent();mesh.dispose();}
    for(const gate of entry.gates)gate.view?.removeFromParent();
    this.tiles.delete(tile);
  }
}
