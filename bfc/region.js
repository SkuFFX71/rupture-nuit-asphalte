import {safeStartup} from './world-safe.js?v=2.0.1';
import {attachQuality} from './world-quality.js?v=2.0.1';
import {attachWorldAtmosphere} from './world-atmosphere.js?v=1.7';
import {attachWorldReflections} from './world-reflections.js?v=1.9';
import {WorldContactShadows} from './world-contact.js?v=1.9';
import {installWorldLighting} from './world-lighting.js?v=2.0';
import {photographicSurface,applyWorldGroundDetail} from './world-materials.js?v=2.0.1';
import {roadTextures,uniquePanels} from './world-roads.js?v=1.1';
import { GameGPS } from './gps.js?v=1';
import { MapGen, gridHeight, localGridHeight, makeRoadIndex, roadOffsets, roadWidth } from './mapgen.js?v=1.1-world-engine';
import { RegionBuildingDetails, indexBuildings, queryBuildings, regionalBuildingMaterial } from './building-details.js?v=2.0.1-world-engine';
import { roadsideMeshes } from './roadside.js?v=0.5.17-boullerand';
import { forestGroundMaterial, RegionForest } from './forest.js?v=1.3';
import { parcelGroundMaterial, RegionCrops } from './parcels.js?v=1';
import { RegionScenery, indexRoadside, queryRoadside } from './scenery.js?v=0.5.19-landmarks';
import { renderedHeight, zebraMesh } from './roadkit-layout.js?v=0.5.15-rc1';
import { RoadKitModels } from './roadkit-models.js?v=0.5.17-boullerand';
import { bridgeOffset } from './bridge-decks.js?v=0.5.15-bridge';
import { RegionHedges } from './hedges.js?v=1.9';
import { Landmarks, LandmarkSigns, LANDMARK_TYPES } from './landmarks.js?v=6';
import { applyGardenGround } from './garden-ground.js?v=2';
import { addCarrefour, carrefourPaved } from './carrefour-site.js?v=2';
import { addCivic, civicPaved, CIVIC_PLACES } from './abergement-centre.js?v=2';
import { addRegionalRealism, EXTRA_PLACES } from './regional-realism.js?v=1';
import { drawPublicSurfaces, mappedPaved } from './public-surfaces.js?v=1';
import { addSgb, sgbPaved } from './saint-germain-site.js?v=2';

const STATES = ['asphalt', 'dirt', 'grass'];
const id = (x, z) => `${x}_${z}`;
const BUILDING_RANGE=2600;

/* Sidewalk pilot: existing mapped pedestrian paths near paved local roads.
 * The compact graph does not retain OSM footway=sidewalk, so these are inferred,
 * not a surveyed sidewalk inventory. Distances and elevations are in metres.
 */
function sidewalkLayer(THREE,tile,config){
  const cellSize=24,bins=new Map(),walks=new Map(),roads=tile.roads,scale=config.scale;
  const key=(x,z)=>Math.floor(x/cellSize)+':'+Math.floor(z/cellSize);
  const add=(map,row,pad)=>{
    const [a,b,c,d]=row;
    for(let j=Math.floor((Math.min(b,d)-pad)/cellSize);j<=Math.floor((Math.max(b,d)+pad)/cellSize);j++)
      for(let i=Math.floor((Math.min(a,c)-pad)/cellSize);i<=Math.floor((Math.max(a,c)+pad)/cellSize);i++){
        const k=i+':'+j;if(!map.has(k))map.set(k,[]);map.get(k).push(row);
      }
  };
  const dist=(x,z,r)=>{
    const [a,b,c,d]=r,u=c-a,v=d-b,l=u*u+v*v;
    const t=Math.max(0,Math.min(1,((x-a)*u+(z-b)*v)/l));
    return Math.hypot(x-a-u*t,z-b-v*t);
  };
  const paths=[],urbanRoads=[],mappedPaths=new Map();
  const centres=[[5892,23290,6500],[-8822,-36183,4500],[21103,-41106,2600],...(config.cities||[]).filter(c=>c.name!=='Dijon').map(c=>[c.x,c.z,3200])];
  const inCity=(x,z)=>centres.some(([a,b,r])=>(x+tile.originX-a)**2+(z+tile.originZ-b)**2<r*r);
  const buildings=tile.buildingIndex;
  // Paved pedestrian links mapped in the centre of L'Abergement-Sainte-Colombe.
  // These are existing graph coordinates, not synthetic roadside offsets.
  const civicPath=(x,z)=>tile.x===0&&tile.z===-5&&x>=3229&&x<=3249&&z>=-39994&&z<=-39967;
  let metres=0, civicMetres=0, urbanMetres=0;
  tile.sidewalkAt=undefined;
  for(let i=0;i<roads.length;i+=5){
    const meta=roads[i+4],kind=meta&255,flags=meta>>>24;
    if(flags&3||tile.deckIndex?.has(i/5))continue;

    const a=roads[i]/scale,b=roads[i+1]/scale,c=roads[i+2]/scale,d=roads[i+3]/scale;
    const l=Math.hypot(c-a,d-b);if(l<.15)continue;
    const row=[a,b,c,d,roadWidth(meta)/2,(c-a)/l,(d-b)/l,kind,l];
    if(kind===9){if(((meta>>>16)&255)===0)paths.push(row);add(mappedPaths,row,row[4]+3);}
    else if(kind<=7&&!(flags&4)){
      add(bins,row,row[4]+5);
      if(kind>=2&&kind<=6&&((meta>>>16)&255)===0&&row[4]>=1.3&&row[4]<=8&&buildings&&inCity((a+c)/2,(b+d)/2))urbanRoads.push(row);
    }
  }
  const pos=[],col=[],idx=[];
  const h=renderedHeight(tile.terrain,config,tile.lod,(x,z)=>localGridHeight(tile.detail,x,z)??gridHeight(tile.elevation,config,x,z));
  const quad=(a,b,c,d,tint)=>{
    const n=pos.length/3;pos.push(...a,...b,...c,...d);
    for(let j=0;j<4;j++)col.push(...tint);
    idx.push(n,n+1,n+2,n,n+2,n+3);
  };
  const clear=(x,z)=>!(bins.get(key(x,z))||[]).some(r=>dist(x,z,r)<r[4]+.03);
  for(const p of paths){
    const [a,b,c,d,half,dx,dz,,len]=p;
    const w=Math.min(1.3,Math.max(.5,half)),nx=dz,nz=-dx;
    const pieces=Math.ceil(len/(tile.lod===1?2:4));
    for(let i=0;i<pieces;i++){
      const s=len*i/pieces,t=len*(i+1)/pieces,m=(s+t)/2;
      const x=a+dx*m,z=b+dz*m;
      const candidates=bins.get(key(x,z))||[];
      let near=Infinity;
      for(const r of candidates){
        if(r[7]<2||r[7]>7||Math.abs(dx*r[5]+dz*r[6])<.85)continue;
        const gap=dist(x,z,r)-r[4];
        if(gap>=w-.05&&gap<=w+2.2)near=Math.min(near,gap);
      }
      const civic=civicPath(x+tile.originX,z+tile.originZ);
      if(!Number.isFinite(near)&&!civic)continue;
      const corners=[[a+dx*s+nx*w,b+dz*s+nz*w],[a+dx*t+nx*w,b+dz*t+nz*w],
        [a+dx*t-nx*w,b+dz*t-nz*w],[a+dx*s-nx*w,b+dz*s-nz*w]];
      // Never run a raised kerb across a carriageway or a driveway.
      if(!corners.every(([u,v])=>clear(u,v))||!clear(x+nx*w,z+nz*w)||!clear(x-nx*w,z-nz*w))continue;
      const top=corners.map(([u,v])=>[u,h(u,v)+.22,v]);
      const low=corners.map(([u,v])=>[u,h(u,v)+.085,v]);
      const shade=.35+.035*Math.sin((x+tile.originX)*.73+(z+tile.originZ)*.41);
      quad(top[3],top[2],top[1],top[0],[shade,shade*.99,shade*.96]);
      quad(low[0],low[1],top[1],top[0],[.45,.44,.41]);
      quad(low[2],low[3],top[3],top[2],[.45,.44,.41]);
      // Keep height sampling local, in the same footprint used for rendering.
      add(walks,[a+dx*s,b+dz*s,a+dx*t,b+dz*t,w,dx,dz],w);
      metres+=t-s;if(civic)civicMetres+=t-s;
    }
  }
  // Generate only along mapped urban road edges, with per-side frontage evidence.
  // Preserve mapped paths first; estimated kerbs must not duplicate them.
  const frontage=(x,z,r,side)=>{
    const near=[];queryBuildings(buildings,x+tile.originX,z+tile.originZ,35,near);
    const [a,b,,,half,dx,dz]=r;let count=0;
    for(const f of near){
      const rx=f.x-tile.originX-x,rz=f.z-tile.originZ-z;
      const along=Math.abs(rx*dx+rz*dz),across=(rx*dz-rz*dx)*side;
      const reach=(Math.abs(dz)*f.w+Math.abs(dx)*f.d)*.5;
      if(f.w*f.d>=18&&along<=24+(Math.abs(dx)*f.w+Math.abs(dz)*f.d)*.5&&across>=half&&across-reach<=30)count++;
    }
    return count;
  };
  const hitsBuilding=(x,z)=>{
    const near=[];queryBuildings(buildings,x+tile.originX,z+tile.originZ,.2,near);
    return near.some(f=>{
      const u=x+tile.originX-f.x,v=z+tile.originZ-f.z;
      if(Math.abs(u)>f.w*.5||Math.abs(v)>f.d*.5)return false;
      const p=f.polygon,n=(f.rings?.[1]??p?.length/2)||0;
      if(!n)return true;
      let inside=false;
      for(let i=0,j=n-1;i<n;j=i++)if((p[2*i+1]>v)!==(p[2*j+1]>v)&&u<(p[2*j]-p[2*i])*(v-p[2*i+1])/(p[2*j+1]-p[2*i+1])+p[2*i])inside=!inside;
      return inside;
    });
  };
  for(const r of urbanRoads){
    const [a,b,c,d,half,dx,dz,kind,len]=r;
    const w=kind<=4?.95:.75;
    for(const side of [-1,1]){
      const nx=dz*side,nz=-dx*side,off=half+w+.06;
      const pieces=Math.ceil(len/(tile.lod===1?3:5));
      for(let i=0;i<pieces;i++){
        const s=len*i/pieces,t=len*(i+1)/pieces,m=(s+t)/2;
        const x=a+dx*m+nx*off,z=b+dz*m+nz*off;
        if(!inCity(x,z)||frontage(x,z,r,side)<1)continue;
        // Reject parallel separately mapped footpaths, even when unpaved.
        if((mappedPaths.get(key(x,z))||[]).some(p=>Math.abs(p[5]*dx+p[6]*dz)>.8&&dist(x,z,p)<p[4]+w+.6))continue;
        const corners=[[a+dx*s+nx*(off-w),b+dz*s+nz*(off-w)],[a+dx*t+nx*(off-w),b+dz*t+nz*(off-w)],
          [a+dx*t+nx*(off+w),b+dz*t+nz*(off+w)],[a+dx*s+nx*(off+w),b+dz*s+nz*(off+w)]];
        const checks=[...corners,[x,z],[x-nx*w,z-nz*w],[x+nx*w,z+nz*w]];
        if(!checks.every(([u,v])=>u>=0&&v>=0&&u<=config.tileSize&&v<=config.tileSize&&clear(u,v)&&!hitsBuilding(u,v)))continue;
        // Prevent overlap with other generated strips at junctions and curves.
        if((walks.get(key(x,z))||[]).some(p=>{const t=(x-p[0])*p[5]+(z-p[1])*p[6];return t>0&&t<Math.hypot(p[2]-p[0],p[3]-p[1])&&dist(x,z,p)<p[4]+w-.15;}))continue;
        const top=corners.map(([u,v])=>[u,h(u,v)+.22,v]);
        const low=corners.map(([u,v])=>[u,h(u,v)+.085,v]);
        const shade=.46+.025*Math.sin((x+tile.originX)*.53+(z+tile.originZ)*.33);
        if(side===1)quad(top[0],top[1],top[2],top[3],[shade,shade*.99,shade*.96]);
        else quad(top[3],top[2],top[1],top[0],[shade,shade*.99,shade*.96]);
        quad(low[0],low[1],top[1],top[0],[.52,.51,.48]);
        quad(low[2],low[3],top[3],top[2],[.44,.43,.40]);
        add(walks,[a+dx*s+nx*off,b+dz*s+nz*off,a+dx*t+nx*off,b+dz*t+nz*off,w,dx,dz],w);
        metres+=t-s;urbanMetres+=t-s;
      }
    }
  }
  tile.sidewalkStats={metres,civicMetres,urbanMetres,triangles:idx.length/3};
  if(!idx.length)return null;
  const g=new THREE.BufferGeometry();
  g.setAttribute('position',new THREE.Float32BufferAttribute(pos,3));
  g.setAttribute('color',new THREE.Float32BufferAttribute(col,3));g.setIndex(idx);g.computeVertexNormals();
  const material=new THREE.MeshStandardMaterial({vertexColors:true,roughness:.94,side:THREE.DoubleSide});
  material.userData.localRoadside=true;
  const mesh=new THREE.Mesh(g,material);mesh.name='Trottoirs procéduraux · tracés piétons';
  mesh.position.set(tile.originX,0,tile.originZ);mesh.receiveShadow=true;
  tile.sidewalkAt=(x,z)=>{
    for(const r of walks.get(key(x,z))||[]){
      const [a,b,c,d,w,dx,dz]=r,s=(x-a)*dx+(z-b)*dz;
      if(s>=0&&s<=Math.hypot(c-a,d-b)&&Math.abs((x-a)*dz-(z-b)*dx)<=w)return (localGridHeight(tile.detail,x,z)??gridHeight(tile.elevation,config,x,z))+.22;
    }
  };
  return mesh;
}


function geometry(THREE, data) {
  const result = new THREE.BufferGeometry();
  result.setAttribute('position', new THREE.BufferAttribute(data.positions, 3));
  result.setAttribute('normal', new THREE.BufferAttribute(data.normals, 3));
  result.setAttribute('color', new THREE.BufferAttribute(data.colors, 3));
  result.setAttribute('uv', new THREE.BufferAttribute(data.uv, 2));
  if (data.line) result.setAttribute('roadMark', new THREE.BufferAttribute(data.line, 1));
  if(data.line)result.setAttribute('roadSurface',new THREE.BufferAttribute(data.surface??new Float32Array(data.line.length),1));
  if(data.roadLayout){
    result.setAttribute('roadLayout',new THREE.BufferAttribute(data.roadLayout,4));
    result.setAttribute('roadDistance',new THREE.BufferAttribute(data.roadDistance,1));
  }
  if (data.window) result.setAttribute('facadeWall', new THREE.BufferAttribute(data.window, 1));
  if(data.surfaceVariant)result.setAttribute('worldSurfaceData',new THREE.BufferAttribute(data.surfaceVariant,2));
  result.setIndex(new THREE.BufferAttribute(data.indices, 1));
  return result;
}

function disposeBuildingModel(root) {
  const materials=new Set(), geometries=new Set(), textures=new Set();
  root.removeFromParent();
  root.traverse(node=>{
    if(node.geometry)geometries.add(node.geometry);
    for(const material of [].concat(node.material||[]))materials.add(material);
  });
  for(const material of materials){
    for(const value of Object.values(material))if(value?.isTexture)textures.add(value);
    material.dispose();
  }
  for(const texture of textures)texture.dispose();
  for(const geometry of geometries)geometry.dispose();
}

function localGroundMaterial(THREE, base, sharedBase, source, specification) {
  const material=base===sharedBase ? base.clone() : base;
  const inherited=material.onBeforeCompile.bind(material), key=material.customProgramCacheKey();
  const [x,z,east,north]=specification.bounds;
  const extent=new THREE.Vector4(x,z,east-x,north-z);
  const available={value:0};
  const texture=new THREE.TextureLoader().load(new URL(specification.asset,source).href,()=>{available.value=1;},undefined,
    error=>console.warn('Orthophoto régionale',specification.asset,error));
  texture.colorSpace=THREE.SRGBColorSpace;
  texture.anisotropy=4;
  material.userData.localGroundTexture=texture;
  material.customProgramCacheKey=()=>`${key}|ign-ground-v1`;
  material.onBeforeCompile=shader=>{
    inherited(shader);
    shader.uniforms.localPhoto={value:texture};
    shader.uniforms.localExtent={value:extent};
    shader.uniforms.localAvailable=available;
    shader.vertexShader='varying vec2 localGroundXZ;\n'+shader.vertexShader;
    shader.vertexShader=shader.vertexShader.replace('#include <begin_vertex>', '#include <begin_vertex>\nlocalGroundXZ=position.xz;');
    shader.fragmentShader='varying vec2 localGroundXZ; uniform sampler2D localPhoto; uniform vec4 localExtent; uniform float localAvailable;\n'+shader.fragmentShader;
    shader.fragmentShader=shader.fragmentShader.replace('#include <roughnessmap_fragment>',`#include <roughnessmap_fragment>
      vec2 photoUV=(localGroundXZ-localExtent.xy)/localExtent.zw;
      vec2 distanceToEdge=min(photoUV,1.0-photoUV)*localExtent.zw;
      float distanceMix=mix(.54,.85,smoothstep(12.0,115.0,length(vViewPosition)));
      float photoMix=localAvailable*distanceMix*smoothstep(0.0,42.0,min(distanceToEdge.x,distanceToEdge.y));
      if(photoMix>0.0)diffuseColor.rgb=mix(diffuseColor.rgb,texture2D(localPhoto,photoUV).rgb,photoMix);
    `);
  };
  if(specification.garden)applyGardenGround(THREE,material,source,specification.garden);
  return material;
}

export function roadMaterial(THREE, roadTexture,auto=true) {
  const material = new THREE.MeshStandardMaterial({map: roadTexture, vertexColors: true, roughness: .86,
    polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2});
  material.defaultAttributeValues={...material.defaultAttributeValues,roadLayout:[0,0,0,1],roadDistance:[0],roadSurface:[0],roadMark:[0]};
  const [dirtFallback,grassFallback]=auto?roadTextures(THREE):[roadTexture,roadTexture];
  const dirtMap=auto?photographicSurface(THREE,'gravel',dirtFallback):dirtFallback,grassMap=auto?photographicSurface(THREE,'grass',grassFallback):grassFallback;
  material.onBeforeCompile = shader => {
    const varying='varying float roadPaint; varying vec4 laneLayout; varying float laneMetres; varying vec2 asphaltUv; varying float roadSurfaceKind;\n';
    shader.vertexShader = 'attribute float roadMark; attribute vec4 roadLayout; attribute float roadDistance; attribute float roadSurface;\n'+varying+shader.vertexShader;
    shader.vertexShader = shader.vertexShader.replace('#include <uv_vertex>', '#include <uv_vertex>\nroadPaint=roadMark; laneLayout=roadLayout; laneMetres=roadDistance; asphaltUv=position.xz*.25; roadSurfaceKind=roadSurface;');
    shader.uniforms.worldDirtMap={value:dirtMap};shader.uniforms.worldGrassMap={value:grassMap};shader.uniforms.worldAutoRoad={value:auto?1:0};
    shader.fragmentShader = 'uniform sampler2D worldDirtMap,worldGrassMap; uniform float worldAutoRoad;\n'+varying + shader.fragmentShader;
    shader.fragmentShader = shader.fragmentShader.replace('#include <map_fragment>', `
      #ifdef USE_MAP
      if(worldAutoRoad>.5&&roadSurfaceKind>.5){
        diffuseColor*=roadSurfaceKind<1.5?texture2D(worldDirtMap,asphaltUv*2.0):texture2D(worldGrassMap,asphaltUv*2.0);
      }else if(laneLayout.x>.5||worldAutoRoad>.5){
        diffuseColor.rgb=mix(diffuseColor.rgb*texture2D(map,asphaltUv).rgb,texture2D(map,asphaltUv).rgb*.8,worldAutoRoad*.55);
      }else{
        #include <map_fragment>
      }
      float strip = 1.0-smoothstep(0.011, 0.025, abs(vMapUv.x-0.5));
      float dash = step(0.48, fract(vMapUv.y*0.75));
      float edges = 1.0-smoothstep(0.009, 0.021, abs(abs(vMapUv.x-0.5)-0.447));
      float ink=max(strip*dash,edges);
      if(laneLayout.x>.5){
        float u=laneLayout.w<0.0?1.0-vMapUv.x:vMapUv.x;
        float inner=laneLayout.y, outer=1.0-laneLayout.z;
        float p=(u-inner)/max(.4,outer-inner)*laneLayout.x;
        float d=abs(fract(p+.5)-.5)*(outer-inner)/laneLayout.x;
        float lineWidth=clamp(fwidth(vMapUv.x),.002,.009);
        float divisions=step(.5,p)*step(p,laneLayout.x-.5)*(1.0-smoothstep(.007,.007+lineWidth,d))*step(mod(laneMetres,13.0),3.0);
        float leftEdge=1.0-smoothstep(.006,.006+lineWidth,abs(u-inner));
        float rightEdge=(1.0-smoothstep(.009,.009+lineWidth,abs(u-outer)))*mix(1.0,step(mod(laneMetres,52.0),39.0),step(.1,laneLayout.z));
        float shoulder=step(u,inner)+step(outer,u);
        diffuseColor.rgb*=mix(1.0,.73,min(1.0,shoulder));
        ink=max(max(leftEdge,rightEdge),divisions);
      }
      diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.80,0.80,0.75), ink*roadPaint*0.95);
      #endif`);
  };
  return material;
}

export class Region {
  static async create(base) {
    const region = new Region(base, await MapGen.generate(base));
    const files = ['roadside/manifest.json','buildings/manifest.json?v=0.5.20-maison','neighbor-regions.json','forest/manifest.json?v=0.5.18-region',
      'roofs/manifest.json?v=1.1','communes-detail.json?v=0.5.12','roadkit/manifest.json?v=0.5.15-bridge','traffic/manifest.json?v=1','bridges/manifest.json?v=1','parcels/manifest.json?v=1','hedges/manifest.json'];
    const [roadside,buildings,neighbors,forest,roofs,communes,roadKit,traffic,bridges,parcels,hedges] = await Promise.all(files.map(file => fetch(new URL('data/'+file,base))
      .then(response=>response.ok?response.json():null).catch(()=>null)));
    region.roadsideConfig = roadside;
    region.buildingsConfig = buildings;
    region.roofConfig = roofs;
    region.neighborConfig = neighbors;
    region.detailPlaces = communes || [];
    region.roadKitConfig=roadKit;
    region.trafficConfig=traffic;
    region.bridgeConfig=bridges;
    region.hedgeConfig=hedges;
    if(parcels?.version===1)region.parcelConfig=parcels;
    if(forest?.side*forest?.cell===region.size)region.forestConfig=forest;
    region.overviewTask = fetch(new URL('data/overview.bin', base)).then(response => {
      if (!response.ok) throw new Error('Aperçu régional indisponible.');
      return response.arrayBuffer();
    }).then(bytes => {region.overview = new DataView(bytes);}).catch(error => console.warn(error));
    region.landmarksTask=fetch(new URL('data/landmarks.json.gz?v=1',base)).then(response=>{
      if(!response.ok)throw Error('Catalogue des repères indisponible.');
      return new Response(response.body.pipeThrough(new DecompressionStream('gzip'))).json();
    }).then(data=>{
      if(data.version!==1)throw Error('Format de catalogue inconnu.');
      return region.landmarks=new Landmarks([...data.places.map(p=>p[0]==='n1270431356'?[...p.slice(0,4),'Mr.Bricolage Relais',...p.slice(5)]:p),...CIVIC_PLACES,...EXTRA_PLACES]);
    }).catch(error=>{console.warn(error.message);return null;});
    await Promise.all([region.landmarksTask,fetch(new URL('data/public-surfaces/manifest.json?v=1',base)).then(r=>r.ok?r.json():null).then(m=>{if(m?.version===1)region.publicSurfaceConfig=m;}).catch(()=>{})]);
    return region;
  }

  constructor(base, manifest) {
    this.config = manifest;
    this.safeStartup=safeStartup();
    this.osmWaterTiles = new Set(manifest.osmWaterTiles||[]);
    this.size = manifest.tileSize;
    this.base = base;
    this.tiles = new Map();
    this.pending = new Map();
    this.requests = new Map();
    this.sequence = 0;
    this.focus = '';
    this.targets = null;
    this.pins = new Set();
    this.scene = null;
    this.hasError = false;
    this.sceneryRevision = 0;
    this.buildingRevision = 0;
    this.hedgeRevision = 0;
    this.scenery = new RegionScenery(this);
    this.overviewLayer = null;
    this.worker = new Worker(new URL('worker.js?v=2.0-world-engine', base), { type: 'module' });
    this.worker.onmessage = ({data}) => {
      const request = this.requests.get(data.id);
      if (!request) return;
      this.requests.delete(data.id);
      if (data.error) request.reject(new Error(data.error));
      else request.resolve(data);
    };
    this.worker.onerror = event => {
      const error = new Error(event.message || 'Le Web Worker des routes n’a pas démarré.');
      for (const request of this.requests.values()) request.reject(error);
      this.requests.clear();
      this.hasError = true;
    };
  }

  attach(THREE, scene, terrainTexture, asphaltTexture, roadKitLoader) {
    this.THREE = THREE;
    this.scene = scene;
    if(!this.safeStartup){
      this.worldLighting=installWorldLighting(THREE,scene);
      this.atmosphere=attachWorldAtmosphere(THREE,scene,this.worldLighting,()=>typeof worldState!=='undefined'?worldState?.sky:null);
    }
    // The existing classic game script exposes the active car as a global lexical binding.
    if(!this.safeStartup)this.reflections=attachWorldReflections(THREE,scene,()=>typeof car!=='undefined'?car?.root:null,()=>this.buildingRevision);
    this.buildingLoader=roadKitLoader;
    const groundDetail=this.safeStartup?terrainTexture:photographicSurface(THREE,'grass-detail',terrainTexture,4);
    const asphaltPhoto=this.safeStartup?asphaltTexture:photographicSurface(THREE,'asphalt',asphaltTexture);
    this.terrainMaterial = new THREE.MeshStandardMaterial({map:groundDetail,vertexColors:true,roughness:.99});
    if(this.forestConfig)this.forestView = new RegionForest(THREE,scene,this);
    if(this.parcelConfig&&!this.safeStartup)this.cropView = new RegionCrops(THREE,scene,this);
    if(this.hedgeConfig)this.hedgeView=new RegionHedges(THREE,scene,this);
    this.roadMaterial = roadMaterial(THREE, asphaltPhoto,!this.safeStartup&&new URLSearchParams(location.search).get('worldengine')!=='0');
    this.siteAsphaltTexture=asphaltPhoto;
    this.bridgeMaterial=new THREE.MeshStandardMaterial({color:0xa5a29a,roughness:.88,side:THREE.DoubleSide});
    if((this.roadKitConfig||this.trafficConfig)&&roadKitLoader){
      this.roadKitView=new RoadKitModels(THREE,scene,this.base,roadKitLoader,()=>{
        for(const tile of this.tiles.values())this.addRoadKitModels(tile);
        if(this.focusPosition)this.roadKitView.update(...this.focusPosition);
      },Boolean(this.trafficConfig));
    }
    this.waterMaterial = new THREE.MeshStandardMaterial({color:0x557c86,roughness:.24,metalness:.12,envMapIntensity:.85,
      polygonOffset:true,polygonOffsetFactor:-1,polygonOffsetUnits:-1,side:THREE.DoubleSide});
    this.buildingMaterial=regionalBuildingMaterial(THREE);
    this.buildingView=new RegionBuildingDetails(THREE,scene,this);
    if(!this.safeStartup)this.contactShadows=new WorldContactShadows(THREE,scene,this);
    this.landmarkSigns=new LandmarkSigns(THREE,scene,this);
    this.quality=attachQuality(THREE,scene,this);this.quality.apply();
    if(!this.gps)this.gps=new GameGPS(this);
    for (const tile of this.tiles.values()) this.draw(tile);
  }

  request(x, z, lod, nearby=false) {
    const tileId = id(x, z);
    const outside = !Object.hasOwn(this.config.tiles, tileId);
    const boundary=this.neighborConfig?.edges[tileId];
    const remote = Boolean(this.neighborConfig?.tiles[tileId] && (outside || nearby&&(boundary||!this.config.tiles[tileId])));
    if (outside&&!remote) return Promise.resolve(null);
    const old = this.tiles.get(tileId);
    if (old && old.lod <= lod && (!remote||old.extension)) return Promise.resolve(old);
    if (this.pending.has(tileId)) return this.pending.get(tileId).then(tile => tile && tile.lod > lod ? this.request(x, z, lod) : tile);
    if (this.hasError) return Promise.reject(new Error('Le chargeur des routes est indisponible.'));
    const requestId = ++this.sequence;
    const pending = new Promise((resolve, reject) => {
      this.requests.set(requestId, {resolve, reject});
      const {grid, scale, tileSize} = this.config;
      const buildingConfig = lod <= 2 && this.buildingsConfig?.tiles[tileId] ? {pad:this.buildingsConfig.pad,scale:this.buildingsConfig.scale,
        worldAuto:new URLSearchParams(location.search).get('worldengine')!=='0',models:this.buildingsConfig.models?.[tileId]} : null;
      const hasRoadside=lod<=2&&Boolean(this.roadsideConfig?.tiles[tileId]);
      const hasHedges=lod<=2&&Boolean(this.hedgeConfig?.tiles[tileId]);
      const forestSide=this.forestConfig?.tiles[tileId]?this.forestConfig.side:0;
      const revised=this.config.refinedTiles?.includes(tileId);
      const hasWater=Boolean(this.config.waterTiles?.[tileId]);
      const osmWater=this.osmWaterTiles.has(tileId);
      const hasRoofs=Boolean(buildingConfig&&this.roofConfig?.tiles&&Object.hasOwn(this.roofConfig.tiles,tileId));
      const hasRoadKit=Boolean(this.roadKitConfig?.sizes[tileId]);
      const hasTraffic=lod<=2&&Boolean(this.trafficConfig?.tiles[tileId]);
      const hasBridges=Boolean(this.bridgeConfig?.tiles[tileId]);
      const ground=this.config.localGround?.[tileId];
      const parcels=this.parcelConfig?.tiles[tileId];
      const parcelTile=parcels&&{...parcels,cell:this.parcelConfig.cell};
      this.worker.postMessage({id: requestId, x, z, lod, config: {grid, scale, tileSize}, buildingConfig,hasRoadside,hasHedges,forestSide,remote,outside,boundary,revised,hasWater,osmWater,hasRoofs,hasRoadKit,hasTraffic,hasBridges,parcelTile,localGround:Boolean(ground?.asset),localRelief:ground?.relief});
    }).then(async data => {
      if(this.publicSurfaceConfig?.tiles[tileId]&&lod<=2){
        data.publicSurfaces=await fetch(new URL('data/public-surfaces/'+tileId+'.json?v=1',this.base)).then(r=>r.ok?r.json():null).catch(()=>null);
      }
      if (this.targets && !this.targets.has(tileId) && !this.pins.has(tileId)) return null;
      const tile = {x, z, lod, originX: x * this.size, originZ: z * this.size, ...data};
      tile.roadIndex = makeRoadIndex(data.roads, this.config);
      if(tile.buildings.length){
        tile.buildingIndex=indexBuildings(tile.buildings);
        this.buildingRevision++;
      }
      if(tile.bridges){
        tile.deckIndex=new Map(tile.bridges.spans.map(span=>{
          span.originX=tile.originX;
          span.originZ=tile.originZ;
          return [span.index,span];
        }));
      }
      if (old) this.remove(old);
      this.tiles.set(tileId, tile);
      if (this.scene) this.draw(tile);
      return tile;
    }).finally(() => this.pending.delete(tileId));
    this.pending.set(tileId, pending);
    return pending;
  }

  draw(tile) {
    const scene = this.scene, THREE = this.THREE;
    tile.meshes = [];
    let terrainMaterial = tile.forest && tile.terrain?.indices.length ?
      forestGroundMaterial(THREE,this.terrainMaterial,tile.forest,this.forestConfig.side,this.size) : this.terrainMaterial;
    if(tile.parcels&&tile.terrain?.indices.length)terrainMaterial=parcelGroundMaterial(THREE,terrainMaterial,tile.parcels,this.parcelConfig);
    const ground=this.config.localGround?.[id(tile.x,tile.z)];
    if(ground?.asset&&tile.lod<=2&&tile.terrain?.indices.length)terrainMaterial=localGroundMaterial(THREE,terrainMaterial,this.terrainMaterial,this.base,ground);
    if(!this.safeStartup)applyWorldGroundDetail(terrainMaterial);
    for (const [layer, material] of [[tile.terrain,terrainMaterial],[tile.water,this.waterMaterial],[tile.road,this.roadMaterial],
      [tile.bridges?.asphalt,this.roadMaterial]]) {
      if (!layer?.indices.length) continue;
      const mesh = new THREE.Mesh(geometry(THREE, layer), material);
      if(layer===tile.water)mesh.name=this.osmWaterTiles.has(id(tile.x,tile.z))?'Surfaces en eau OpenStreetMap':'Surfaces en eau IGN';
      if(layer===tile.bridges?.asphalt)mesh.name='Chaussées sur ouvrage';
      mesh.position.set(tile.originX, 0, tile.originZ);
      mesh.receiveShadow=true;
      mesh.matrixAutoUpdate = false;
      mesh.updateMatrix();
      scene.add(mesh);
      tile.meshes.push(mesh);
    }
    tile.buildingViews=[];
    for(const part of tile.buildingParts){
      if(!part.geometry.indices.length)continue;
      const mesh=new THREE.Mesh(geometry(THREE,part.geometry),this.buildingMaterial);
      mesh.name='Volumes bâtis régionaux';mesh.receiveShadow=true;
      mesh.position.set(tile.originX,0,tile.originZ);
      mesh.matrixAutoUpdate=false;
      mesh.updateMatrix();
      scene.add(mesh);
      tile.meshes.push(mesh);
      tile.buildingViews.push({x:part.x,z:part.z,mesh});
    }
    if(this.focusPosition)this.cullBuildings(tile,...this.focusPosition);
    tile.detailedRoots=[];
    for(const detail of tile.buildingDetails || []){
      const fallback=new THREE.Mesh(geometry(THREE,detail.geometry),this.buildingMaterial);
      fallback.position.set(tile.originX,0,tile.originZ);
      scene.add(fallback);
      tile.meshes.push(fallback);
      this.buildingLoader?.load(new URL(detail.asset,this.base).href,({scene:root})=>{
        if(this.tiles.get(id(tile.x,tile.z))!==tile){disposeBuildingModel(root);return;}
        root.position.set(detail.x,detail.y,detail.z);
        root.name='Bâtiment régional détaillé';
        root.userData.asset=detail.asset;
        scene.add(root);
        tile.detailedRoots.push(root);
        fallback.visible=false;
        if(detail.blocks?.length){
          (tile.modelBlocks ||= []).push(...detail.blocks);
          this.refreshRoadsideIndex(tile);
        }
      },undefined,error=>console.warn('Modèle de bâtiment',detail.asset,error));
    }
    tile.buildingDetails=null;
    if(tile.bridges?.faces?.length){
      const frame=new THREE.BufferGeometry();
      frame.setAttribute('position',new THREE.BufferAttribute(tile.bridges.frame,3));
      frame.setIndex(new THREE.BufferAttribute(tile.bridges.faces,1));
      frame.computeVertexNormals();
      const view=new THREE.Mesh(frame,this.bridgeMaterial);
      view.name='Tabliers et dessous de pont';
      view.position.set(tile.originX,0,tile.originZ);
      view.matrixAutoUpdate=false;view.updateMatrix();
      scene.add(view);tile.meshes.push(view);
    }
    if(tile.roadside||tile.traffic||(tile.lod<=2&&(tile.bridges||tile.roadKit))){
      const ground=(x,z)=>gridHeight(tile.elevation,this.config,x,z);
      const at=(x,z)=>this.nearest(x+tile.originX,z+tile.originZ,36,true);
      const height=renderedHeight(tile.terrain,this.config,tile.lod,ground);
      tile.roadKitHeight=height;
      const roadAt=(x,z)=>{
        const road=at(x,z);
        return road.point?{...road,point:{x:road.point.x-tile.originX,z:road.point.z-tile.originZ}}:road;
      };
      const baseRails=[...(tile.roadside?.rails||[]),...(tile.roadKit?.rails||[])];
      const rails=tile.bridges ? baseRails.filter(([ax,az,bx,bz])=>{
        const x=(ax+bx)*.5,z=(az+bz)*.5,dx=bx-ax,dz=bz-az,len=Math.hypot(dx,dz);
        return !tile.bridges.spans.some(span=>{
          const t=((x-span.ax)*span.dx+(z-span.az)*span.dz)/span.length;
          if(t<0||t>1||Math.abs((dx*span.dx+dz*span.dz)/len)<.85)return false;
          const gap=Math.abs((x-span.ax)*span.dz-(z-span.az)*span.dx)-span.width*.5;
          return gap>-.75&&gap<1.75&&bridgeOffset(span.offsets,t)>.5;
        });
      }) : baseRails;
      const data={rails:[...rails,...(tile.bridges?.rails||[])],pillars:tile.bridges?.pillars,
        signs:uniquePanels([...(tile.roadside?.signs||[]),...(tile.roadKit?.signs||[]),...(tile.traffic?.panels||[])])};
      const {meshes,blocks}=roadsideMeshes(THREE,data,height,tile.lod,roadAt,tile.roadKit?.joints);
      const zebras=zebraMesh(THREE,tile.roadKit?.zebras,height);
      if(zebras)meshes.push(zebras);
      tile.roadsideBlocks=blocks;
      tile.roadsideIndex=indexRoadside(blocks,tile.originX,tile.originZ);
      for(const mesh of meshes){
        mesh.position.set(tile.originX,0,tile.originZ);
        mesh.matrixAutoUpdate=false;
        mesh.updateMatrix();
        scene.add(mesh);
        tile.meshes.push(mesh);
      }
      this.addRoadKitModels(tile);
    }
    if(tile.hedges.length){
      tile.hedgeIndex=indexRoadside(tile.hedges,tile.originX,tile.originZ);
      this.hedgeRevision++;
      this.sceneryRevision++;
    }
    tile.hedges=null;
    if(tile.roadsideIndex||tile.buildings.length||tile.bridges)this.sceneryRevision++;
    if(tile.lod<=2){const sidewalk=sidewalkLayer(THREE,tile,this.config);if(sidewalk){scene.add(sidewalk);tile.meshes.push(sidewalk);}}
    addCarrefour(this,tile,this.siteAsphaltTexture);
    addCivic(this,tile,this.siteAsphaltTexture);
    addRegionalRealism(this,tile);
    drawPublicSurfaces(this,tile);
    addSgb(this,tile,this.siteAsphaltTexture);
    if(tile.carrefourBlocks?.length||tile.civicBlocks?.length||tile.sgbBlocks?.length||tile.regionalRealismBlocks?.length)this.refreshRoadsideIndex(tile);
    tile.terrain = tile.road = tile.buildingParts = tile.water = null;
    if(tile.bridges)tile.bridges.asphalt=tile.bridges.frame=tile.bridges.faces=null;
  }

  remove(tile) {
    this.roadKitView?.remove(tile);
    for(const root of tile.detailedRoots || [])disposeBuildingModel(root);
    if(tile.buildingIndex)this.buildingRevision++;
    if(tile.hedgeIndex)this.hedgeRevision++;
    if(tile.roadsideIndex||tile.hedgeIndex||tile.buildings.length)this.sceneryRevision++;
    for (const mesh of tile.meshes || []) {
      mesh.removeFromParent();
      mesh.geometry.dispose();
      const {forestTexture,parcelTexture,localGroundTexture,gardenTextures}=mesh.material.userData;
      if(forestTexture||parcelTexture||localGroundTexture){
        forestTexture?.dispose();
        parcelTexture?.dispose();
        localGroundTexture?.dispose();
        gardenTextures?.forEach(texture=>texture.dispose());
        mesh.material.dispose();
      }
      if(mesh.material.userData.localRoadside){
        mesh.material.map?.dispose();
        mesh.material.dispose();
        mesh.dispose?.();
      }
    }
  }

  update(x, z, force = false) {
    this.focusPosition=[x,z];
    this.roadKitView?.update(x,z);
    this.forestView?.update(x,z);
    this.cropView?.update(x,z);
    this.buildingView?.update(x,z);
    this.contactShadows?.update(x,z);
    this.landmarkSigns?.update(x,z);
    this.hedgeView?.update(x,z);
    const buildingFocus=id(Math.floor(x/120),Math.floor(z/120));
    if(force||buildingFocus!==this.buildingFocus){
      this.buildingFocus=buildingFocus;
      for(const tile of this.tiles.values())this.cullBuildings(tile,x,z);
    }
    const i = Math.floor(x / this.size), j = Math.floor(z / this.size);
    const within = (position, cell) => position - cell * this.size < 1600 ? -1 : (cell + 1) * this.size - position < 1600 ? 1 : 0;
    const edgeX = within(x, i), edgeZ = within(z, j);
    const key = `${id(i, j)}:${edgeX}:${edgeZ}`;
    if (key === this.focus && !force) return;
    this.focus = key;
    const priorities = [];
    const radius=this.safeStartup?1:2;
    for (let dz = -radius; dz <= radius; dz++) {
      for (let dx = -radius; dx <= radius; dx++){
        if(this.safeStartup&&(dx!==0&&dx!==edgeX||dz!==0&&dz!==edgeZ))continue;
        priorities.push([Math.max(Math.abs(dx), Math.abs(dz)), dx, dz]);
      }
    }
    priorities.sort((a, b) => a[0] - b[0]);
    this.targets = new Set(priorities.map(([,dx,dz]) => id(i + dx, j + dz)));
    for (const [distance, dx, dz] of priorities) {
      const nearEdge = (dx === 0 || dx === edgeX) && (dz === 0 || dz === edgeZ);
      const tileId=id(i+dx,j+dz);
      if(distance>0&&!nearEdge&&!Object.hasOwn(this.config.tiles,tileId))continue;
      this.request(i + dx, j + dz, nearEdge ? 1 : [1, 2, 4][distance],nearEdge).catch(error => console.warn(error.message));
    }
    for (const [tileId, tile] of this.tiles) {
      if (this.targets.has(tileId) || this.pins.has(tileId)) continue;
      this.remove(tile);
      this.tiles.delete(tileId);
    }
  }

  cullBuildings(tile,x,z) {
    for(const part of tile.buildingViews||[]){
      const range=this.quality?.budget.buildings??BUILDING_RANGE;
      const distance=(part.x-x)**2+(part.z-z)**2;
      part.mesh.visible=distance<=(range+(part.mesh.visible?90:0))**2;
      part.mesh.castShadow=distance<=380**2;
    }
  }

  addRoadKitModels(tile) {
    if(!tile.roadKitHeight||!this.roadKitView)return;
    const at=(x,z)=>this.nearest(x+tile.originX,z+tile.originZ,36,true);
    const blocks=this.roadKitView.add(tile,tile.roadKitHeight,at);
    if(blocks.length){tile.roadKitBlocks=blocks;this.refreshRoadsideIndex(tile);}
  }

  refreshRoadsideIndex(tile) {
    tile.roadsideIndex=indexRoadside([...(tile.roadsideBlocks||[]),...(tile.roadKitBlocks||[]),...(tile.modelBlocks||[]),...(tile.carrefourBlocks||[]),...(tile.civicBlocks||[]),...(tile.regionalRealismBlocks||[]),...(tile.sgbBlocks||[])],tile.originX,tile.originZ);
    this.sceneryRevision++;
  }

  async preload(x, z) {
    const i = Math.floor(x / this.size), j = Math.floor(z / this.size);
    const neighbors = [[i - 1,j], [i + 1,j], [i,j - 1], [i,j + 1]];
    this.pins = new Set([[i,j], ...neighbors].map(([a,b]) => id(a,b)));
    try {
      const data = await this.request(i, j, 1,true);
      if (!data) throw new Error('Ce secteur est hors de la région.');
      if(!data.remote&&!this.safeStartup)await Promise.all(neighbors.filter(([a,b])=>Object.hasOwn(this.config.tiles,id(a,b))).map(([a,b]) => this.request(a,b,2)));
    } finally { this.pins.clear(); }
  }

  hasTile(x, z) {
    const key=id(Math.floor(x/this.size),Math.floor(z/this.size));
    return Object.hasOwn(this.config.tiles,key) || this.tiles.has(key);
  }

  height(x, z) {
    const i = Math.floor(x / this.size), j = Math.floor(z / this.size);
    let tile = this.tiles.get(id(i, j));
    if (!tile) {
      for (const [a, b] of [[i - 1,j], [i + 1,j], [i,j - 1], [i,j + 1]]) {
        tile = this.tiles.get(id(a, b));
        if (tile) break;
      }
    }
    if(!tile)return 180;
    const dx=x-tile.originX,dz=z-tile.originZ;
    const ground=localGridHeight(tile.detail,dx,dz) ?? gridHeight(tile.elevation,this.config,dx,dz);
    return Math.max(ground,tile.sidewalkAt?.(dx,dz)??ground);
  }

  eachRoad(x, z, radius, visit) {
    const scale = this.config.scale;
    for (let j = Math.floor((z-radius)/this.size); j <= Math.floor((z+radius)/this.size); j++) {
      for (let i = Math.floor((x-radius)/this.size); i <= Math.floor((x+radius)/this.size); i++) {
        const tile = this.tiles.get(id(i,j));
        if (!tile) continue;
        const data = tile.roads, tx = tile.originX, tz = tile.originZ;
        for (const k of roadOffsets(tile, x-tx, z-tz, radius)) {
          visit(tx + data[k]/scale, tz + data[k+1]/scale, tx + data[k+2]/scale, tz + data[k+3]/scale, data[k+4],tile,k/5);
        }
      }
    }
  }

  nearbyBuildings(x,z,radius) {
    const result=[];
    const border=160;
    for(let j=Math.floor((z-radius-border)/this.size);j<=Math.floor((z+radius+border)/this.size);j++){
      for(let i=Math.floor((x-radius-border)/this.size);i<=Math.floor((x+radius+border)/this.size);i++){
        queryBuildings(this.tiles.get(id(i,j))?.buildingIndex,x,z,radius,result);
      }
    }
    return result;
  }

  nearbyRoadside(x,z,radius) {
    return this.nearbyIndexedRoadside('roadsideIndex',x,z,radius).concat(this.nearbyHedges(x,z,radius));
  }

  nearbyHedges(x,z,radius) {
    return this.nearbyIndexedRoadside('hedgeIndex',x,z,radius);
  }

  nearbyIndexedRoadside(layer,x,z,radius) {
    const result=[];
    const margin=radius+8;
    for(let j=Math.floor((z-margin)/this.size);j<=Math.floor((z+margin)/this.size);j++){
      for(let i=Math.floor((x-margin)/this.size);i<=Math.floor((x+margin)/this.size);i++){
        const index=this.tiles.get(id(i,j))?.[layer];
        if(index)queryRoadside(index,x,z,radius,result);
      }
    }
    return result;
  }

  nearbyDecks(x,z,radius) {
    const result=[], margin=radius+16;
    for(let j=Math.floor((z-margin)/this.size);j<=Math.floor((z+margin)/this.size);j++){
      for(let i=Math.floor((x-margin)/this.size);i<=Math.floor((x+margin)/this.size);i++){
        const tile=this.tiles.get(id(i,j));
        if(!tile?.deckIndex)continue;
        const lx=x-tile.originX,lz=z-tile.originZ;
        for(const span of tile.deckIndex.values()){
          const reach=radius+span.width*.5+1;
          if(lx>=Math.min(span.ax,span.bx)-reach&&lx<=Math.max(span.ax,span.bx)+reach&&
            lz>=Math.min(span.az,span.bz)-reach&&lz<=Math.max(span.az,span.bz)+reach)result.push(span);
        }
      }
    }
    return result;
  }

  roadHeight(tile,index,t,x,z) {
    const span=tile.deckIndex?.get(index);
    return this.height(x,z)+(span?bridgeOffset(span.offsets,t):0);
  }

  deckHeightAt(x,z,yaw,referenceY=Infinity) {
    let closest=Infinity, result;
    for(const span of this.nearbyDecks(x,z,2)){
      if(yaw!==undefined&&Math.abs(span.dx*Math.sin(yaw)+span.dz*Math.cos(yaw))<.82)continue;
      const lx=x-span.originX-span.ax,lz=z-span.originZ-span.az;
      const t=(lx*span.dx+lz*span.dz)/span.length;
      if(t<0||t>1)continue;
      const gap=Math.abs(lx*span.dz-lz*span.dx);
      if(gap>span.width*.5||gap>=closest)continue;
      const y=this.height(x,z)+bridgeOffset(span.offsets,t);
      if(y>referenceY)continue;
      result=y;
      closest=gap;
    }
    return result;
  }

  nearest(x, z, radius = 60, drivable = false) {
    let best = Infinity, match = {gap: Infinity, point: null, yaw: 0, surface: 'grass'};
    this.eachRoad(x, z, radius, (ax, az, bx, bz, meta,tile,index) => {
      const kind = meta & 255;
      if (drivable && (kind > 7 || ((meta >>> 24) & 4))) return;
      const dx = bx - ax, dz = bz - az;
      const factor = Math.max(0, Math.min(1, ((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz)));
      const px = ax + dx * factor, pz = az + dz * factor;
      const distance = Math.hypot(x - px, z - pz);
      const gap = distance - roadWidth(meta) * .5;
      if (gap >= best || distance > radius * 1.5) return;
      best = gap;
      match = {gap,point:{x:px,z:pz},yaw:Math.atan2(dx,dz),surface:STATES[(meta>>>16)&255]||'asphalt',
        kind,width:roadWidth(meta),deck:tile.deckIndex?.get(index),factor};
    });
    if(!drivable&&match.gap>0&&(carrefourPaved(x,z)||civicPaved(x,z)||sgbPaved(x,z)||mappedPaved(this.tiles.get(id(Math.floor(x/this.size),Math.floor(z/this.size))),x,z)))return {...match,gap:-.05,surface:'asphalt'};
    return match;
  }

  chooseSpawn(x, z, toward) {
    let road = this.nearest(x, z, 170, true);
    if (!road.point) road = this.nearest(x, z, 950, true);
    if (!road.point) throw new Error('Aucune route carrossable trouvée près de ce repère.');
    const {x:px,z:pz}=road.point;
    const y=this.height(px,pz)+(road.deck?bridgeOffset(road.deck.offsets,road.factor):0);
    let angle=road.yaw;
    if(toward&&Math.sin(angle)*(toward[0]-px)+Math.cos(angle)*(toward[1]-pz)<0)angle+=Math.PI;
    return {x:px,z:pz,y,angle};
  }

  radar(ctx, player) {
    const zoom = .172, x = q => 90 + (q - player.x) * zoom, y = q => 60 - (q - player.z) * zoom;
    ctx.clearRect(0, 0, 180, 120);
    ctx.save();ctx.beginPath();ctx.rect(0,0,180,120);ctx.clip();
    for (const major of [false, true]) {
      ctx.beginPath();
      this.eachRoad(player.x, player.z, 614, (ax, az, bx, bz, meta) => {
        if (((meta & 255) < 4) !== major) return;
        ctx.moveTo(x(ax), y(az)); ctx.lineTo(x(bx), y(bz));
      });
      ctx.strokeStyle = major ? '#f4c779' : '#8493a4';
      ctx.lineWidth = major ? 2.1 : 1.35;
      ctx.stroke();
    }
    ctx.restore();
    this.landmarks?.radar(ctx,player,x,y);
    this.gps?.paint(ctx,x,y,player,true);
  }

  atlas(canvas, player, home, landmark) {
    const ctx = canvas.getContext('2d'), {width, height} = canvas;
    const seeNeighbors=Boolean(this.tiles.get(id(Math.floor(player.x/this.size),Math.floor(player.z/this.size)))?.remote);
    if(seeNeighbors!==this.atlasNeighbors){this.overviewLayer=null;this.atlasNeighbors=seeNeighbors;}
    const neighbors=seeNeighbors?this.neighborConfig.outlines:[];
    const [left, bottom, right, top] = neighbors.reduce((a,b)=>[Math.min(a[0],b.bounds[0]),Math.min(a[1],b.bounds[1]),Math.max(a[2],b.bounds[2]),Math.max(a[3],b.bounds[3])],this.config.bounds);
    const scale = Math.min((width-30)/(right-left), (height-30)/(top-bottom));
    const x = n => width/2+(n-(left+right)/2)*scale, z = n => height/2-(n-(bottom+top)/2)*scale;
    if (!this.overviewLayer || (!this.overviewDrawn && this.overview)) {
      const photo = document.createElement('canvas');photo.width=width;photo.height=height;
      const map=photo.getContext('2d');map.fillStyle='#141e22';map.fillRect(0,0,width,height);
      for(const region of neighbors){
        map.fillStyle='#273831';map.strokeStyle='#637d6e';map.lineWidth=.85;
        for(const outline of region.rings){
          map.beginPath();outline.forEach(([px,pz],i)=>i?map.lineTo(x(px),z(pz)):map.moveTo(x(px),z(pz)));
          map.closePath();map.fill();map.stroke();
        }
      }
      map.fillStyle='#304235';map.strokeStyle='#78937e';map.lineWidth=1;
      for (const outline of this.config.outline) {
        map.beginPath();outline.forEach(([px,pz],i) => i ? map.lineTo(x(px),z(pz)) : map.moveTo(x(px),z(pz)));
        map.closePath();map.fill();map.stroke();
      }
      if (this.overview) {
        const routes=this.overview;
        for (let klass=2;klass>=0;klass--) {
          map.beginPath();
          for (let i=0;i<routes.byteLength;i+=17) {
            if (routes.getUint8(i+16)!==klass) continue;
            map.moveTo(x(routes.getInt32(i,true)), z(routes.getInt32(i+4,true)));
            map.lineTo(x(routes.getInt32(i+8,true)), z(routes.getInt32(i+12,true)));
          }
          map.lineWidth=klass===0?1.26:.72;map.strokeStyle=['#f3ab61','#dfce92','#b0ae86'][klass];map.stroke();
        }
        this.overviewDrawn = true;
      }
      this.overviewLayer = photo;
    }
    ctx.drawImage(this.overviewLayer,0,0);
    ctx.font='11px system-ui';
    const detail=this.config.detailSector?.bounds;
    const quick=this.detailPlaces.filter(city=>['Chalon-sur-Saône','Louhans-Châteaurenaud'].includes(city.name));
    const cities=seeNeighbors?[this.config.cities[0],...this.neighborConfig.cities]:[...this.config.cities,...quick];
    if(detail&&!seeNeighbors){
      const [a,b,c,d]=detail;
      ctx.save();ctx.strokeStyle='#92d9cb';ctx.setLineDash([4,4]);
      ctx.strokeRect(x(a),z(d),x(c)-x(a),z(b)-z(d));ctx.restore();
    }
    if(seeNeighbors){
      ctx.beginPath();this.eachRoad(player.x,player.z,6500,(a,b,c,d,meta)=>{
        if((meta&255)>3)return;ctx.moveTo(x(a),z(b));ctx.lineTo(x(c),z(d));
      });ctx.lineWidth=.9;ctx.strokeStyle='#d7b778';ctx.stroke();
    }
    for (const city of cities) {
      ctx.fillStyle='#fff2ce';ctx.beginPath();ctx.arc(x(city.x),z(city.z),2.5,0,Math.PI*2);ctx.fill();
      ctx.strokeStyle='#202920';ctx.lineWidth=3;ctx.strokeText(city.name,x(city.x)+5,z(city.z)-4);
      ctx.fillText(city.name,x(city.x)+5,z(city.z)-4);
    }
    if(home){
      ctx.fillStyle='#ffc577';ctx.fillRect(x(home.x)-3,z(home.z)-3,7,7);
      ctx.strokeStyle='#202920';ctx.lineWidth=3;ctx.strokeText('Mon repère',x(home.x)+6,z(home.z)+15);
      ctx.fillText('Mon repère',x(home.x)+6,z(home.z)+15);
    }
    if(landmark){
      const px=x(landmark.x),pz=z(landmark.z);
      ctx.fillStyle=LANDMARK_TYPES[landmark.type][1];ctx.strokeStyle='#141e22';ctx.lineWidth=3;
      ctx.beginPath();ctx.arc(px,pz,5,0,Math.PI*2);ctx.stroke();ctx.fill();
      ctx.textAlign=px>width/2?'right':'left';
      const labelX=px+(px>width/2?-9:9);
      ctx.strokeText(landmark.name,labelX,pz+16,width/2-20);
      ctx.fillText(landmark.name,labelX,pz+16,width/2-20);
      ctx.textAlign='start';
    }
    this.gps?.paint(ctx,x,z,player);
    ctx.fillStyle='#57e8e5';ctx.beginPath();ctx.arc(x(player.x),z(player.z),5,0,Math.PI*2);ctx.fill();
    ctx.fillStyle='#b9cac3';ctx.fillText('N ↑',width-38,24);
    ctx.strokeStyle='#c1d3c7';ctx.lineWidth=1.5;ctx.beginPath();ctx.moveTo(18,height-22);ctx.lineTo(18+50000*scale,height-22);ctx.stroke();
    ctx.fillText('50 km',18,height-28);
  }
}
