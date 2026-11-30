// Visual-only architectural finishing helpers. Preserve measured roof geometry.
export function wallTop(b,x,z){
 const fallback=b.y+b.h-(b.roofRise||0),p=b.roofProfile;
 if(!p||!Array.isArray(p[1])||!Array.isArray(p[3])||!Number.isFinite(b.roofBase))return fallback;
 const coords=p[1],walls=p[3];let nearest=Infinity,top=fallback;
 for(let i=0;i+1<walls.length;i+=2){
  const a=walls[i]*3,c=walls[i+1]*3,ax=coords[a]*.001,az=coords[a+1]*.001,dx=coords[c]*.001-ax,dz=coords[c+1]*.001-az;
  const length=dx*dx+dz*dz;if(!Number.isFinite(length)||length<1e-8)continue;
  const t=Math.max(0,Math.min(1,((x-ax)*dx+(z-az)*dz)/length));
  const dist=(x-ax-t*dx)**2+(z-az-t*dz)**2;
  const y=b.roofBase+(coords[a+2]+t*(coords[c+2]-coords[a+2]))*.01;
  if(dist<nearest-1e-8&&Number.isFinite(y)){nearest=dist;top=y;}else if(Math.abs(dist-nearest)<1e-8&&Number.isFinite(y)){top=Math.min(top,y);}
 }
 return top;
}
export function finishingStyle(family,seed){
 const old=family==='stone'||family==='brick'||family==='bresse',urban=family==='urban',modern=family==='modern';
 return {old,urban,modern,base:old?.38:urban?.30:.20,trim:old?0xd4c4a6:modern?0xe2e1d9:0xd5d4cb,
  frame:old?[0xc8c0aa,0xe5ded0,0x89928d][seed%3]:[0xf5f2e9,0xc0c5c6,0x5d6668][seed%3],
  shutter:[0x738b78,0xa59c82,0x838d9f,0x6d6a64][seed%4],door:[0x97856d,0x646e6b,0x5f5548,0xb6b0a2][seed%4]};
}
