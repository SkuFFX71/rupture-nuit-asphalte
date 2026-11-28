import earcut from './vendor/earcut.js';

export function buildWaterMesh(patches, scale, height) {
  const positions=[], normals=[], colors=[], uv=[], indices=[];
  for(const polygon of patches){
    const points=[], holes=[];
    for(const [i,ring] of polygon.entries()){
      if(i)holes.push(points.length/2);
      for(const [x,z] of ring)points.push(x/scale,z/scale);
    }
    const faces=earcut(points,holes,2);
    if(!faces.length)continue;
    const start=positions.length/3;
    for(let i=0;i<points.length;i+=2){
      const x=points[i],z=points[i+1];
      positions.push(x,height(x,z)+.036,z);
      normals.push(0,1,0);colors.push(1,1,1);uv.push(x/50,z/50);
    }
    for(let i=0;i<faces.length;i+=3)indices.push(start+faces[i],start+faces[i+2],start+faces[i+1]);
  }
  return {positions:new Float32Array(positions),normals:new Float32Array(normals),colors:new Float32Array(colors),
    uv:new Float32Array(uv),indices:new Uint32Array(indices)};
}
