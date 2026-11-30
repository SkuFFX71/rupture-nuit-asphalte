// Smooth small changes of surface orientation in scanned roofs without altering positions.
export function roofNormals(points,faces,threshold=.93){
 const facets=[],adj=Array.from({length:points.length},()=>[]);
 for(let i=0;i<faces.length;i+=3){
  const ids=faces.slice(i,i+3),[a,b,c]=ids.map(j=>points[j]);
  if(!a||!b||!c){facets.push(null);continue;}
  const u=b.map((v,j)=>v-a[j]),v=c.map((v,j)=>v-a[j]);
  const n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
  if(n[1]<0)for(let j=0;j<3;j++)n[j]*=-1;
  const area=Math.hypot(...n);if(area<1e-8){facets.push(null);continue;}
  const facet={ids,n:n.map(x=>x/area),weight:Math.sqrt(area)};facets.push(facet);
  for(const id of ids)adj[id].push(facet);
 }
 return facets.map(f=>f?f.ids.map(id=>{
  const sum=[0,0,0];for(const g of adj[id]){
   if(f.n.reduce((s,n,i)=>s+n*g.n[i],0)<threshold)continue;
   for(let j=0;j<3;j++)sum[j]+=g.n[j]*g.weight;
  }
  const length=Math.hypot(...sum);return length>1e-8?sum.map(x=>x/length):f.n;
 }):null);
}
