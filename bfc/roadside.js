const PANEL_COLORS = {
  blue: ['#174f90','#fffef5'],
  green: ['#1e643f','#fffef5'],
  white: ['#f5f3e9','#202226'],
};
const ARROWS = {straight:'↑',left:'←',right:'→'};

function paintPanel(ctx, x, y, style, arrow, ref, names) {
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
  ctx.fillText(ARROWS[arrow] || ARROWS.straight,x+446,y+64);
  ctx.textAlign='left';
  let top=13;
  if(ref){
    ctx.font='700 17px system-ui';
    const width=ctx.measureText(ref).width+16;
    ctx.fillStyle=ref.startsWith('D')?'#ebc13c':'#ae332f';
    ctx.fillRect(x+20,y+top,width,22);
    ctx.fillStyle=ref.startsWith('D')?'#201d12':'#fffef5';
    ctx.fillText(ref,x+28,y+top+12);
    top+=24;
  }
  ctx.fillStyle=text;
  const line=(113-top)/names.length;
  ctx.font=`700 ${Math.min(39,line*.85)}px system-ui`;
  for(const [i,name] of names.entries()){
    ctx.fillText(name.toLocaleUpperCase('fr'),x+21,y+top+line*(i+.5),384);
  }
}

function panelBatch(THREE, panels) {
  const canvas=document.createElement('canvas');
  const columns=4, rows=Math.ceil(panels.length/columns);
  canvas.width=columns*512;canvas.height=rows*128;
  const ctx=canvas.getContext('2d');
  const position=[], uv=[], index=[];
  for(const [i,panel] of panels.entries()){
    const [x,z,bottom,yaw,style,arrow,ref,names,span,height]=panel;
    const col=i%columns,row=Math.floor(i/columns);
    paintPanel(ctx,col*512,row*128,style,arrow,ref,names);
    const dx=Math.cos(yaw),dz=-Math.sin(yaw);
    const left=[x-dx*span/2,z-dz*span/2],right=[x+dx*span/2,z+dz*span/2];
    const offset=position.length/3;
    position.push(left[0],bottom,left[1],right[0],bottom,right[1],left[0],bottom+height,left[1],right[0],bottom+height,right[1]);
    const u0=(col*512+1)/canvas.width,u1=((col+1)*512-1)/canvas.width;
    const v0=1-((row+1)*128-1)/canvas.height,v1=1-(row*128+1)/canvas.height;
    uv.push(u1,v0,u0,v0,u1,v1,u0,v1);
    index.push(offset,offset+2,offset+1,offset+1,offset+2,offset+3);
  }
  const geometry=new THREE.BufferGeometry();
  geometry.setAttribute('position',new THREE.Float32BufferAttribute(position,3));
  geometry.setAttribute('uv',new THREE.Float32BufferAttribute(uv,2));
  geometry.setIndex(index);
  const map=new THREE.CanvasTexture(canvas);
  map.colorSpace=THREE.SRGBColorSpace;
  const material=new THREE.MeshBasicMaterial({map,toneMapped:false});
  material.userData.localRoadside=true;
  const mesh=new THREE.Mesh(geometry,material);
  mesh.name='Panneaux de direction';
  return mesh;
}

export function roadsideMeshes(THREE, data, height) {
  const blocks=[], panels=[], stacks=new Map(), posts=new Set();
  const addBlock=(x,y,z,w,h,d,color,yaw=0,pitch=0)=>blocks.push([x,y,z,w,h,d,color,yaw,pitch]);
  for(const [x,z,yaw,style,arrow,ref,names] of data.signs){
    const span=Math.min(3.75,Math.max(2.3,...names.map(name=>1.4+name.length*.08)));
    const panelHeight=.68+.19*names.length+(ref ? .12 : 0);
    const key=`${Math.round(x)}_${Math.round(z)}_${Math.round(yaw*3)}`;
    const base=height(x,z)+1.14;
    const bottom=stacks.get(key)??base;
    stacks.set(key,bottom+panelHeight+.08);
    addBlock(x+Math.sin(yaw)*.08,(base-1.14+bottom+panelHeight)*.5,z+Math.cos(yaw)*.08,
      .085,bottom+panelHeight-(base-1.14),.085,0x798589);
    addBlock(x+Math.sin(yaw)*.025,bottom+panelHeight*.5,z+Math.cos(yaw)*.025,span,panelHeight,.034,0x7f8a87,yaw);
    panels.push([x,z,bottom,yaw,style,arrow,ref,names,span,panelHeight]);
  }
  for(const [ax,az,bx,bz,kind] of data.rails){
    const distance=Math.hypot(bx-ax,bz-az);
    if(distance<.25)continue;
    const steps=Math.ceil(distance/(kind===1?8:5));
    const yaw=Math.atan2(bx-ax,bz-az);
    for(let i=0;i<steps;i++){
      const a=i/steps,b=(i+1)/steps,x0=ax+(bx-ax)*a,z0=az+(bz-az)*a,x1=ax+(bx-ax)*b,z1=az+(bz-az)*b;
      const y0=height(x0,z0),y1=height(x1,z1);
      const length=Math.hypot(distance/steps,y1-y0);
      addBlock((x0+x1)/2,(y0+y1)/2+(kind===1?.36:.65),(z0+z1)/2,kind===1?.54:.16,kind===1?.76:.21,
        length+.07,kind===1?0x919491:0xb2bec0,yaw,-Math.atan2(y1-y0,distance/steps));
      if(kind!==0)continue;
      for(const [x,y,z] of [[x0,y0,z0],[x1,y1,z1]]){
        const key=`${Math.round(x*4)}_${Math.round(z*4)}`;
        if(posts.has(key))continue;
        posts.add(key);
        addBlock(x,y+.35,z,.105,.76,.105,0x88989c,yaw);
      }
    }
  }
  const meshes=[];
  if(blocks.length){
    const material=new THREE.MeshStandardMaterial({roughness:.74,metalness:.24});
    material.userData.localRoadside=true;
    const mesh=new THREE.InstancedMesh(new THREE.BoxGeometry(1,1,1),material,blocks.length);
    mesh.name='Glissières et supports de panneaux';
    const pose=new THREE.Object3D(),color=new THREE.Color();
    for(const [i,[x,y,z,w,h,d,tint,yaw,pitch]] of blocks.entries()){
      pose.position.set(x,y,z);pose.rotation.set(pitch,yaw,0,'YXZ');pose.scale.set(w,h,d);pose.updateMatrix();
      mesh.setMatrixAt(i,pose.matrix);mesh.setColorAt(i,color.setHex(tint));
    }
    meshes.push(mesh);
  }
  for(let i=0;i<panels.length;i+=32)meshes.push(panelBatch(THREE,panels.slice(i,i+32)));
  return {meshes,blocks};
}
