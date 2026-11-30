// Shared deterministic roof geometry.
export function makeProfile(b,mode='auto'){
  if(b.type>1||b.rings.length!==1||b.polygon.length!==8||b.h<3||b.h>18)return null;
  let p=Array.from({length:4},(_,i)=>[b.polygon[2*i],b.polygon[2*i+1]]);
  const area=p.reduce((s,a,i)=>s+a[0]*p[(i+1)%4][1]-a[1]*p[(i+1)%4][0],0);
  if(Math.abs(area)<12)return null;
  if(area>0)p.reverse();
  const lengths=p.map((a,i)=>Math.hypot(a[0]-p[(i+1)%4][0],a[1]-p[(i+1)%4][1]));
  for(let i=0;i<4;i++){const a=p[i],q=p[(i+1)%4],r=p[(i+2)%4];if(lengths[i]<3||Math.abs((q[0]-a[0])*(r[0]-q[0])+(q[1]-a[1])*(r[1]-q[1]))>lengths[i]*lengths[(i+1)%4]*.12)return null;}
  if(Math.abs(lengths[0]-lengths[2])>Math.max(.5,lengths[0]*.1)||Math.abs(lengths[1]-lengths[3])>Math.max(.5,lengths[1]*.1))return null;
  if(lengths[0]<lengths[1])p.push(p.shift());
  const long=Math.hypot(p[0][0]-p[1][0],p[0][1]-p[1][1]),short=Math.hypot(p[1][0]-p[2][0],p[1][1]-p[2][1]);
  if(short>18||long>50)return null;
  const peak=b.h-.35,rise=Math.min(3.2,peak*.36,Math.max(.65,b.roof||short*.28)),eave=peak-rise;
  if(eave<2.1)return null;
  const mid=(a,c)=>[(a[0]+c[0])/2,(a[1]+c[1])/2];
  const l=mid(p[0],p[3]),r=mid(p[1],p[2]);
  const hip=mode==='hip'||(mode==='auto'&&Number(b.id.slice(-5))%3===0);
  const inset=hip?Math.min(short*.45,long*.35)/long:0;
  const u=[l[0]+(r[0]-l[0])*inset,l[1]+(r[1]-l[1])*inset],v=[r[0]+(l[0]-r[0])*inset,r[1]+(l[1]-r[1])*inset];
  const pts=[...p.map(a=>[...a,eave]),[...u,peak],[...v,peak]];
  const faces=[0,1,5,0,5,4,3,4,5,3,5,2];
  const walls=hip?[0,1,1,2,2,3,3,0]:[0,1,1,5,5,2,2,3,3,4,4,0];
  if(hip)faces.push(0,4,3,1,2,5);
  return [0,pts.flatMap(a=>[Math.round(a[0]*1000),Math.round(a[1]*1000),Math.round(a[2]*100)]),faces,walls];
}
export const GENERATION_VERSION='1.1';
