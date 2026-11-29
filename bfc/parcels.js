// Foliage models and render styles are generated independently from cadastral data.
const STYLES = {
  procedural: [0x607046, .29, 0],
  ble: [0xb5a15a, .67, .32],
  mais: [0x687c3d, 1.75, .78],
  colza: [0xb4a33e, .71, .46],
  tournesol: [0xb5963d, 1.25, .76],
  orge: [0xa08f56, .59, .28],
  prairie: [0x6e8046, .26, 0],
  paturage: [0x718449, .18, 0],
  'sol-nu': [0x796348, 0, .63],
  vigne: [0x59703f, .91, 2.12],
  verger: [0x66804a, 2.6, 4.6],
  jardin: [0x777f47, .27, .62],
  friche: [0x8a8653, .45, 0],
  'zone-humide': [0x526f47, .82, 0],
  bordure: [0x717a4d, .30, 0],
  soja: [0x647843, .46, .55],
  fourrage: [0x768654, .34, .38],
};

function parcelAt(tile, x, z) {
  if (!tile?.parcels) return null;
  const { mask, origin, width, height, cell } = tile.parcels;
  const a = Math.floor((x - tile.originX - origin[0]) / cell);
  const b = Math.floor((z - tile.originZ - origin[1]) / cell);
  if (a < 0 || b < 0 || a >= width || b >= height) return null;
  const offset = 2 * (b * width + a);
  return mask[offset] ? [mask[offset], mask[offset + 1] * Math.PI / 256] : null;
}

export function parcelGroundMaterial(THREE, base, parcels, config) {
  const { mask, width, height, origin, cell } = parcels;
  const texture = new THREE.DataTexture(mask, width, height, THREE.RGFormat);
  texture.needsUpdate = true;
  const styles = [null, ...config.kinds.map(kind => STYLES[kind] || STYLES.procedural)];
  const palette = styles.map(style => {
    const c = new THREE.Color(style?.[0] ?? 0);
    return new THREE.Vector4(c.r, c.g, c.b, style?.[2] ?? 0);
  });
  const material = base.userData.forestTexture ? base : base.clone();
  const inherited = material.onBeforeCompile.bind(material);
  material.userData.parcelTexture = texture;
  material.customProgramCacheKey = () => `bfc-parcels-1-${styles.length}-${Boolean(base.userData.forestTexture)}`;
  material.onBeforeCompile = shader => {
    inherited(shader);
    shader.uniforms.parcelMask = { value: texture };
    shader.uniforms.parcelExtent = { value: new THREE.Vector4(...origin, width * cell, height * cell) };
    shader.uniforms.parcelPalette = { value: palette };
    const varying = 'varying vec2 parcelXZ; varying vec2 parcelWorldXZ;\n';
    shader.vertexShader = varying + shader.vertexShader;
    shader.vertexShader = shader.vertexShader.replace('#include <begin_vertex>', '#include <begin_vertex>\nparcelXZ=position.xz; parcelWorldXZ=parcelXZ+modelMatrix[3].xz;');
    shader.fragmentShader = varying + `uniform sampler2D parcelMask; uniform vec4 parcelExtent;
      uniform vec4 parcelPalette[${styles.length}];\n` + shader.fragmentShader;
    shader.fragmentShader = shader.fragmentShader.replace('#include <color_fragment>', `#include <color_fragment>
      vec2 parcelUv=(parcelXZ-parcelExtent.xy)/parcelExtent.zw;
      vec2 parcelSample=texture2D(parcelMask,clamp(parcelUv,0.0,1.0)).rg;
      int crop=int(floor(parcelSample.r*255.0+.5));
      if(crop>0 && all(greaterThanEqual(parcelUv,vec2(0.0))) && all(lessThan(parcelUv,vec2(1.0)))){
        vec4 style=parcelPalette[crop];
        float angle=parcelSample.g*3.12932;
        vec2 crossRow=vec2(-sin(angle),cos(angle))/max(style.a,.15);
        float row=dot(parcelWorldXZ,crossRow)-.5;
        float rowWidth=dot(abs(dFdx(parcelXZ))+abs(dFdy(parcelXZ)),abs(crossRow));
        float furrow=(1.0-smoothstep(.2,.65,rowWidth))*step(.01,style.a);
        float stripe=.5+.5*cos(row*6.283185);
        float variation=.9+.055*sin(dot(parcelWorldXZ,vec2(.077,-.033)))
          +.035*sin(dot(parcelWorldXZ,vec2(-.094,.133)))+.025*sin(dot(parcelWorldXZ,vec2(1.57,2.93)));
        vec3 soil=mix(style.rgb,vec3(.153,.111,.073),(.55-.52*stripe)*furrow);
        diffuseColor.rgb=mix(diffuseColor.rgb,soil*variation,.73);
      }`);
  };
  return material;
}

const CEREAL = new Set(['ble','orge']);
const FLOWER = new Set(['colza','tournesol']);
const CAPACITY = [1400, 1700];
const RADIUS = [34, 92];

function random(i, j, seed) {
  const hash = Math.imul(i ^ seed, 0x85ebca6b) ^ Math.imul(j ^ (seed << 6), 0xc2b2ae35);
  return ((hash ^ (hash >>> 13)) >>> 0) / 4294967296;
}

function plantGeometry(THREE, kind, detailed) {
  const [tone, height] = STYLES[kind];
  const leaf = new THREE.Color(CEREAL.has(kind) ? 0x9b8d4a : kind==='mais' ? 0x4c7530 : tone);
  const crown = new THREE.Color(kind==='tournesol' ? 0xe5b332 : kind==='colza' ? 0xd6c448 : 0xc1a35d);
  const points = [], colors = [];
  const blade = (a,b,c,color) => {
    points.push(...a,...b,...c);
    colors.push(color.r,color.g,color.b,color.r,color.g,color.b,color.r,color.g,color.b);
  };
  const clumps = detailed ? 4 : 2;
  for (let stem=0;stem<clumps;stem++) {
    const x=(stem-(clumps-1)*.5)*(CEREAL.has(kind) ? .105 : .23);
    const z=(stem%2-.5)*.16;
    const h=height*(.80+stem*.06);
    const wide=kind==='mais' ? .13 : CEREAL.has(kind) ? .035 : .084;
    const leaves=detailed ? 5 : 2;
    for (let i=0;i<leaves;i++) {
      const y=h*(.13+i/leaves*.64), turn=(i+stem*.94)*2.39996;
      const width=wide*(1-i/leaves*.44), reach=h*(kind==='mais' ? .28 : .32);
      const dx=Math.cos(turn), dz=Math.sin(turn);
      if(!detailed){
        blade([x,y,z],[x+dx*reach*.58-dz*width,y+h*.33,z+dz*reach*.58+dx*width],
          [x+dx*reach,y+h*.22,z+dz*reach],leaf);
        continue;
      }
      let left=[x,y,z],right=left;
      for (let segment=1;segment<=3;segment++) {
        const t=segment/3, broad=width*Math.sin(t*Math.PI);
        const midX=x+dx*reach*t, midZ=z+dz*reach*t, rise=h*(.26*Math.sin(t*1.85)-.09*t*t);
        const a=[midX-dz*broad,y+rise,midZ+dx*broad],b=[midX+dz*broad,y+rise-.20*broad,midZ-dx*broad];
        if(segment>1)blade(left,right,a,leaf);
        if(segment<3)blade(right,b,a,leaf);
        left=a;right=b;
      }
    }
    if (!CEREAL.has(kind)&&!FLOWER.has(kind)&&kind!=='mais') continue;
    const thickness=kind==='mais' ? .024 : .009;
    blade([x-thickness,0,z],[x+thickness,0,z],[x+thickness,h,z],leaf);
    blade([x-thickness,0,z],[x+thickness,h,z],[x-thickness,h,z],leaf);
    if (FLOWER.has(kind)) {
      const size=kind==='tournesol' ? .14 : .053;
      const center=[x,h,z], petals=detailed ? 8 : 4;
      for (let petal=0;petal<petals;petal++) {
        const a=petal*2*Math.PI/petals,b=(petal+1)*2*Math.PI/petals;
        blade(center,[x+size*Math.cos(a),h+size*.48*Math.sin(a),z+size*Math.sin(a)],
          [x+size*Math.cos(b),h+size*.48*Math.sin(b),z+size*Math.sin(b)],crown);
      }
    } else {
      const size=kind==='mais' ? .019 : .021, top=kind==='mais' ? .13 : .086;
      blade([x-size,h,z],[x+size,h,z],[x,h+top,z],crown);
      if (detailed) blade([x,h,z-size],[x,h,z+size],[x,h+top,z],crown);
      if (detailed&&kind==='mais') {
        blade([x,h+.03,z],[x+.015,h+.055,z],[x+.052,h+.10,z],crown);
        blade([x,h+.044,z],[x-.014,h+.066,z],[x-.048,h+.116,z],crown);
      }
    }
  }
  const geometry=new THREE.BufferGeometry();
  geometry.setAttribute('position',new THREE.Float32BufferAttribute(points,3));
  geometry.setAttribute('color',new THREE.Float32BufferAttribute(colors,3));
  geometry.computeVertexNormals();
  return geometry;
}

export class RegionCrops {
  constructor(THREE, scene, region) {
    this.THREE=THREE;
    this.scene=scene;
    this.region=region;
    this.tiles=[];
    this.batches=new Map();
    this.pose=new THREE.Object3D();
    this.tone=new THREE.Color();
    this.time={ value:0 };
    this.material=new THREE.MeshStandardMaterial({vertexColors:true,side:THREE.DoubleSide,roughness:.83});
    this.material.onBeforeCompile=shader=>{
      shader.uniforms.cropTime=this.time;
      shader.vertexShader='uniform float cropTime;\n'+shader.vertexShader;
      shader.vertexShader=shader.vertexShader.replace('#include <begin_vertex>',`#include <begin_vertex>
        float phase=dot(instanceMatrix[3].xz,vec2(.145,.083));
        transformed.x+=sin(cropTime*1.7+phase)*position.y*.075;
        transformed.z+=sin(cropTime*1.1+phase)*position.y*.044;`);
    };
  }

  batch(kind, lod) {
    const key=`${kind}/${lod}`;
    let batch=this.batches.get(key);
    if (batch) return batch;
    const THREE=this.THREE;
    batch=new THREE.InstancedMesh(plantGeometry(THREE,kind,lod===0),this.material,CAPACITY[lod]);
    batch.name=`Cultures RPG ${kind} LOD ${lod}`;
    batch.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
    batch.count=0;
    this.batches.set(key,batch);
    this.scene.add(batch);
    return batch;
  }

  update(x,z) {
    this.time.value=performance.now()*.001;
    const {region,pose,tone}=this;
    const {kinds}=region.parcelConfig;
    const ax=Math.floor(x/12), az=Math.floor(z/12);
    const px=(ax+.5)*12,pz=(az+.5)*12;
    const tileAt=(x,z)=>region.tiles.get(`${Math.floor(x/region.size)}_${Math.floor(z/region.size)}`);
    const tiles=[];
    for(let j=Math.floor((pz-RADIUS[1])/region.size);j<=Math.floor((pz+RADIUS[1])/region.size);j++){
      for(let i=Math.floor((px-RADIUS[1])/region.size);i<=Math.floor((px+RADIUS[1])/region.size);i++){
        const tile=region.tiles.get(`${i}_${j}`);
        if(!tile?.parcels)continue;
        const {origin,width,height,cell}=tile.parcels;
        const minX=tile.originX+origin[0],minZ=tile.originZ+origin[1];
        if (px+RADIUS[1]>=minX&&px-RADIUS[1]<minX+width*cell&&pz+RADIUS[1]>=minZ&&pz-RADIUS[1]<minZ+height*cell) tiles.push(tile);
      }
    }
    if (ax===this.ax&&az===this.az&&tiles.length===this.tiles.length&&tiles.every((tile,i)=>tile===this.tiles[i])) return;
    this.ax=ax; this.az=az; this.tiles=tiles;
    for(const batch of this.batches.values())batch.count=0;
    if(!tiles.length)return;
    const buildings=region.nearbyBuildings(px,pz,RADIUS[1]+2);
    for(let lod=0;lod<RADIUS.length;lod++){
      const radius=RADIUS[lod], step=lod ? 4.3 : 1.75;
      const minDistance2=lod ? RADIUS[lod-1]**2 : 0;
      for(let iz=Math.floor((pz-radius)/step);iz<=Math.floor((pz+radius)/step);iz++){
        for(let ix=Math.floor((px-radius)/step);ix<=Math.floor((px+radius)/step);ix++){
          let x=(ix+.18+random(ix,iz,17)*.64)*step, z=(iz+.18+random(ix,iz,41)*.64)*step;
          const dist2=(x-px)**2+(z-pz)**2;
          if (dist2>radius**2||dist2<minDistance2) continue;
          const parcel=parcelAt(tileAt(x,z),x,z);
          if (!parcel) continue;
          const [index,angle]=parcel, kind=kinds[index-1], style=STYLES[kind];
          if (!style?.[1]||kind==='verger'||kind==='vigne'||kind==='zone-humide') continue;
          const lanes=style[2], nx=-Math.sin(angle), nz=Math.cos(angle);
          if (lanes) {
            const row=(x*nx+z*nz)/lanes, shift=(Math.floor(row)+.5-row)*lanes;
            x+=nx*shift;
            z+=nz*shift;
            const shifted=parcelAt(tileAt(x,z),x,z);
            if (shifted?.[0]!==index||shifted[1]!==angle) continue;
          }
          if (region.nearest(x,z,12).gap<2||region.forestView?.kind(x,z)||buildings.some(b=>
            Math.abs(b.x-x)<b.w*.5+1&&Math.abs(b.z-z)<b.d*.5+1)) continue;
          const batch=this.batch(kind,lod);
          if(batch.count>=CAPACITY[lod])continue;
          const variation=random(ix,iz,57), spread=lod ? 1.57 : 1;
          pose.position.set(x,region.height(x,z)-.022,z);
          pose.rotation.y=-angle+(lanes ? 0 : variation*6.283185);
          pose.scale.set(spread,.69+variation*.50,spread);
          pose.updateMatrix();
          batch.setMatrixAt(batch.count,pose.matrix);
          tone.setScalar(.80+variation*.30);
          batch.setColorAt(batch.count++,tone);
        }
      }
    }
    for(const batch of this.batches.values()){
      if(!batch.count)continue;
      batch.instanceMatrix.needsUpdate=true;
      batch.instanceColor.needsUpdate=true;
      batch.computeBoundingSphere();
    }
  }
}
