import {foliageGeometry,foliageMaterial,visualQuality} from './world-nature.js?v=1.3';
const PATCH_METRES = 192;
const TREE_SPACING = 18;
const MAX_TREES = 7800;
const FOOTPRINT_BIN = 64;
export const TRUNK_RADIUS = .027;
export const TRUNK_HEIGHT = .75;
export const TRUNK_CENTER = .37;
export const TRUNK_TOP_RADIUS = .48;
export const TRUNK_SIDES = 6;

export function forestGroundMaterial(THREE, base, mask, side, size) {
  const texture = new THREE.DataTexture(mask, side, side, THREE.RedFormat);
  texture.minFilter = texture.magFilter = THREE.NearestFilter;
  texture.needsUpdate = true;
  const material = base.clone();
  material.userData.forestTexture = texture;
  material.onBeforeCompile = shader => {
    shader.uniforms.forestTexture = {value:texture};
    shader.uniforms.forestTileSize = {value:size};
    shader.vertexShader = 'varying vec2 forestUv; uniform float forestTileSize;\n' + shader.vertexShader;
    shader.vertexShader = shader.vertexShader.replace('#include <begin_vertex>', '#include <begin_vertex>\nforestUv=position.xz/forestTileSize;');
    shader.fragmentShader = 'varying vec2 forestUv; uniform sampler2D forestTexture;\n' + shader.fragmentShader;
    shader.fragmentShader = shader.fragmentShader.replace('#include <color_fragment>', `#include <color_fragment>
      float woodland = texture2D(forestTexture, clamp(forestUv,0.0,1.0)).r;
      if(woodland > .0019)diffuseColor.rgb*=vec3(.49,.70,.57);
    `);
  };
  return material;
}

function stableRandom(x, z, salt) {
  let value = Math.imul(x + salt, 0x9e3779b1) ^ Math.imul(z - salt, 0x85ebca77);
  value = Math.imul(value ^ (value >>> 16), 0x7feb352d);
  value = Math.imul(value ^ (value >>> 15), 0x846ca68b);
  return ((value ^ (value >>> 16)) >>> 0) / 4294967296;
}

function instanceBatch(THREE, scene, geometry, name, capacity=MAX_TREES) {
  const material=geometry.userData.worldFoliage?foliageMaterial(THREE):new THREE.MeshStandardMaterial({roughness:.91,vertexColors:geometry.hasAttribute('color')});
  const mesh = new THREE.InstancedMesh(geometry, material, capacity);
  mesh.name = name;
  mesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
  mesh.count = 0;
  mesh.frustumCulled = false;
  scene.add(mesh);
  return mesh;
}

function crownGeometry(THREE, conifer, distant) {
  if(distant)return conifer?new THREE.ConeGeometry(1,2,5):new THREE.IcosahedronGeometry(1,0);
  const layers=conifer?[
    [0,-.33,0,1,.52,1], [.04,.08,-.05,.83,.51,.85], [-.04,.51,.02,.59,.49,.58],
  ]:[
    [-.32,-.14,-.10,.72,.67,.68], [.34,-.12,.13,.69,.76,.77],
    [-.03,.31,.02,.73,.69,.70], [.05,-.06,-.39,.68,.65,.54],
  ];
  const positions=[],normals=[],colors=[];
  for(const [i,[x,y,z,sx,sy,sz]] of layers.entries()){
    let geometry=conifer?new THREE.ConeGeometry(1,2,12,2):new THREE.IcosahedronGeometry(1,1);
    if(geometry.index)geometry=geometry.toNonIndexed();
    geometry.rotateY(i*1.18);
    geometry.scale(sx,sy,sz);
    geometry.translate(x,y,z);
    const p=geometry.getAttribute('position'),n=geometry.getAttribute('normal');
    for(let j=0;j<p.count;j++){
      const px=p.getX(j),py=p.getY(j),pz=p.getZ(j);
      const light=.78+.16*(py+1)+.07*Math.sin(px*11+pz*9+i);
      positions.push(px,py,pz);
      normals.push(n.getX(j),n.getY(j),n.getZ(j));
      colors.push(light,light,light);
    }
  }
  const geometry=new THREE.BufferGeometry();
  geometry.setAttribute('position',new THREE.Float32BufferAttribute(positions,3));
  geometry.setAttribute('normal',new THREE.Float32BufferAttribute(normals,3));
  geometry.setAttribute('color',new THREE.Float32BufferAttribute(colors,3));
  return geometry;
}

const GARDEN_TREES = {
  apple: [0x526c35,.44,.29,.40,6,.58,'Pommiers'],
  broadleaf: [0x475b31,.37,.38,.34,8,.65,'Feuillus étalés'],
  upright: [0x617247,.26,.44,.25,8,.62,'Feuillus élancés'],
  conifer: [0x344e39,.30,.46,.30,6,.55,'Conifères de jardin'],
};

function gardenCrownGeometry(THREE, kind, clusters) {
  const positions=[], normals=[], colors=[];
  const conifer=kind==='conifer';
  for(let index=0;index<clusters;index++){
    const angle=index*2.39996;
    const height=-.58+1.18*index/(clusters-1);
    const spread=conifer?(.78-.60*index/(clusters-1)):.48+.12*Math.cos(height*2.5);
    const geometry=conifer?new THREE.ConeGeometry(1,1.02,13).toNonIndexed():new THREE.IcosahedronGeometry(1,3);
    const points=geometry.getAttribute('position');
    const outward=[];
    for(let i=0;i<points.count;i++){
      const x=points.getX(i),y=points.getY(i),z=points.getZ(i);
      const noise=Math.sin(13*x+7*y+19*z+index)*Math.cos(19*x-y*24+7*z);
      const clump=1+noise*(conifer?.10:.19);
      const scale=conifer?(.95-.70*index/clusters):(.53+.11*Math.cos(index*1.8));
      if(!conifer)outward.push(x/scale,y/.57,z/scale);
      points.setXYZ(i,x*scale*clump+Math.cos(angle)*spread*(conifer?.08:1),
        y*(conifer?.88:.57)*clump+height,z*scale*clump+Math.sin(angle)*spread*(conifer?.12:1));
      const tint=.76+.16*y+.14*noise+.045*Math.sin(index*8.12);
      colors.push(tint,tint,tint);
    }
    geometry.computeVertexNormals();
    const surface=geometry.getAttribute('normal');
    for(let i=0;i<outward.length;i+=3){
      const vertex=i/3,x=outward[i],y=outward[i+1],z=outward[i+2];
      const scale=1.8/Math.hypot(x,y,z);
      surface.setXYZ(vertex,surface.getX(vertex)+x*scale,surface.getY(vertex)+y*scale,surface.getZ(vertex)+z*scale);
    }
    if(!conifer)geometry.normalizeNormals();
    for(const value of points.array)positions.push(value);
    for(const value of surface.array)normals.push(value);
    geometry.dispose();
  }
  const geometry=new THREE.BufferGeometry();
  geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions,3));
  geometry.setAttribute('normal', new THREE.Float32BufferAttribute(normals,3));
  geometry.setAttribute('color', new THREE.Float32BufferAttribute(colors,3));
  return geometry;
}

export class RegionForest {
  constructor(THREE, scene, region) {
    this.region = region;
    this.revision = 0;
    this.cells = new Map();
    this.gardenCells = new Map();
    this.gardenLeaves = new Map();
    this.footprints = new WeakMap();
    this.pose = new THREE.Object3D();
    this.color = new THREE.Color();
    this.trunks = instanceBatch(THREE, scene, new THREE.CylinderGeometry(TRUNK_TOP_RADIUS,1,1,TRUNK_SIDES), 'Troncs des forêts');
    this.leaves = [
      instanceBatch(THREE, scene, foliageGeometry(THREE,{cards:visualQuality()==='mobile'?40:72,seed:12}), 'Feuillus des forêts'),
      instanceBatch(THREE, scene, crownGeometry(THREE,true,false), 'Conifères des forêts'),
      instanceBatch(THREE, scene, crownGeometry(THREE,false,true), 'Feuillus lointains'),
      instanceBatch(THREE, scene, crownGeometry(THREE,true,true), 'Conifères lointains'),
    ];
    for(const [tileId,ground] of Object.entries(region.config.localGround||{})){
      const [tileX,tileZ]=tileId.split('_').map(Number);
      for(const [localX,localZ,height,kind] of ground.garden?.trees||[]){
        if(!GARDEN_TREES[kind])continue;
        const x=tileX*region.size+localX,z=tileZ*region.size+localZ;
        const key=`${Math.floor(x/PATCH_METRES)}_${Math.floor(z/PATCH_METRES)}`;
        if(!this.gardenCells.has(key))this.gardenCells.set(key,[]);
        this.gardenCells.get(key).push({x,z,height,kind,tone:stableRandom(x*10,z*10,37),
          rotation:stableRandom(x*10,z*10,11)*Math.PI*2,conifer:kind==='conifer'});
      }
    }
  }

  tile(x,z) {
    const size=this.region.size;
    return this.region.tiles.get(`${Math.floor(x/size)}_${Math.floor(z/size)}`);
  }

  kind(x,z) {
    const tile=this.tile(x,z);
    if(!tile?.forest)return 0;
    const {side,cell}=this.region.forestConfig;
    return tile.forest[Math.floor((z-tile.originZ)/cell)*side+Math.floor((x-tile.originX)/cell)];
  }

  buildingNear(x,z) {
    const tiles = new Set([this.tile(x-6,z-6),this.tile(x+6,z-6),this.tile(x-6,z+6),this.tile(x+6,z+6)]);
    const key=`${Math.floor(x/FOOTPRINT_BIN)}_${Math.floor(z/FOOTPRINT_BIN)}`;
    for(const tile of tiles){
      if(!tile?.buildings.length)continue;
      let index=this.footprints.get(tile);
      if(!index){
        index=new Map();
        for(const building of tile.buildings){
          const dx=building.w*.5+2,dz=building.d*.5+2;
          for(let j=Math.floor((building.z-dz)/FOOTPRINT_BIN);j<=Math.floor((building.z+dz)/FOOTPRINT_BIN);j++){
            for(let i=Math.floor((building.x-dx)/FOOTPRINT_BIN);i<=Math.floor((building.x+dx)/FOOTPRINT_BIN);i++){
              const id=`${i}_${j}`;
              if(!index.has(id))index.set(id,[]);
              index.get(id).push(building);
            }
          }
        }
        this.footprints.set(tile,index);
      }
      if(index.get(key)?.some(b=>Math.abs(b.x-x)<b.w*.5+2&&Math.abs(b.z-z)<b.d*.5+2))return true;
    }
    return false;
  }

  sample(x,z) {
    const garden=(this.gardenCells.get(`${x}_${z}`)||[]).filter(tree=>this.tile(tree.x,tree.z));
    const trees=garden.map(tree=>({...tree,y:this.region.height(tree.x,tree.z)-.09}));
    const left=x*PATCH_METRES, bottom=z*PATCH_METRES;
    const right=left+PATCH_METRES,top=bottom+PATCH_METRES;
    for(let j=Math.floor(bottom/TREE_SPACING);j<=Math.floor(top/TREE_SPACING);j++){
      for(let i=Math.floor(left/TREE_SPACING);i<=Math.floor(right/TREE_SPACING);i++){
        const px=(i+.1+.8*stableRandom(i,j,13))*TREE_SPACING;
        const pz=(j+.1+.8*stableRandom(i,j,39))*TREE_SPACING;
        if(px<left||px>=right||pz<bottom||pz>=top)continue;
        if(garden.some(tree=>Math.hypot(tree.x-px,tree.z-pz)<5))continue;
        const kind=this.kind(px,pz);
        if(!kind||this.region.nearest(px,pz,17).gap<2.7||this.buildingNear(px,pz))continue;
        const conifer=kind===3||(kind===1&&stableRandom(i,j,46)<.29);
        const height=8+10*stableRandom(i,j,24);
        trees.push({x:px,z:pz,y:this.region.height(px,pz)-.09,height,
          rotation:stableRandom(i,j,75)*Math.PI*2,tone:stableRandom(i,j,97),conifer});
      }
    }
    return trees;
  }

  update(x,z) {
    const ix=Math.floor(x/PATCH_METRES), iz=Math.floor(z/PATCH_METRES);
    const wanted=[];
    for(let dz=-4;dz<=4;dz++){
      for(let dx=-4;dx<=4;dx++){
        const distance=dx*dx+dz*dz;
        if(distance<=18)wanted.push([distance,ix+dx,iz+dz]);
      }
    }
    wanted.sort((a,b)=>a[0]-b[0]);
    const keys=new Set(wanted.map(([,a,b])=>`${a}_${b}`));
    const centreChanged=ix!==this.centreX||iz!==this.centreZ;
    this.centreX=ix;
    this.centreZ=iz;
    let changed=false, budget=4;
    for(const key of this.cells.keys()){
      if(!keys.has(key)){this.cells.delete(key);changed=true;}
    }
    for(const [,a,b] of wanted){
      const key=`${a}_${b}`, bx=a*PATCH_METRES,bz=b*PATCH_METRES;
      const ex=bx+PATCH_METRES+17,ez=bz+PATCH_METRES+17;
      const sources=[this.tile(bx-17,bz-17),this.tile(ex,bz-17),this.tile(bx-17,ez),this.tile(ex,ez)];
      const old=this.cells.get(key);
      if(old?.sources.every((tile,i)=>tile===sources[i]))continue;
      const hasTrees=sources.some(tile=>tile?.forest)||(this.gardenCells.has(key)&&sources.some(Boolean));
      if(hasTrees&&!budget)continue;
      if(hasTrees)budget--;
      const trees=hasTrees?this.sample(a,b):[];
      this.cells.set(key,{x:a,z:b,sources,trees});
      if(trees.length||old?.trees.length)changed=true;
    }
    if(changed||(centreChanged&&this.trunks.count))this.draw(ix,iz);
    if(changed)this.revision++;
  }

  nearbyTrunks(x,z,radius) {
    const result=[],margin=radius+.5;
    for(let j=Math.floor((z-margin)/PATCH_METRES);j<=Math.floor((z+margin)/PATCH_METRES);j++){
      for(let i=Math.floor((x-margin)/PATCH_METRES);i<=Math.floor((x+margin)/PATCH_METRES);i++){
        for(const tree of this.cells.get(`${i}_${j}`)?.trees||[]){
          if(Math.abs(tree.x-x)<=margin&&Math.abs(tree.z-z)<=margin)result.push(tree);
        }
      }
    }
    return result;
  }

  draw(ix,iz) {
    const {pose,color,trunks,leaves}=this;
    let count=0;
    const leafCount=[0,0,0,0];
    const gardenCount={};
    for(const {x:cellX,z:cellZ,trees} of this.cells.values()){
      const distant=(cellX-ix)**2+(cellZ-iz)**2>4;
      for(const tree of trees){
        if(count>=MAX_TREES)break;
        const {x,y,z,height,rotation,tone,conifer}=tree;
        pose.rotation.set(0,rotation,0);
        pose.position.set(x,y+height*TRUNK_CENTER,z);
        pose.scale.set(height*TRUNK_RADIUS,height*TRUNK_HEIGHT,height*TRUNK_RADIUS);
        pose.updateMatrix();
        trunks.setMatrixAt(count,pose.matrix);
        trunks.setColorAt(count++,color.setHex(0x675035).multiplyScalar(.68+tone*.34));
        const style=GARDEN_TREES[tree.kind];
        if(style){
          const [tint,sx,sy,sz,clusters,centre,name]=style;
          if(!distant&&!this.gardenLeaves.has(tree.kind)){
            const capacity=[...this.gardenCells.values()].flat().filter(treeAt=>treeAt.kind===tree.kind).length;
            const T=this.region.THREE;const geometry=conifer?gardenCrownGeometry(T,tree.kind,clusters):foliageGeometry(T,{cards:visualQuality()==='mobile'?48:88,seed:clusters*17});
            const mesh=instanceBatch(T,this.region.scene,geometry,name,capacity);
            mesh.frustumCulled=true;
            this.gardenLeaves.set(tree.kind,mesh);
          }
          const index=2+Number(conifer),leaf=distant?leaves[index]:this.gardenLeaves.get(tree.kind);
          pose.position.y=y+height*centre;
          pose.scale.set(height*sx,height*sy,height*sz);
          pose.updateMatrix();
          const instance=distant?leafCount[index]++:(gardenCount[tree.kind]||0);
          if(!distant)gardenCount[tree.kind]=instance+1;
          leaf.setMatrixAt(instance,pose.matrix);
          leaf.setColorAt(instance,color.setHex(leaf.geometry.userData.worldFoliage?0xe5edc9:tint).multiplyScalar(.82+tone*.21));
          continue;
        }
        const index=(distant?2:0)+Number(conifer),leaf=leaves[index];
        pose.position.y=y+height*(conifer?.59:.65);
        pose.scale.set(height*(conifer?.225:.39),height*(conifer?.42:.35),height*(conifer?.23:.36));
        pose.updateMatrix();
        const instance=leafCount[index]++;
        leaf.setMatrixAt(instance,pose.matrix);
        leaf.setColorAt(instance,color.setHex(leaf.geometry.userData.worldFoliage?0xe0ecc6:conifer?0x315633:0x587539).multiplyScalar(.76+tone*.24));
      }
    }
    trunks.count=count;
    leaves.forEach((leaf,index)=>{leaf.count=leafCount[index];});
    for(const [kind,mesh] of this.gardenLeaves){
      mesh.count=gardenCount[kind]||0;
      if(mesh.count)mesh.computeBoundingSphere();
    }
    for(const mesh of [trunks,...leaves,...this.gardenLeaves.values()]){
      mesh.instanceMatrix.needsUpdate=true;
      if(mesh.instanceColor)mesh.instanceColor.needsUpdate=true;
    }
  }
}
