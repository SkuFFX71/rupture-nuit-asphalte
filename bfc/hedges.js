import {foliageGeometry,foliageMaterial,visualQuality} from './world-nature.js?v=1.3';
const RANGE=400, LIMIT=2200;

export function unpackHedges(raw, scale, height) {
  const result=[];
  if(!raw||raw.byteLength%10)return result;
  const view=new DataView(raw);
  for(let i=0;i<view.byteLength;i+=10){
    const ax=view.getUint16(i,true)/scale,az=view.getUint16(i+2,true)/scale;
    const bx=view.getUint16(i+4,true)/scale,bz=view.getUint16(i+6,true)/scale;
    const dx=bx-ax,dz=bz-az,length=Math.hypot(dx,dz);
    if(length<.5)continue;
    const width=view.getUint8(i+8)*.1,hedgeHeight=view.getUint8(i+9)*.1;
    const x=(ax+bx)*.5,z=(az+bz)*.5,y=height(x,z);
    const left=height(ax,az),right=height(bx,bz);
    result.push([x,y+hedgeHeight*.48,z,width*.79,hedgeHeight*.89,length,0,Math.atan2(dx,dz),-Math.atan2(right-left,length)]);
  }
  return result;
}

function bush(THREE){
  const positions=[],indices=[];
  const profile=[[-.57,.61],[-.18,.92],[.24,1],[.52,.67],[.60,.39]];
  const count=8;
  for(const [y,span] of profile){
    for(let p=0;p<count;p++){
      const t=p/count*Math.PI*2;
      const vary=1+.05*Math.cos(p*8.14+y*5);
      positions.push(Math.cos(t)*span*.62*vary,y,Math.sin(t)*span*.53*vary);
    }
  }
  for(let row=1;row<profile.length;row++){
    for(let p=0;p<count;p++){
      const a=(row-1)*count+p,b=(row-1)*count+(p+1)%count;
      indices.push(a,a+count,b,b,a+count,b+count);
    }
  }
  const top=positions.length/3;
  positions.push(0,.61,0);
  for(let p=0;p<count;p++)indices.push(top,top-count+(p+1)%count,top-count+p);
  const geometry=new THREE.BufferGeometry();
  geometry.setAttribute('position',new THREE.Float32BufferAttribute(positions,3));
  geometry.setIndex(indices);
  geometry.computeVertexNormals();
  return geometry;
}

export class RegionHedges {
  constructor(THREE,scene,region){
    this.region=region;
    this.pose=new THREE.Object3D();
    this.color=new THREE.Color();
    this.plants=new THREE.InstancedMesh(foliageGeometry(THREE,{cards:visualQuality()==='mobile'?14:24,seed:37,shape:'hedge'}),foliageMaterial(THREE),LIMIT);
    this.plants.name='Haies cartographiées';
    this.plants.count=0;
    this.plants.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
    scene.add(this.plants);
  }

  update(x,z){
    const i=Math.floor(x/36),j=Math.floor(z/36),revision=this.region.hedgeRevision;
    if(this.i===i&&this.j===j&&this.revision===revision)return;
    this.i=i;this.j=j;this.revision=revision;
    const distance=b=>(b.x-x)**2+(b.z-z)**2;
    const budget=this.region.quality?.budget,range=budget?.hedges??RANGE;
    const items=this.region.nearbyHedges(x,z,range).filter(b=>distance(b)<=range**2)
      .sort((a,b)=>distance(a)-distance(b));
    const {plants,pose,color}=this;
    plants.count=Math.min(items.length,budget?.hedgeLimit??LIMIT);
    for(let k=0;k<plants.count;k++){
      const b=items[k];
      pose.position.set(b.x,b.y,b.z);
      pose.rotation.set(b.pitch,b.yaw,0,'YXZ');
      pose.scale.set(b.w,b.h,b.d);
      pose.updateMatrix();
      plants.setMatrixAt(k,pose.matrix);
      const amount=.86+.17*Math.sin(b.x*12.71+b.z*19.42)**2;
      plants.setColorAt(k,color.setHex(0xe4edca).multiplyScalar(amount));
    }
    if(plants.count){
      plants.instanceMatrix.needsUpdate=true;
      plants.instanceColor.needsUpdate=true;
      plants.computeBoundingSphere();
    }
  }
}
