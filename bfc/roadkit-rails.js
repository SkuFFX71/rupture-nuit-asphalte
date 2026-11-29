const STEEL=[[-.038,.49],[.025,.505],[.085,.555],[.075,.592],[.006,.629],[-.017,.653],
  [.006,.677],[.075,.716],[.085,.754],[.025,.800],[-.038,.815]];
const CONCRETE=[[-.25,0],[.30,0],[.30,.074],[.202,.27],[.103,.78],[.066,.826],[-.111,.826],[-.146,.801],[-.206,.049]];
const MEDIAN=[[-.325,0],[.325,0],[.325,.065],[.214,.28],[.11,.82],[-.11,.82],[-.214,.28],[-.325,.065]];

function shell(points) { return [...points,...[...points].reverse().map(([x,y])=>[x-.006,y])]; }
const VERTICES=[shell(STEEL),CONCRETE,MEDIAN];
const FAR=[shell(STEEL.filter((_,i)=>i%2===0)),CONCRETE,MEDIAN];

function mesh(THREE, profile, positions, indices, uv, name, color, metallic, roughness) {
  const geometry=new THREE.BufferGeometry();
  geometry.setAttribute('position',new THREE.Float32BufferAttribute(positions,3));
  geometry.setAttribute('uv',new THREE.Float32BufferAttribute(uv,2));
  geometry.setIndex(indices);
  geometry.computeVertexNormals();
  const material=new THREE.MeshStandardMaterial({color,metalness:metallic,roughness,side:THREE.DoubleSide});
  material.userData.localRoadside=true;
  material.onBeforeCompile=shader=>{
    shader.vertexShader='varying vec2 railUv;\n'+shader.vertexShader;
    shader.vertexShader=shader.vertexShader.replace('#include <uv_vertex>','#include <uv_vertex>\nrailUv=uv;');
    shader.fragmentShader='varying vec2 railUv;\n'+shader.fragmentShader;
    shader.fragmentShader=shader.fragmentShader.replace('#include <color_fragment>',`#include <color_fragment>
      float scale=sin(railUv.x*67.37+sin(railUv.y*31.8)*2.0)*sin(railUv.y*119.0-railUv.x*17.3);
      diffuseColor.rgb*=.958+scale*.041;
    `);
    if(profile===0)shader.fragmentShader=shader.fragmentShader.replace('#include <roughnessmap_fragment>',`#include <roughnessmap_fragment>
      roughnessFactor+=.06*sin(railUv.x*81.31)*sin(railUv.y*79.35);
    `);
  };
  material.customProgramCacheKey=()=>`roadkitRail${profile}`;
  const result=new THREE.Mesh(geometry,material);
  result.name=name;
  return result;
}

const key=(x,z,kind)=>`${Math.round(x*20)}:${Math.round(z*20)}:${kind}`;

export function sweeps(THREE, records, height, lod, roadAt) {
  const vertices=[[],[],[]],indices=[[],[],[]],uv=[[],[],[]];
  const blocks=[],posts=[],bolts=[],junctions=new Map(),supports=new Set();
  const segments=[];
  for(const [ax,az,bx,bz,kind,ay,by] of records){
    const length=Math.hypot(bx-ax,bz-az);
    if(length<.25||!VERTICES[kind])continue;
    const vx=(bx-ax)/length,vz=(bz-az)/length;
    const road=roadAt?.((ax+bx)*.5,(az+bz)*.5);
    const face=road?.point && (road.point.x-(ax+bx)*.5)*vz-(road.point.z-(az+bz)*.5)*vx<0 ? -1 : 1;
    const n=[vz*face,-vx*face];
    for(const [x,z] of [[ax,az],[bx,bz]]){
      const k=key(x,z,kind);
      if(!junctions.has(k))junctions.set(k,[]);
      junctions.get(k).push(n);
    }
    segments.push({ax,az,bx,bz,kind,length,n,ay,by});
  }
  function miter(x,z,kind,n){
    const others=junctions.get(key(x,z,kind));
    let mx=n[0],mz=n[1];
    for(const v of others)if(v[0]*n[0]+v[1]*n[1]>0.45){mx+=v[0];mz+=v[1];}
    const mag=Math.hypot(mx,mz),m=[mx/mag,mz/mag];
    const scale=1/Math.max(.7,m[0]*n[0]+m[1]*n[1]);
    return [m[0]*scale,m[1]*scale];
  }
  for(const {ax,az,bx,bz,kind,length,n,ay,by} of segments){
    const profile=(lod===1?VERTICES:FAR)[kind], size=profile.length;
    const dx=bx-ax,dz=bz-az,yaw=Math.atan2(dx,dz),steps=Math.ceil(length/(kind===0?3:4));
    const left=miter(ax,az,kind,n),right=miter(bx,bz,kind,n);
    const v=vertices[kind],f=indices[kind],t=uv[kind],start=v.length/3;
    let previous;
    for(let i=0;i<=steps;i++){
      const u=i/steps,x=ax+u*dx,z=az+u*dz;
      const y=ay===undefined?height(x,z):ay+(by-ay)*u;
      const m=i===0?left:i===steps?right:n;
      for(const [offset,elev] of profile){
        v.push(x+offset*m[0],y+elev,z+offset*m[1]);t.push(u*length,elev);
      }
      if(i>0){
        const row=start+i*size;
        for(let k=0;k<size;k++){
          const a=row-size+k,b=row-size+(k+1)%size,c=row+k,d=row+(k+1)%size;
          f.push(a,b,c,b,d,c);
        }
        const [px,py,pz]=previous,pitch=-Math.atan2(y-py,length/steps);
        const run=Math.hypot(length/steps,y-py)+.075;
        if(kind===0){
          blocks.push([(x+px)/2+.021*n[0],(y+py)/2+.652,(z+pz)/2+.021*n[1],.145,.335,run,0,yaw,pitch]);
        }else if(kind===1){
          blocks.push([(x+px)/2+.018*n[0],(y+py)/2+.14,(z+pz)/2+.018*n[1],.54,.28,run,0,yaw,pitch]);
          blocks.push([(x+px)/2-.012*n[0],(y+py)/2+.548,(z+pz)/2-.012*n[1],.31,.56,run,0,yaw,pitch]);
        }else{
          blocks.push([(x+px)/2,(y+py)/2+.135,(z+pz)/2,.62,.27,run,0,yaw,pitch]);
          blocks.push([(x+px)/2,(y+py)/2+.545,(z+pz)/2,.39,.55,run,0,yaw,pitch]);
        }
      }
      if(kind===0&&(!i||i===steps||lod===1)){
        const k=key(x,z,kind);
        if(!supports.has(k)){
          supports.add(k);
          const post=[x-.122*n[0],y+.356,z-.122*n[1],.119,.745,.118,0x88989d,yaw,0];
          posts.push(post);blocks.push(post);
          if(lod===1){
            posts.push([x-.067*n[0],y+.649,z-.067*n[1],.176,.097,.156,0x87969b,yaw,0]);
            for(const h of [.56,.744])bolts.push([x+.087*n[0],y+h,z+.087*n[1],yaw]);
          }
        }
      }
      previous=[x,y,z];
    }
  }
  const meshes=[];
  if(indices[0].length)meshes.push(mesh(THREE,0,vertices[0],indices[0],uv[0],'Glissière profil W',0xacb8bb,.79,.40));
  if(indices[1].length)meshes.push(mesh(THREE,1,vertices[1],indices[1],uv[1],'Séparateur béton profilé',0xa1a098,.02,.83));
  if(indices[2].length)meshes.push(mesh(THREE,2,vertices[2],indices[2],uv[2],'Séparateur central DBA',0xb5b0a5,.02,.89));
  return {meshes,blocks,posts,bolts};
}
