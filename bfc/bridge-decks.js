import { roadWidth } from './mapgen.js?v=0.5.15-bridge';

const THICKNESS=.48;

export function bridgeOffset(values,t) {
  const station=Math.max(0,Math.min(1,t))*(values.length-1);
  const a=Math.min(values.length-2,Math.floor(station));
  return values[a]+(values[a+1]-values[a])*(station-a);
}

export function buildBridgeDecks(roads, height, config, profiles, motorway) {
  if(!profiles.size)return null;
  const positions=[], normals=[], colors=[], uv=[], line=[], indices=[], roadLayout=[], roadDistance=[];
  const frame=[], faceIndices=[], spanList=[], rails=[], pillars=[];
  const sections=[], endpoints=new Map(), at=(x,z)=>`${x}:${z}`;
  for(const [index,offsets] of profiles){
    const i=index*5, meta=roads[i+4];
    const [ax,az,bx,bz]=[...roads.subarray(i,i+4)].map(value=>value/config.scale);
    const length=Math.hypot(bx-ax,bz-az), width=roadWidth(meta);
    if(!length||width<.5)continue;
    const dx=(bx-ax)/length,dz=(bz-az)/length;
    const span={index,ax,az,bx,bz,length,dx,dz,width,offsets,meta};
    sections.push(span);
    for(const key of [at(ax,az),at(bx,bz)]){
      if(!endpoints.has(key))endpoints.set(key,[]);
      endpoints.get(key).push(span);
    }
  }
  function endNormal(span,x,z) {
    const {dx,dz}=span;
    let nx=dz,nz=-dx;
    for(const adjacent of endpoints.get(at(x,z))){
      if(adjacent===span)continue;
      const dot=adjacent.dx*dx+adjacent.dz*dz;
      if(Math.abs(dot)>.83){nx+=adjacent.dz*Math.sign(dot);nz-=adjacent.dx*Math.sign(dot);}
    }
    const scale=Math.hypot(nx,nz), miter=Math.max(.86,(nx*dz-nz*dx)/scale);
    return [nx/(scale*miter),nz/(scale*miter)];
  }
  function structuralQuad(a,b,c,d){
    const start=frame.length/3;
    frame.push(...a,...b,...c,...d);
    faceIndices.push(start,start+1,start+2,start,start+2,start+3);
  }
  for(const span of sections){
    const {index,ax,az,bx,bz,dx,dz,length,width,offsets,meta}=span;
    const last=offsets.length-1, start=positions.length/3;
    const material=motorway?.get(index), usesPaint=(meta&255)<4?1:0;
    const lift=material?(material[7]?.093:.100):.09;
    const first=endNormal(span,ax,az), end=endNormal(span,bx,bz);
    const points=[];
    for(let step=0;step<=last;step++){
      const t=step/last, x=ax+(bx-ax)*t,z=az+(bz-az)*t;
      const [nx,nz]=step===0?first:step===last?end:[dz,-dx];
      const yOffset=offsets[step];
      for(const side of [-1,1]){
        const px=x+nx*side*width*.5, pz=z+nz*side*width*.5;
        const py=height(px,pz)+yOffset;
        points.push(px,py,pz);
        positions.push(px,py+lift,pz);
        normals.push(0,1,0);colors.push(.41,.424,.438);line.push(usesPaint);
        uv.push((side+1)*.5,(length*t+(ax*dx+az*dz)%18)/width);
        roadLayout.push(material?.[1]||0,material?.[4]||0,material?.[5]||0,material?.[3]||1);
        roadDistance.push(material ? material[2]+length*t*material[3] : 0);
      }
      if(step===0)continue;
      const a=start+step*2-2,b=a+1,c=a+2,d=a+3;
      indices.push(a,c,b,b,c,d);
      if(Math.max(offsets[step-1],yOffset)>.13){
        const edge=(i,drop=0)=>[points[i],points[i+1]-drop,points[i+2]];
        const w=(step-1)*6;
        const [l,r,nextL,nextR]=[edge(w),edge(w+3),edge(w+6),edge(w+9)];
        const [bl,br,bnl,bnr]=[edge(w,THICKNESS),edge(w+3,THICKNESS),edge(w+6,THICKNESS),edge(w+9,THICKNESS)];
        structuralQuad(l,bl,bnl,nextL);structuralQuad(r,nextR,bnr,br);
        structuralQuad(bl,br,bnr,bnl);
        if(Math.min(offsets[step-1],yOffset)>.48){
          for(const [p,q] of [[l,nextL],[r,nextR]]){
            const sign=p===l?1:-1;
            rails.push([index,p[0]+dz*.25*sign,p[2]-dx*.25*sign,q[0]+dz*.25*sign,q[2]-dx*.25*sign,2,p[1],q[1]]);
          }
        }
      }
    }
    spanList.push({...span,points:new Float32Array(points)});
  }

  // Only build piers in locations clear of the road on the lower level.
  const spanByIndex=new Map(spanList.map(span=>[span.index,span]));
  const neighbours=new Map();
  const cell=(x,z)=>`${Math.floor(x/32)}:${Math.floor(z/32)}`;
  for(let i=0;i<roads.length;i+=5){
    const meta=roads[i+4];
    if((meta&255)>7||(meta>>>24)&6)continue;
    const [ax,az,bx,bz]=[...roads.subarray(i,i+4)].map(value=>value/config.scale);
    const minX=Math.floor((Math.min(ax,bx)-18)/32),maxX=Math.floor((Math.max(ax,bx)+18)/32);
    const minZ=Math.floor((Math.min(az,bz)-18)/32),maxZ=Math.floor((Math.max(az,bz)+18)/32);
    for(let z=minZ;z<=maxZ;z++)for(let x=minX;x<=maxX;x++){
      const key=`${x}:${z}`;
      if(!neighbours.has(key))neighbours.set(key,[]);
      neighbours.get(key).push([i/5,ax,az,bx,bz,roadWidth(meta)]);
    }
  }
  const exposedRails=rails.filter(([owner,ax,az,bx,bz,,ay,by])=>{
    return [.1,.5,.9].every(t=>{
      const x=ax+(bx-ax)*t,z=az+(bz-az)*t,y=ay+(by-ay)*t;
      return !(neighbours.get(cell(x,z))||[]).some(([index,a,b,c,d,w])=>{
        const span=spanByIndex.get(index);
        if(!span||index===owner)return false;
        const u=c-a,v=d-b,sq=u*u+v*v;
        if(!sq)return false;
        const part=Math.max(0,Math.min(1,((x-a)*u+(z-b)*v)/sq));
        return Math.hypot(x-a-u*part,z-b-v*part)<w*.5+.75&&
          Math.abs(height(x,z)+bridgeOffset(span.offsets,part)-y)<1.1;
      });
    });
  }).map(([owner,...rail])=>rail);
  const supports=new Set();
  for(const span of spanList){
    const {index,ax,az,dx,dz,length,offsets}=span;
    if(length<10||Math.max(...offsets)<3.8)continue;
    for(let metres=8;metres<length-4;metres+=29){
      const t=metres/length, rise=bridgeOffset(offsets,t),x=ax+dx*metres,z=az+dz*metres;
      if(rise<3.8||x<8||z<8||x>config.tileSize-8||z>config.tileSize-8)continue;
      const key=cell(x,z);
      if(supports.has(key))continue;
      const obstruction=(neighbours.get(key)||[]).some(([id,a,b,c,d,w])=>{
        if(id===index)return false;
        const u=c-a,v=d-b,sq=u*u+v*v;
        if(!sq)return false;
        const part=Math.max(0,Math.min(1,((x-a)*u+(z-b)*v)/sq));
        if(Math.hypot(x-a-u*part,z-b-v*part)>w*.5+1.8)return false;
        const raised=spanByIndex.get(id);
        return !raised||bridgeOffset(raised.offsets,part)<3;
      });
      if(obstruction)continue;
      supports.add(key);
      const h=rise-THICKNESS;
      pillars.push([x,height(x,z)+h*.5,z,1.08,h,1.22,0xa8a69d,Math.atan2(dx,dz),0]);
    }
  }
  const asphalt={positions:new Float32Array(positions),normals:new Float32Array(normals),
    colors:new Float32Array(colors),uv:new Float32Array(uv),line:new Float32Array(line),indices:new Uint32Array(indices),
    roadLayout:new Float32Array(roadLayout),roadDistance:new Float32Array(roadDistance)};
  return {asphalt,frame:new Float32Array(frame),faces:new Uint32Array(faceIndices),spans:spanList,rails:exposedRails,pillars};
}

export function deckCollider(rapier, span, x0, z0) {
  const {points}=span, count=points.length/3;
  const vertices=new Float32Array(points.length*2),indices=[];
  vertices.set(points);
  for(let i=0;i<points.length;i+=3){
    vertices.set([points[i],points[i+1]-THICKNESS,points[i+2]],points.length+i);
  }
  for(let i=0;i+3<count;i+=2){
    const a=i,b=i+1,c=i+2,d=i+3;
    indices.push(a,c,b,b,c,d,a+count,b+count,c+count,b+count,d+count,c+count);
  }
  return rapier.ColliderDesc.trimesh(vertices,new Uint32Array(indices),rapier.TriMeshFlags.FIX_INTERNAL_EDGES)
    .setTranslation(span.originX-x0,0,span.originZ-z0);
}
