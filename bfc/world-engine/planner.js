// World Engine V0.4 – batch planning, deduplication and IGN acquisition.
export function planTiles(centers,radius,size,available){
 if(!Number.isFinite(radius)||radius<1||radius>6000||!Number.isFinite(size)||size<=0)throw Error('Rayon ou taille invalide');
 const byKey=new Map();
 for(const c of centers){if(!Number.isFinite(c.x)||!Number.isFinite(c.z))throw Error('Centre invalide');
 for(let z=Math.floor((c.z-radius)/size);z<=Math.floor((c.z+radius)/size);z++)for(let x=Math.floor((c.x-radius)/size);x<=Math.floor((c.x+radius)/size);x++){
 const k=x+'_'+z;if(!Object.hasOwn(available,k)||!available[k])continue;
 const dx=Math.max(x*size-c.x,0,c.x-(x+1)*size),dz=Math.max(z*size-c.z,0,c.z-(z+1)*size);
 if(dx*dx+dz*dz>radius*radius)continue;
 if(!byKey.has(k))byKey.set(k,{key:k,x,z,centers:[]});byKey.get(k).centers.push(c);
 }}
 return [...byKey.values()].sort((a,b)=>a.z-b.z||a.x-b.x);
}
export function inZone(b,centers,radius){return centers.some(c=>(b.x-c.x)**2+(b.z-c.z)**2<=radius**2)}
export function coverage(tile,config,roofs,buildingManifest){
 const g=config.localGround?.[tile.key];
 return {key:tile.key,footprints:buildingManifest.tiles[tile.key]||0,roofProfiles:roofs.tiles?.[tile.key]??0,relief:!!g?.relief,ortho:!!g?.asset};
}
export function sourcePlan(centers,radius,origin){
 if(radius<1||radius>6000)throw Error('Rayon invalide');
 const layers=[['mnt','IGNF_LIDAR-HD_MNT_ELEVATION.ELEVATIONGRIDCOVERAGE.LAMB93','image/tiff',4],['ortho','ORTHOIMAGERY.ORTHOPHOTOS','image/jpeg',2]];
 const jobs=new Map(),chunk=1024;
 for(const c of centers){const minx=Math.floor((origin[0]+c.x-radius)/chunk)*chunk,minz=Math.floor((origin[1]+c.z-radius)/chunk)*chunk,maxx=origin[0]+c.x+radius,maxz=origin[1]+c.z+radius;
 for(let z=minz;z<maxz;z+=chunk)for(let x=minx;x<maxx;x+=chunk)for(const [kind,layer,format,step] of layers){
 const key=kind+'_'+x+'_'+z;if(jobs.has(key))continue;
 const bbox=[x,z,x+chunk,z+chunk],width=chunk/step;const q={SERVICE:'WMS',VERSION:'1.3.0',REQUEST:'GetMap',LAYERS:layer,CRS:'EPSG:2154',STYLES:'',FORMAT:format,BBOX:bbox.join(','),WIDTH:width,HEIGHT:width};
 jobs.set(key,{key,kind,layer,bbox,width,height:width,step,format,url:'https://data.geopf.fr/wms-r?'+Object.entries(q).map(([k,v])=>k+'='+encodeURIComponent(v)).join('&')});
 }}
 return {version:1,crs:'EPSG:2154',license:'Licence Ouverte 2.0 – IGN',centers,radius,jobs:[...jobs.values()]};
}
