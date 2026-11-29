import { sweeps } from './roadkit-rails.js?v=0.5.15-bridge';

const PANEL_COLORS = {
  blue: ['#174f90','#fffef5'],
  green: ['#1e643f','#fffef5'],
  white: ['#f5f3e9','#202226'],
  yellow: ['#eed13b','#23252a'],
};
const ARROWS = {straight:'↑',left:'←',right:'→'};

function paintPanel(ctx, x, y, style, arrow, ref, names, exit) {
  if(style==='town_in'||style==='town_out'){
    ctx.fillStyle='#f4f3e8';
    ctx.fillRect(x,y,512,128);
    ctx.strokeStyle=style==='town_in'?'#b3232d':'#242724';
    ctx.lineWidth=style==='town_in'?10:4;
    ctx.strokeRect(x+8,y+8,496,112);
    ctx.fillStyle='#252525';
    ctx.textAlign='center';
    ctx.textBaseline='middle';
    ctx.font='700 47px system-ui';
    ctx.fillText(names[0].toLocaleUpperCase('fr'),x+256,y+64,466);
    if(style==='town_out'){
      ctx.strokeStyle='#bf2632';ctx.lineWidth=9;
      ctx.beginPath();ctx.moveTo(x+22,y+109);ctx.lineTo(x+490,y+19);ctx.stroke();
    }
    return;
  }
  const [background, text] = PANEL_COLORS[style] || PANEL_COLORS.white;
  ctx.fillStyle=background;
  ctx.fillRect(x,y,512,128);
  ctx.strokeStyle=text;
  ctx.lineWidth=4;
  ctx.strokeRect(x+6,y+6,500,116);
  ctx.fillStyle=text;
  ctx.textAlign='center';
  ctx.textBaseline='middle';
  ctx.font='700 56px system-ui';
  if(arrow!=='none')ctx.fillText(ARROWS[arrow] || ARROWS.straight,x+446,y+64);
  ctx.textAlign='left';
  let top=13;
  if(ref||exit){
    ctx.font='700 17px system-ui';
    const id=ref.trim();
    const width=ctx.measureText(id).width+16;
    ctx.fillStyle=id.startsWith('D')?'#ebc13c':id.startsWith('E')?'#23663e':'#ae332f';
    ctx.fillRect(x+20,y+top,width,22);
    ctx.fillStyle=id.startsWith('D')?'#201d12':'#fffef5';
    ctx.fillText(id,x+28,y+top+12);
    if(exit){
      ctx.fillStyle='#1f2225';ctx.fillRect(x+50+width,y+top,70,22);
      ctx.fillStyle='#fffef5';ctx.fillText(`↗ ${exit}`,x+57+width,y+top+11,59);
    }
    top+=24;
  }
  ctx.fillStyle=text;
  const line=(113-top)/names.length;
  ctx.font=`700 ${Math.min(39,line*.85)}px system-ui`;
  for(const [i,name] of names.entries()){
    ctx.fillText(name.toLocaleUpperCase('fr'),x+21,y+top+line*(i+.5),arrow==='none'?470:384);
  }
}

function panelBatch(THREE, panels) {
  const canvas=document.createElement('canvas');
  const columns=4, rows=Math.ceil(panels.length/columns);
  canvas.width=columns*512;canvas.height=rows*128;
  const ctx=canvas.getContext('2d');
  const position=[], uv=[], index=[];
  for(const [i,panel] of panels.entries()){
    const [x,z,bottom,yaw,style,arrow,ref,names,span,height,exit]=panel;
    const col=i%columns,row=Math.floor(i/columns);
    paintPanel(ctx,col*512,row*128,style,arrow,ref,names,exit);
    const dx=Math.cos(yaw),dz=-Math.sin(yaw);
    const left=[x-dx*span/2,z-dz*span/2],right=[x+dx*span/2,z+dz*span/2];
    const offset=position.length/3;
    position.push(left[0],bottom,left[1],right[0],bottom,right[1],left[0],bottom+height,left[1],right[0],bottom+height,right[1]);
    const u0=(col*512+1)/canvas.width,u1=((col+1)*512-1)/canvas.width;
    const v0=1-((row+1)*128-1)/canvas.height,v1=1-(row*128+1)/canvas.height;
    // Keep the sign face readable in the geographic exterior view.
    uv.push(u0,v0,u1,v0,u0,v1,u1,v1);
    index.push(offset,offset+2,offset+1,offset+1,offset+2,offset+3);
  }
  const geometry=new THREE.BufferGeometry();
  geometry.setAttribute('position',new THREE.Float32BufferAttribute(position,3));
  geometry.setAttribute('uv',new THREE.Float32BufferAttribute(uv,2));
  geometry.setIndex(index);
  geometry.computeVertexNormals();
  const map=new THREE.CanvasTexture(canvas);
  map.colorSpace=THREE.SRGBColorSpace;
  map.anisotropy=4;
  const material=new THREE.MeshStandardMaterial({map,roughness:.52,metalness:.02});
  material.onBeforeCompile=shader=>{
    shader.fragmentShader=shader.fragmentShader.replace('#include <emissivemap_fragment>',`#include <emissivemap_fragment>
      #if NUM_SPOT_LIGHTS > 0
        vec3 viewer=normalize(vViewPosition);
        IncidentLight beam;
        float incoming,returnAngle;
        #pragma unroll_loop_start
        for ( int i = 0; i < NUM_SPOT_LIGHTS; i ++ ) {
          getSpotLightInfo(spotLights[i],-vViewPosition,beam);
          incoming=max(dot(normal,beam.direction),0.0);
          returnAngle=max(dot(viewer,beam.direction),0.0);
          totalEmissiveRadiance+=diffuseColor.rgb*beam.color*incoming*pow(returnAngle,48.0)*.38;
        }
        #pragma unroll_loop_end
      #endif
    `);
  };
  material.userData.localRoadside=true;
  const mesh=new THREE.Mesh(geometry,material);
  mesh.name='Panneaux de direction';
  return mesh;
}

export function roadsideMeshes(THREE, data, height, lod=1, roadAt=null, joints=[]) {
  const {meshes,blocks,posts,bolts}=sweeps(THREE,data.rails,height,lod,roadAt);
  const panels=[], stacks=new Map();
  const addBlock=(x,y,z,w,h,d,color,yaw=0,pitch=0,solid=true)=>{
    const item=[x,y,z,w,h,d,color,yaw,pitch];posts.push(item);
    if(solid)blocks.push(item);
  };
  for(const pillar of data.pillars||[])addBlock(...pillar);
  for(const [x,z,yaw,style,arrow,ref,names,source,exit] of data.signs){
    if(!names.length)continue;
    const town=style==='town_in'||style==='town_out';
    const span=town?Math.min(3.2,Math.max(1.9,1+names[0].length*.09)):
      Math.min(3.75,Math.max(2.3,...names.map(name=>1.4+name.length*.08)));
    if(source==='junction'&&roadAt?.(x,z).gap<.65)continue;
    if(source==='traffic'&&roadAt?.(x,z).gap<span*.5+.22)continue;
    const panelHeight=town?.65:.68+.19*names.length+(ref ? .12 : 0);
    const key=`${Math.round(x)}_${Math.round(z)}_${Math.round(yaw*3)}`;
    const base=height(x,z)+1.14;
    const bottom=stacks.get(key)??base;
    stacks.set(key,bottom+panelHeight+.08);
    const mounts=span>=2.9 ? [-span*.28,span*.28] : [0];
    for(const across of mounts){
      const px=x+Math.sin(yaw)*.08+Math.cos(yaw)*across,pz=z+Math.cos(yaw)*.08-Math.sin(yaw)*across;
      const ground=height(px,pz),h=bottom+panelHeight-ground;
      addBlock(px,ground+h*.5,pz,.085,h,.085,0x798589);
      if(lod===1){
        addBlock(px,ground+.06,pz,.26,.12,.24,0x97928d,yaw,0,false);
        addBlock(px,bottom+panelHeight*.35,pz,.17,.12,.09,0x9dabb0,yaw,0,false);
        addBlock(px,bottom+panelHeight*.68,pz,.17,.12,.09,0x9dabb0,yaw,0,false);
      }
    }
    addBlock(x+Math.sin(yaw)*.025,bottom+panelHeight*.5,z+Math.cos(yaw)*.025,span,panelHeight,.034,0x7f8a87,yaw);
    panels.push([x,z,bottom,yaw,style,source==='traffic'&&!ARROWS[arrow]?'none':arrow,ref,names,span,panelHeight,exit]);
  }
  for(const [x,z,yaw,width] of joints){
    const span=Math.max(0,width-.25);
    const n=Math.ceil(span/.78);
    for(let i=0;i<n;i++){
      const u=((i+.5)/n-.5)*span,px=x+Math.cos(yaw)*u,pz=z-Math.sin(yaw)*u;
      addBlock(px,height(px,pz)+.094,pz,span/n+.015,.008,.18,0x313e41,yaw,0,false);
    }
  }
  if(posts.length){
    const material=new THREE.MeshStandardMaterial({roughness:.50,metalness:.60});
    material.userData.localRoadside=true;
    const mesh=new THREE.InstancedMesh(new THREE.BoxGeometry(1,1,1),material,posts.length);
    mesh.name='Glissières et supports de panneaux';
    const pose=new THREE.Object3D(),color=new THREE.Color();
    for(const [i,[x,y,z,w,h,d,tint,yaw,pitch]] of posts.entries()){
      pose.position.set(x,y,z);pose.rotation.set(pitch,yaw,0,'YXZ');pose.scale.set(w,h,d);pose.updateMatrix();
      mesh.setMatrixAt(i,pose.matrix);mesh.setColorAt(i,color.setHex(tint));
    }
    meshes.push(mesh);
  }
  if(bolts.length){
    const geometry=new THREE.CylinderGeometry(.016,.018,.017,6);
    geometry.rotateZ(Math.PI/2);
    const material=new THREE.MeshStandardMaterial({color:0xb9c2c6,metalness:.84,roughness:.35});
    material.userData.localRoadside=true;
    const mesh=new THREE.InstancedMesh(geometry,material,bolts.length);
    const pose=new THREE.Object3D();
    for(const [i,[x,y,z,yaw]] of bolts.entries()){
      pose.position.set(x,y,z);pose.rotation.y=yaw;pose.updateMatrix();mesh.setMatrixAt(i,pose.matrix);
    }
    mesh.name='Boulonnerie des glissières';meshes.push(mesh);
  }
  for(let i=0;i<panels.length;i+=32)meshes.push(panelBatch(THREE,panels.slice(i,i+32)));
  return {meshes,blocks};
}
