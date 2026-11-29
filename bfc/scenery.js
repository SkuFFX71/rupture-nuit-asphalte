import { buildingMesh } from './building-mesh.js?v=0.5.19-landmarks';
import { TRUNK_RADIUS, TRUNK_HEIGHT, TRUNK_CENTER, TRUNK_TOP_RADIUS, TRUNK_SIDES } from './forest.js?v=0.5.10';
import { deckCollider } from './bridge-decks.js?v=0.5.15-bridge';

const BIN = 32;
const PHYSICS_CELL = 24;
const PHYSICS_RADIUS = 36;
const WALK_RADIUS = .28;

export function indexRoadside(blocks, x0, z0) {
  const index=new Map();
  for(const [x,y,z,w,h,d,,yaw,pitch] of blocks){
    const block={x:x+x0,y,z:z+z0,w,h,d,yaw,pitch,extent:Math.hypot(w,h,d)*.5};
    const key=`${Math.floor(block.x/BIN)}_${Math.floor(block.z/BIN)}`;
    if(!index.has(key))index.set(key,[]);
    index.get(key).push(block);
  }
  return index;
}

export function queryRoadside(index,x,z,radius,result) {
  const margin=radius+8;
  for(let j=Math.floor((z-margin)/BIN);j<=Math.floor((z+margin)/BIN);j++){
    for(let i=Math.floor((x-margin)/BIN);i<=Math.floor((x+margin)/BIN);i++){
      for(const block of index.get(`${i}_${j}`)||[]){
        if(Math.abs(x-block.x)<=radius+block.extent&&Math.abs(z-block.z)<=radius+block.extent)result.push(block);
      }
    }
  }
}

function boxBlocksWalker(box,x,z,feet,radius=WALK_RADIUS) {
  const dx=x-box.x,dz=z-box.z,s=Math.sin(box.yaw||0),c=Math.cos(box.yaw||0);
  const across=Math.abs(c*dx-s*dz),along=s*dx+c*dz;
  if(across>box.w*.5+radius)return false;
  const tilt=box.pitch||0,cos=Math.cos(tilt),sin=Math.sin(tilt);
  const alongMax=(box.d*cos+box.h*Math.abs(sin))*.5;
  if(Math.abs(along)>alongMax+radius)return false;
  const vertical=(box.h*cos+box.d*Math.abs(sin))*.5;
  return feet+1.78>box.y-vertical&&feet+.08<box.y+vertical;
}

function footprintBlocksWalker(building,x,z,radius=WALK_RADIUS) {
  const lx=x-building.x,lz=z-building.z,{polygon,rings}=building;
  let inside=false;
  for(let r=0;r<rings.length;r++){
    const first=rings[r],end=rings[r+1]??polygon.length/2;
    for(let i=first,j=end-1;i<end;j=i++){
      const a=polygon[i*2],b=polygon[i*2+1],c=polygon[j*2],d=polygon[j*2+1];
      if((b>lz)!==(d>lz)&&lx<(lz-b)*(c-a)/(d-b)+a)inside=!inside;
      const dx=c-a,dz=d-b,len=dx*dx+dz*dz;
      const t=len?Math.max(0,Math.min(1,((lx-a)*dx+(lz-b)*dz)/len)):0;
      if((lx-a-t*dx)**2+(lz-b-t*dz)**2<radius**2)return true;
    }
  }
  return inside;
}

function boxCollider(rapier,b,x0,z0) {
  const sy=Math.sin(b.yaw/2),cy=Math.cos(b.yaw/2),sx=Math.sin(b.pitch/2),cx=Math.cos(b.pitch/2);
  return rapier.ColliderDesc.cuboid(b.w*.5,b.h*.5,b.d*.5).setRotation({x:cy*sx,y:sy*cx,z:-sy*sx,w:cy*cx})
    .setTranslation(b.x-x0,b.y,b.z-z0);
}

function trunkCollider(rapier,tree,x0,z0) {
  const vertices=new Float32Array(TRUNK_SIDES*2*3),radius=tree.height*TRUNK_RADIUS,half=tree.height*TRUNK_HEIGHT*.5;
  for(let i=0;i<TRUNK_SIDES;i++){
    const angle=i*2*Math.PI/TRUNK_SIDES+tree.rotation;
    const x=Math.sin(angle)*radius,z=Math.cos(angle)*radius;
    vertices.set([x,-half,z,x*TRUNK_TOP_RADIUS,half,z*TRUNK_TOP_RADIUS],i*6);
  }
  return rapier.ColliderDesc.convexHull(vertices).setTranslation(tree.x-x0,tree.y+tree.height*TRUNK_CENTER,tree.z-z0);
}

function facadeCollider(rapier,building,x0,z0) {
  const {positions,indices}=buildingMesh([building],building.x,building.z);
  return rapier.ColliderDesc.trimesh(positions,indices,rapier.TriMeshFlags.FIX_INTERNAL_EDGES)
    .setTranslation(building.x-x0,0,building.z-z0);
}

export class RegionScenery {
  constructor(region) {
    this.region=region;
    this.vehicles=new WeakMap();
  }

  syncVehicle(vehicle,x0,z0) {
    const region=this.region,forest=region.forestView,at=vehicle.body.translation();
    const x=Math.round((at.x+x0)/PHYSICS_CELL)*PHYSICS_CELL,z=Math.round((at.z+z0)/PHYSICS_CELL)*PHYSICS_CELL;
    let state=this.vehicles.get(vehicle);
    if(!state){
      state={colliders:new Map()};
      this.vehicles.set(vehicle,state);
    }
    const revision=region.sceneryRevision,forestRevision=forest?.revision;
    if(state.x===x&&state.z===z&&state.x0===x0&&state.z0===z0&&state.revision===revision&&state.forestRevision===forestRevision)return;
    const next=new Map();
    const bridgeHandles=new Set();
    const sameOrigin=state.x0===x0&&state.z0===z0;
    const layers=[
      [region.nearbyBuildings(x,z,PHYSICS_RADIUS),facadeCollider],
      [region.nearbyRoadside(x,z,PHYSICS_RADIUS),boxCollider],
      [forest?.nearbyTrunks(x,z,PHYSICS_RADIUS)||[],trunkCollider],
      [region.nearbyDecks(x,z,PHYSICS_RADIUS),deckCollider],
    ];
    for(const [items,makeCollider] of layers){
      for(const item of items){
        if(next.has(item))continue;
        const old=sameOrigin&&state.colliders.get(item);
        const collider=old||vehicle.world.createCollider(makeCollider(vehicle.rapier,item,x0,z0)
          .setFriction(vehicle.config.chassis.bodyFriction));
        next.set(item,collider);
        if(makeCollider===deckCollider)bridgeHandles.add(collider.handle);
      }
    }
    for(const [item,collider] of state.colliders){
      if(next.get(item)!==collider)vehicle.world.removeCollider(collider,false);
    }
    vehicle.bridgeHandles=bridgeHandles;
    Object.assign(state,{x,z,x0,z0,revision,forestRevision,colliders:next});
  }

  walkingClear(x,z,y=this.region.height(x,z)) {
    const region=this.region;
    if(!region.hasTile(x,z))return false;
    return !region.nearbyBuildings(x,z,WALK_RADIUS).some(b=>y+.08<b.y+b.h&&y+1.78>b.y&&footprintBlocksWalker(b,x,z))
      && !region.nearbyRoadside(x,z,WALK_RADIUS).some(b=>boxBlocksWalker(b,x,z,y))
      && !region.forestView?.nearbyTrunks(x,z,WALK_RADIUS).some(tree=>Math.hypot(tree.x-x,tree.z-z)<tree.height*TRUNK_RADIUS+WALK_RADIUS);
  }

  roomClear(furniture,x,z) {
    return !furniture.some(piece=>boxBlocksWalker(piece,x,z,0));
  }
}
