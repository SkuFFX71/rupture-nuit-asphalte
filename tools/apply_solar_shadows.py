"""Integrate the existing daylight correction and local real-time shadows in BFC.
Run from the root with Python 3; abort before writing on changed anchors.
"""
from pathlib import Path
import re
from apply_camera_lighting import EDITS

path=Path(__file__).resolve().parents[1]/"bfc"/"index.html"
raw=path.read_bytes()
source=raw.decode("utf-8").replace("\r\n","\n")
def replace_exact(before,after,expected=1):
    global source
    count=source.count(before)
    if count!=expected:
        raise SystemExit(f"Anchor mismatch {count}/{expected}: {before[:100]}")
    source=source.replace(before,after)

# Apply only lighting changes, not unrelated driving/camera changes.
for before,after,count in EDITS[5:]:
    if before.startswith("renderer.render"):
        continue # Exposure is handled consistently by the render wrapper below.
    replace_exact(before,after,count)

for constructor in ("new THREE.DirectionalLight(0xffefda, 2.45)","new THREE.DirectionalLight(0xffefda,2.45)"):
    replace_exact(constructor,"(()=>{const l="+constructor+";l.userData.ruptureSolar=true;return l;})()")

# Render wrapper keeps the solar disc and light direction aligned while centering
# the limited shadow map around the active camera. It preserves interior lighting.
hook=r"""
/* rupture-solar-shadows-v1 */
{
 const originalRender=renderer.render;
 const shadowCache=new WeakMap();
 const mobile=/Android|iPhone|iPad|iPod/i.test(navigator.userAgent) || (navigator.maxTouchPoints>1 && /Macintosh/.test(navigator.userAgent));
 const resolution=Math.min(mobile?1024:2048,renderer.capabilities.maxTextureSize||2048);
 const half=mobile?55:85;
 renderer.shadowMap.enabled=true;
 renderer.shadowMap.type=THREE.PCFSoftShadowMap;
 renderer.render=function(scene,cam){
  let state=shadowCache.get(scene);
  if(!state){
   const lights=scene.children.filter(l=>l.isDirectionalLight&&l.userData.ruptureSolar);
   const light=lights[0];
   if(light){
    const direction=light.position.clone().sub(light.target.position).normalize();
    light.castShadow=true;
    light.shadow.mapSize.set(resolution,resolution);
    const sc=light.shadow.camera;
    sc.left=-half;sc.right=half;sc.top=half;sc.bottom=-half;sc.near=1;sc.far=half*5;
    sc.updateProjectionMatrix();
    light.shadow.bias=-.00015;light.shadow.normalBias=.035;light.shadow.radius=2;
    if(!light.target.parent)scene.add(light.target);
    state={light,direction,lastScan:-Infinity,seen:new WeakSet()};
   }else state={light:null};
   shadowCache.set(scene,state);
  }
  if(!state.light)return originalRender.call(this,scene,cam);
  const {light,direction}=state;
  renderer.shadowMap.enabled=true;
  renderer.shadowMap.type=THREE.PCFSoftShadowMap;
  const step=2*half/resolution;
  const pos=cam.getWorldPosition(new THREE.Vector3());
  pos.set(Math.round(pos.x/step)*step,Math.round(pos.y/step)*step,Math.round(pos.z/step)*step);
  light.target.position.copy(pos);
  light.position.copy(pos).addScaledVector(direction,half*2);
  light.target.updateMatrixWorld();
  light.updateMatrixWorld();
  const now=performance.now();
  if(now-state.lastScan>700){
   state.lastScan=now;
   scene.traverse(o=>{
    if(!o.isMesh||state.seen.has(o))return;
    state.seen.add(o);
    const mats=Array.isArray(o.material)?o.material:[o.material];
    if(!mats.some(m=>m&&(m.isMeshStandardMaterial||m.isMeshPhysicalMaterial||m.isMeshPhongMaterial||m.isMeshLambertMaterial)))return;
    if(mats.some(m=>m&&m.transparent&&m.opacity<.95&&!m.alphaTest))return;
    o.receiveShadow=true;
    const named=/b.ti|building|maison|tronc|feuillu|conif.re|arbre|tree|forest|voiture|vehicle|car|fa.ade|hedge|haie/i.test(o.name);
    if(named){o.castShadow=true;return;}
    if(o.isInstancedMesh||!o.geometry)return;
    const g=o.geometry;
    if(!g.boundingBox)g.computeBoundingBox();
    if(!g.boundingBox)return;
    const d=g.boundingBox.getSize(new THREE.Vector3());
    // Avoid casting from entire terrain tiles, roads and large background meshes.
    if(d.y>.08&&Math.max(d.x,d.z)<45)o.castShadow=true;
   });
  }
  const oldExposure=this.toneMappingExposure;
  this.toneMappingExposure=1.13;
  try{return originalRender.call(this,scene,cam);}
  finally{this.toneMappingExposure=oldExposure;}
 };
}
"""
pattern=r"\bnew\s+THREE\.WebGLRenderer\s*\("
matches=list(re.finditer(pattern,source))
if len(matches)!=1:
    raise SystemExit(f"Renderer constructor mismatch: {len(matches)}")
m=matches[0]
source=source[:m.start()]+"new (class extends THREE.WebGLRenderer {constructor(...args){super(...args);const renderer=this;"+hook+"}})("+source[m.end():]
if raw.count(b"\r\n"):
    source=source.replace("\n","\r\n")
path.write_bytes(source.encode("utf-8"))
print("Solar lighting and local shadow integration applied.")
