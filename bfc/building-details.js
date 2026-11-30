import {safeStartup} from './world-safe.js?v=2.0.1';
import {wallTop,finishingStyle} from './world-architecture.js?v=1.8';
import {visualQuality} from './world-nature.js?v=1.3';
import { worldPbr, atlasGLSL } from './world-materials.js?v=2.0.1';
import { resolveFacade } from './world-facades.js?v=0.2';
const DETAIL_DISTANCE = 150;
const CANDIDATE_LIMIT = 180;
const INDEX_CELL = 128;
const CAPACITY = { frame: 7200, reveal: 2200, glass: 2200, sill: 2500, door: 220, handle:220, shutter: 1800, gutter: 650, plinth:1800, lintel:1600, downpipe:600, fascia:700, pilaster:500 };

export function indexBuildings(buildings) {
  const cells = new Map();
  for (const b of buildings) {
    const left = Math.floor((b.x-b.w*.5)/INDEX_CELL), right = Math.floor((b.x+b.w*.5)/INDEX_CELL);
    const south = Math.floor((b.z-b.d*.5)/INDEX_CELL), north = Math.floor((b.z+b.d*.5)/INDEX_CELL);
    for(let z=south;z<=north;z++)for(let x=left;x<=right;x++){
      const key=`${x}_${z}`;
      if(!cells.has(key))cells.set(key,[]);
      cells.get(key).push(b);
    }
  }
  return cells;
}

export function queryBuildings(cells, x, z, radius, result) {
  if(!cells)return;
  const found=new Set();
  for(let j=Math.floor((z-radius)/INDEX_CELL);j<=Math.floor((z+radius)/INDEX_CELL);j++){
    for(let i=Math.floor((x-radius)/INDEX_CELL);i<=Math.floor((x+radius)/INDEX_CELL);i++){
      for(const b of cells.get(`${i}_${j}`)||[]){
        if(Math.abs(x-b.x)<=radius+b.w*.5&&Math.abs(z-b.z)<=radius+b.d*.5)found.add(b);
      }
    }
  }
  for(const building of found)result.push(building);
}

function seed(ix, iy) {
  const n=Math.imul(ix+83,0x85ebca6b)^Math.imul(iy+217,0xc2b2ae35);
  return ((n^(n>>>16))>>>0)/4294967296;
}

function surfaceMaps(THREE, roof, corrugated=false) {
  const n=corrugated?256:128, area=n*n;
  const color=new Uint8Array(area*4), rough=new Uint8Array(area*4), normal=new Uint8Array(area*4);
  const ridge=new Float32Array(area);
  for(let j=0;j<n;j++)for(let i=0;i<n;i++){
    const index=j*n+i;
    const grain=(seed(i,j)-.5)*.10;
    if(corrugated){
      // 14 vertical ribs per 3.5 m UV repeat: a 25 cm pitch.
      const wave=Math.cos(2*Math.PI*14*i/n);
      const tone=.91+.045*wave+grain*.25;
      const amount=(.50+.06*(1-wave)*.5+grain*.15)*255;
      color.set([tone*255,tone*255,tone*255,255],index*4);
      rough.set([amount,amount,amount,255],index*4);
      continue;
    }
    const row=j*8/n,column=i*9/n+Math.floor(row)%2*.5;
    const u=column-Math.floor(column),v=row%1;
    const seam=Math.min(u,1-u,v,1-v);
    const shape=roof?Math.sin(u*Math.PI)*.65+Math.min(1,seam*17)*.35:.89+grain*.55;
    ridge[index]=roof?(shape-.47)*.16:grain*.42;
    const tone=roof?.66+.25*shape+(seed(Math.floor(column)%9,Math.floor(row))-.5)*.12+grain:.94+grain;
    color.set([tone*255,tone*255,tone*249,255],index*4);
    const amount=roof?(.78+(1-shape)*.16)*255:(.9+grain)*255;
    rough.set([amount,amount,amount,255],index*4);
  }
  for(let j=0;j<n;j++)for(let i=0;i<n;i++){
    const x=corrugated?1.15*Math.sin(2*Math.PI*14*i/n):ridge[j*n+(i+n-1)%n]-ridge[j*n+(i+1)%n];
    const z=ridge[((j+n-1)%n)*n+i]-ridge[((j+1)%n)*n+i];
    const length=Math.hypot(x,z,1);
    normal.set([127.5+127.5*x/length,127.5+127.5*z/length,127.5+127.5/length,255],(j*n+i)*4);
  }
  const map=(bytes,colorSpace)=>{
    const image=new THREE.DataTexture(bytes,n,n,THREE.RGBAFormat);
    image.wrapS=image.wrapT=THREE.RepeatWrapping;
    image.minFilter=THREE.LinearMipmapLinearFilter;
    image.magFilter=THREE.LinearFilter;
    image.generateMipmaps=true;
    image.colorSpace=colorSpace;
    image.anisotropy=4;
    image.needsUpdate=true;
    return image;
  };
  return { color:map(color,THREE.SRGBColorSpace),rough:map(rough,THREE.NoColorSpace),normal:map(normal,THREE.NoColorSpace) };
}

export function regionalBuildingMaterial(THREE) {
  const walls=surfaceMaps(THREE,false),roof=surfaceMaps(THREE,true),metal=surfaceMaps(THREE,false,true);
  if(safeStartup()){
    const material=new THREE.MeshStandardMaterial({map:walls.color,vertexColors:true,roughness:.88,side:THREE.DoubleSide});
    material.userData.worldPbr={ready:{value:0},layout:{value:new THREE.Vector2(3,2)}};return material;
  }
  const material=new THREE.MeshStandardMaterial({map:walls.color,normalMap:walls.normal,roughnessMap:walls.rough,
    roughness:1,vertexColors:true,side:THREE.DoubleSide});
  const pbr=worldPbr(THREE,walls);
  material.normalScale.set(.34,.34);
  material.defaultAttributeValues={...material.defaultAttributeValues,worldSurfaceData:[-1,0]};material.userData.worldPbr=pbr;
  material.onBeforeCompile=shader=>{
    shader.uniforms.worldPbrReady=pbr.ready;shader.uniforms.worldAtlasLayout=pbr.layout;
    shader.uniforms.worldColorAtlas=pbr.maps.color;shader.uniforms.worldNormalAtlas=pbr.maps.normal;shader.uniforms.worldRoughAtlas=pbr.maps.rough;
    shader.uniforms.roofColorMap={value:roof.color};
    shader.uniforms.roofNormalMap={value:roof.normal};
    shader.uniforms.roofRoughMap={value:roof.rough};
    shader.uniforms.metalColorMap={value:metal.color};
    shader.uniforms.metalNormalMap={value:metal.normal};
    shader.uniforms.metalRoughMap={value:metal.rough};
    shader.vertexShader='attribute float facadeWall; attribute vec2 worldSurfaceData; varying vec2 worldSurface; varying float wall;\n'+shader.vertexShader;
    shader.vertexShader=shader.vertexShader.replace('#include <uv_vertex>','#include <uv_vertex>\nwall=facadeWall;worldSurface=worldSurfaceData;');
    shader.fragmentShader='uniform float worldPbrReady; uniform vec2 worldAtlasLayout; varying vec2 worldSurface; uniform sampler2D worldColorAtlas,worldNormalAtlas,worldRoughAtlas;\n'+atlasGLSL+'\nvarying float wall; uniform sampler2D roofColorMap,roofNormalMap,roofRoughMap,metalColorMap,metalNormalMap,metalRoughMap;\n'+shader.fragmentShader;
    shader.fragmentShader=shader.fragmentShader.replace('#include <map_fragment>',`
      vec4 cladding=(worldMetal(wall)>.5)?texture2D(metalColorMap,vMapUv):wall>.5?texture2D(map,vMapUv):texture2D(roofColorMap,vMapUv);
      float photo=worldPhoto(wall);
      vec4 sampled=worldAtlasSample(worldColorAtlas,vMapUv,wall);
      vec3 tint=diffuseColor.rgb;
      float tintMax=max(.2,max(tint.r,max(tint.g,tint.b)));
      vec3 calibration=mix(vec3(1.0),tint/tintMax,.23)*(.87+.16*worldSurface.y);
      if(wall<.5)calibration=mix(vec3(1.0),tint/tintMax,.12)*(.76+.23*worldSurface.y);
      vec3 natural=sampled.rgb*calibration;
      // Restrained lift of dark masonry, with no change to the original texture hue.
      if(wall>3.5&&wall<4.5)natural=mix(natural,sqrt(max(natural,vec3(0.0))),.13);
      diffuseColor.rgb=mix(tint*cladding.rgb,natural,photo*.96);
      float patina=worldNoise(vMapUv*vec2(1.7,1.2)+worldSurface.y*23.0);
      float grain=worldNoise(vMapUv*vec2(12.0,16.0)+worldSurface.y*9.0);
      diffuseColor.rgb*=.94+.08*patina+.035*grain;
      if(wall>1.5&&wall<2.5){
        vec2 brick=vMapUv*vec2(15.0,43.0);
        brick.x+=.5*mod(floor(brick.y),2.0);
        vec2 joint=min(fract(brick),1.0-fract(brick));
        float masonry=1.0-smoothstep(.025,.105,min(joint.x,joint.y));
        diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.38,.33,.26),masonry*.63*(1.0-photo));
      }
      if(wall>3.5&&wall<4.5){
        vec2 stone=vMapUv*vec2(6.5,13.0);stone.x+=.5*mod(floor(stone.y),2.0);
        vec2 edge=min(fract(stone),1.0-fract(stone));
        float seam=1.0-smoothstep(.018,.075,min(edge.x,edge.y));
        float shade=fract(sin(dot(floor(stone),vec2(12.9898,78.233)))*43758.5453);
        diffuseColor.rgb*=mix(.82+.27*shade,1.0,photo);diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.39,.35,.30),seam*.57*(1.0-photo));
      }
      if(wall>4.5){
        vec2 timber=vMapUv*vec2(4.0,3.0);
        float beam=1.0-smoothstep(.06,.12,min(fract(timber.x),1.0-fract(timber.x)));
        float rail=1.0-smoothstep(.055,.105,min(fract(timber.y),1.0-fract(timber.y)));
        diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.10,.065,.037),max(beam,rail)*.38);
      }
      if(wall>.5){
        float base=1.0-smoothstep(.035,.31,max(0.0,vMapUv.y));
        float streak=worldNoise(vec2(vMapUv.x*16.0+worldSurface.y*13.0,vMapUv.y*.6));
        diffuseColor.rgb*=1.0-base*(.10+.16*streak);
        float weather=smoothstep(.53,.95,patina)*(.3+.7*grain);
        diffuseColor.rgb*=1.0-weather*(.06+.10*worldSurface.y);
        if(wall<2.5||wall>3.5) diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.18,.22,.12),base*streak*.10);
      }
      if(wall<.5&&worldMetal(wall)<.5&&worldMaterialIndex(wall)!=9.0){float moss=smoothstep(.72,.96,patina)*smoothstep(.42,.92,grain)*worldSurface.y;diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.12,.15,.075),moss*.18);}
      float u=fract(vMapUv.x),v=fract(vMapUv.y);
      float opening=step(.24,u)*step(u,.73)*step(.23,v)*step(v,.67);
      float distant=smoothstep(${DETAIL_DISTANCE-16}.0,${DETAIL_DISTANCE+8}.0,length(vViewPosition));
      diffuseColor.rgb*=1.0-.48*opening*step(.5,wall)*(1.0-step(2.5,wall)+step(3.5,wall))*distant;
    `);
    shader.fragmentShader=shader.fragmentShader.replace('#include <roughnessmap_fragment>',
      THREE.ShaderChunk.roughnessmap_fragment.replace('texture2D( roughnessMap, vRoughnessMapUv )',
        'mix(((worldMetal(wall)>.5)?texture2D(metalRoughMap,vRoughnessMapUv):wall>.5?texture2D(roughnessMap,vRoughnessMapUv):texture2D(roofRoughMap,vRoughnessMapUv)),worldAtlasSample(worldRoughAtlas,vRoughnessMapUv,wall),worldPhoto(wall))'));
    shader.fragmentShader=shader.fragmentShader.replace('#include <metalnessmap_fragment>','#include <metalnessmap_fragment>\nif(worldMetal(wall)>.5) metalnessFactor=.26;');
    shader.fragmentShader=shader.fragmentShader.replace('#include <normal_fragment_maps>',
      THREE.ShaderChunk.normal_fragment_maps.replace('texture2D( normalMap, vNormalMapUv )',
        'mix(((worldMetal(wall)>.5)?texture2D(metalNormalMap,vNormalMapUv):wall>.5?texture2D(normalMap,vNormalMapUv):texture2D(roofNormalMap,vNormalMapUv)),worldAtlasSample(worldNormalAtlas,vNormalMapUv,wall),worldPhoto(wall)*(1.0-.65*smoothstep(25.0,170.0,length(vViewPosition))))'));
  };
  return material;
}

function batch(THREE, scene, geometry, key, color, roughness, metalness=0) {
  const material=new THREE.MeshStandardMaterial({color,roughness,metalness,envMapIntensity:key==='glass'?1.15:key==='handle'?.9:.55});
  if(key==='glass'){
    material.onBeforeCompile=shader=>{
      shader.vertexShader='varying vec3 worldGlassLocal;\n'+shader.vertexShader;
      shader.vertexShader=shader.vertexShader.replace('#include <begin_vertex>','#include <begin_vertex>\nworldGlassLocal=position;');
      shader.fragmentShader='varying vec3 worldGlassLocal;\n'+shader.fragmentShader;
      shader.fragmentShader=shader.fragmentShader.replace('#include <color_fragment>',`#include <color_fragment>
        float vertical=clamp(worldGlassLocal.y+.5,0.0,1.0);
        float edge=smoothstep(.29,.50,abs(worldGlassLocal.x));
        diffuseColor.rgb*=mix(.48,1.18,vertical)*(1.0-.17*edge);
      `);
    };material.customProgramCacheKey=()=> 'world-window-depth-1.5';
  }
  if(key==='shutter'||key==='door'||key==='plinth'||key==='lintel'){
    const pattern=key==='shutter'?`float slat=smoothstep(.04,.17,fract(finishUv.y*16.));diffuseColor.rgb*=mix(.67,1.,slat);`:key==='door'?`vec2 panel=abs(fract(finishUv*vec2(2.,2.))-.5);float rim=smoothstep(.39,.48,max(panel.x,panel.y));diffuseColor.rgb*=1.-rim*.18;`:`float speck=fract(sin(dot(floor(finishUv*vec2(130.,35.)),vec2(12.9898,78.233)))*43758.5453);diffuseColor.rgb*=.91+.13*speck;`;
    material.onBeforeCompile=shader=>{shader.vertexShader='varying vec2 finishUv;\n'+shader.vertexShader;shader.vertexShader=shader.vertexShader.replace('#include <begin_vertex>','#include <begin_vertex>\nfinishUv=uv;');shader.fragmentShader='varying vec2 finishUv;\n'+shader.fragmentShader;shader.fragmentShader=shader.fragmentShader.replace('#include <color_fragment>','#include <color_fragment>\n'+pattern);};
    material.customProgramCacheKey=()=> 'world-finish-'+key+'-1.8';
  }
  const mesh=new THREE.InstancedMesh(geometry,material,CAPACITY[key]);mesh.receiveShadow=true;
  mesh.name=`Façades régionales · ${key}`;
  mesh.count=0;
  mesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
  scene.add(mesh);
  return mesh;
}

export class RegionBuildingDetails {
  constructor(THREE, scene, region) {
    this.region=region;
    this.pose=new THREE.Object3D();
    this.tint=new THREE.Color();this.batches={};
    this.mobile=visualQuality()==='mobile';
    const geometry=new THREE.BoxGeometry(1,1,1),pipe=new THREE.CylinderGeometry(.5,.5,1,this.mobile?6:10),gutter=new THREE.CylinderGeometry(.5,.5,1,this.mobile?6:10).rotateZ(Math.PI/2);
    const paints={frame:[0xc5c1b6,.59],reveal:[0x33342f,.93],glass:[0x687d86,.19,.15],sill:[0xb8b2a2,.83],
      door:[0x514139,.76],handle:[0x8c8a83,.26,.65],shutter:[0xffffff,.77],gutter:[0x797c79,.52,.35],plinth:[0x8c8980,.94],lintel:[0xffffff,.87],downpipe:[0x8b8b85,.58,.25],fascia:[0xa9a398,.82],pilaster:[0xffffff,.85]};
    for(const [kind,tint] of Object.entries(paints))this.batches[kind]=batch(THREE,scene,kind==='downpipe'?pipe:kind==='gutter'?gutter:geometry,kind,...tint);
  }

  put(kind, x, y, z, width, height, depth, yaw, tint=0xffffff) {
    const mesh=this.batches[kind],p=this.pose;
    if(mesh.count>=CAPACITY[kind])return;
    p.position.set(x,y,z);
    p.rotation.y=yaw;
    p.scale.set(width,height,depth);
    p.updateMatrix();
    const instance=mesh.count++;mesh.setMatrixAt(instance,p.matrix);mesh.setColorAt(instance,this.tint.setHex(tint));
  }

  style(building) {
    const {polygon,x,z}=building;
    const end=building.rings[1]??polygon.length/2;
    if(end<3)return;
    const type=building.type,facade=resolveFacade(building.worldFacade),residential=facade?facade.kind==='house':type<=1;
    const buildSeed=Math.abs(Number(String(building.id).slice(-5))||0),fin=finishingStyle(building.worldFacade?.family,buildSeed);
    const road=this.region.nearest(x,z,60,true).point;
    let area=0;
    const edges=[];
    for(let i=0;i<end;i++){
      const j=(i+1)%end;
      const ax=polygon[2*i],az=polygon[2*i+1],bx=polygon[2*j],bz=polygon[2*j+1];
      area+=ax*bz-bx*az;
      const length=Math.hypot(bx-ax,bz-az);
      if(length>=2.65)edges.push({ax,az,bx,bz,length});
    }
    const side=area>0?1:-1;
    const sufficient=edges.filter(e=>e.length>=3.25);
    const roofSample=(dx,dz)=>wallTop(building,dx,dz);
    let front=null,score=-Infinity;
    for(const edge of sufficient){
      const {ax,az,bx,bz,length}=edge;
      const dx=(bx-ax)/length,dz=(bz-az)/length;
      const toward=road?side*(dz*(road.x-x)-dx*(road.z-z)):length;
      if(toward>score){front=edge;score=toward;}
    }
    for(const edge of edges){
      const {ax,az,bx,bz,length}=edge;
      const dx=(bx-ax)/length,dz=(bz-az)/length,nx=dz*side,nz=-dx*side;
      const yaw=Math.atan2(-dz,dx);
      const midX=x+(ax+bx)*.5,midZ=z+(az+bz)*.5;
      const eave=roofSample(midX-x,midZ-z);
      const foot=this.region.height(midX,midZ);
      if(eave-foot<2.1)continue;
      const aTop=roofSample(ax,az),bTop=roofSample(bx,bz),flatEave=Math.abs(aTop-bTop)<.26&&Math.abs(eave-(aTop+bTop)*.5)<.22;
      if(residential||facade?.kind==='public'){
        // Split base trim along the terrain, skip steep transitions instead of floating.
        const pieces=Math.min(20,Math.ceil(length/3));
        for(let k=0;k<pieces;k++){
          const f=(k+.5)/pieces,px=x+ax+(bx-ax)*f,pz=z+az+(bz-az)*f;
          const ground=this.region.height(px,pz),half=length/pieces*.48;
          const lo=this.region.height(px-dx*half,pz-dz*half),hi=this.region.height(px+dx*half,pz+dz*half);
          if(Math.abs(lo-hi)>.28||roofSample(px-x,pz-z)-ground<2.1)continue;
          this.put('plinth',px+nx*.036,ground+fin.base*.5,pz+nz*.036,length/pieces+.025,fin.base,.075,yaw);
        }
      }
      if(residential&&length>4.3&&flatEave){
        this.put('gutter',midX+nx*.10,eave-.035,midZ+nz*.10,length,.10,.12,yaw);
        this.put('fascia',midX+nx*.052,eave-.14,midZ+nz*.052,length,.13,.09,yaw);
        const f=buildSeed%2?.065:.935,px=x+ax+(bx-ax)*f,pz=z+az+(bz-az)*f;
        const ground=this.region.height(px,pz),top=roofSample(px-x,pz-z)-.13,height=top-ground-.12;
        if(height>1.8&&height<22)this.put('downpipe',px+nx*.12,ground+.12+height*.5,pz+nz*.12,.09,height,.09,yaw);
      }
      if(fin.old&&residential&&edge===front&&length>5){
        for(const f of [.025,.975]){
          const px=x+ax+(bx-ax)*f,pz=z+az+(bz-az)*f,ground=this.region.height(px,pz),height=Math.min(roofSample(px-x,pz-z)-ground-.15,3.4);
          if(height>2)this.put('pilaster',px+nx*.035,ground+height*.5,pz+nz*.035,.22,height,.08,yaw,fin.trim);
        }
      }
      const rows=residential?Math.min(7,Math.max(1,Math.floor((eave-foot-.33)/2.72))):1;
      const count=Math.max(1,Math.min(14,Math.floor(length/(facade?.spacing??(residential?2.95:4.8)))));
      if(type===8&&edge!==front)continue;
      for(let i=0;i<count;i++){
        const at=(i+1)/(count+1), px=x+ax+(bx-ax)*at,pz=z+az+(bz-az)*at;
        const ground=this.region.height(px,pz), peak=roofSample(px-x,pz-z);
        const mainDoor=edge===front&&i===Math.floor(count/2)&&length>=3.25;
        if(mainDoor&&peak-ground>=2.23){
          const width=Math.min(facade?.door??(residential?1.02:3.3),length/(count+1)*1.26);
          this.put('door',px+nx*.057,ground+1.06,pz+nz*.057,width,2.12,.10,yaw,fin.door);
          if(fin.old&&residential&&peak-ground>2.42)this.put('lintel',px+nx*.095,ground+2.23,pz+nz*.095,width+.23,.19,.15,yaw,fin.trim);
          if(residential){const side=width*.32;this.put('handle',px+dx*side+nx*.125,ground+1.03,pz+dz*side+nz*.125,.105,.035,.065,yaw);}
          this.put('sill',px+nx*.072,ground+.06,pz+nz*.072,width+.14,.115,.18,yaw);
        }
        if(type===8||facade?.kind==='shed'&&edge!==front)continue;
        for(let j=mainDoor?1:0;j<rows;j++){
          const width=facade?Math.min(facade.window,length/(count+1)*.72):residential?.88+(buildSeed%4)*.095:Math.min(2.2,length/(count+1)*.58);
          const windowHeight=facade?.wh??(residential?1.08:.70);
          const y=ground+1.62+j*2.72;
          if(y+windowHeight*.5+.13>=peak)continue;
          const frameNeeded=4+(residential&&width>.65?1+(buildSeed%3===0?1:0):0);
          // Never emit half a window when a batch is full.
          if(this.batches.frame.count+frameNeeded>CAPACITY.frame||this.batches.glass.count>=CAPACITY.glass||this.batches.reveal.count>=CAPACITY.reveal)continue;
          this.put('reveal',px+nx*.035,y,pz+nz*.035,width+.12,windowHeight+.12,.07,yaw);
          const glassTints=[0xc4d5e0,0x82939d,0xe3e2d4,0xa0b0b3,0x798486];
          this.put('glass',px+nx*.076,y,pz+nz*.076,width-.08,windowHeight-.08,.018,yaw,glassTints[(buildSeed+i*7+j*3)%glassTints.length]);
          const border=.065;
          for(const k of [-1,1]){this.put('frame',px+dx*k*width*.5+nx*.095,y,pz+dz*k*width*.5+nz*.095,border,windowHeight+.10,.13,yaw,fin.frame);this.put('frame',px+nx*.095,y+k*windowHeight*.5,pz+nz*.095,width+.065,border,.13,yaw,fin.frame);}
          if(residential&&width>.65){this.put('frame',px+nx*.105,y,pz+nz*.105,.042,windowHeight-.04,.045,yaw,fin.frame);if(buildSeed%3===0)this.put('frame',px+nx*.105,y+windowHeight*.16,pz+nz*.105,width-.04,.032,.045,yaw,fin.frame);}
          if((fin.old||fin.urban)&&y+windowHeight*.5+.26<peak)this.put('lintel',px+nx*.092,y+windowHeight*.5+.115,pz+nz*.092,width+.24,.15,.15,yaw,fin.trim);
          if(residential){
            this.put('sill',px+nx*.13,y-windowHeight*.5-.07,pz+nz*.13,width+.19,.095,.25,yaw);
            if((facade?.shutters??(buildSeed%3===0))&&length/(count+1)>width+.85){
              for(const sign of [-1,1]){
                const along=sign*(width*.5+.23);
                this.put('shutter',px+dx*along+nx*.05,y,pz+dz*along+nz*.05,.37,windowHeight+.09,.083,yaw,fin.shutter);
              }
            }
          }
        }
      }
    }
  }

  update(x,z) {
    const ix=Math.floor(x/18),iz=Math.floor(z/18),revision=this.region.buildingRevision;
    if(this.ix===ix&&this.iz===iz&&this.revision===revision)return;
    this.ix=ix;this.iz=iz;this.revision=revision;
    for(const mesh of Object.values(this.batches))mesh.count=0;
    const budget=this.region.quality?.budget;
    const range=budget?.details??(this.mobile?95:DETAIL_DISTANCE);
    const nearby=this.region.nearbyBuildings(x,z,range).filter(b=>!b.customExterior&&!b.industrialCladding&&!b.belfry&&b.w>=2.8&&b.d>=2.8&&b.h>=2.4);
    const distance=b=>Math.hypot(Math.max(0,Math.abs(x-b.x)-b.w*.5),Math.max(0,Math.abs(z-b.z)-b.d*.5));
    const chosen=nearby.map(b=>({b,distance:distance(b)})).filter(entry=>entry.distance<range)
      .sort((a,b)=>a.distance-b.distance).slice(0,budget?.candidates??(this.mobile?85:CANDIDATE_LIMIT));
    for(const item of chosen)this.style(item.b);
    for(const mesh of Object.values(this.batches)){
      if(!mesh.count)continue;
      mesh.instanceMatrix.needsUpdate=true;if(mesh.instanceColor)mesh.instanceColor.needsUpdate=true;
      mesh.computeBoundingSphere();
    }
  }
}
