// Sample the terrain triangles used by the render worker, including the LOD border fans.
export function renderedHeight(terrain, config, lod, fallback) {
  if(!terrain?.indices.length)return fallback;
  const {positions,indices}=terrain;
  const spacing=config.tileSize/config.grid*lod,side=Math.ceil(config.grid/lod);
  const bins=Array.from({length:side**2},()=>[]);
  const cell=p=>Math.max(0,Math.min(side-1,Math.floor(p/spacing)));
  for(let i=0;i<indices.length;i+=3){
    const a=indices[i]*3,b=indices[i+1]*3,c=indices[i+2]*3;
    const x=cell((positions[a]+positions[b]+positions[c])/3),z=cell((positions[a+2]+positions[b+2]+positions[c+2])/3);
    bins[z*side+x].push([a,b,c]);
  }
  return (x,z)=>{
    if(x<0||z<0||x>config.tileSize||z>config.tileSize)return fallback(x,z);
    const parts=bins[cell(z)*side+cell(x)];
    for(const [a,b,c] of parts){
      const abx=positions[b]-positions[a],abz=positions[b+2]-positions[a+2];
      const acx=positions[c]-positions[a],acz=positions[c+2]-positions[a+2];
      const px=x-positions[a],pz=z-positions[a+2];
      const cross=abx*acz-abz*acx;
      if(Math.abs(cross)<.000001)continue;
      const u=(px*acz-pz*acx)/cross,v=(abx*pz-abz*px)/cross;
      if(u>=-1e-6&&v>=-1e-6&&u+v<=1.000001)return positions[a+1]*(1-u-v)+positions[b+1]*u+positions[c+1]*v;
    }
    return fallback(x,z);
  };
}

export function zebraMesh(THREE, stripes, height) {
  if(!stripes?.length)return null;
  const points=[],indices=[];
  for(const ring of stripes){
    const start=points.length/3;
    for(const [x,z] of ring)points.push(x,height(x,z)+.105,z);
    indices.push(start,start+1,start+2,start,start+2,start+3);
  }
  const geometry=new THREE.BufferGeometry();
  geometry.setAttribute('position',new THREE.Float32BufferAttribute(points,3));geometry.setIndex(indices);geometry.computeVertexNormals();
  const material=new THREE.MeshStandardMaterial({color:0xb9baba,roughness:.85,side:THREE.DoubleSide,
    polygonOffset:true,polygonOffsetFactor:-3,polygonOffsetUnits:-3});
  material.userData.localRoadside=true;
  const result=new THREE.Mesh(geometry,material);result.name='Zébras de divergence';
  return result;
}
