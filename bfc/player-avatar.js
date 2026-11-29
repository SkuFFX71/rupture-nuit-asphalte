const HEIGHT = 1.82;
const MODEL = 'avatars/pere-2026.glb?v=1';

export async function loadPlayerAvatar(THREE, loader) {
  const {scene:model}=await loader.loadAsync(new URL(MODEL,document.baseURI).href);
  let mesh;
  model.traverse(node=>{if(node.isSkinnedMesh)mesh=node;});
  if(!mesh)throw Error('Le modèle du père 2026 ne contient pas de squelette.');
  model.updateMatrixWorld(true);
  const bounds=new THREE.Box3().setFromObject(model);
  const height=bounds.max.y-bounds.min.y;
  if(!(height>1&&height<2.5))throw Error('Échelle du personnage 3D invalide.');
  const scale=HEIGHT/height;
  model.scale.setScalar(scale);
  model.name='Père 2026';
  // The Blender export faces +Z, matching the walking controller's heading.
  const jointNames=['Spine','Head','UpperArm.N','Forearm.N','UpperArm.P','Forearm.P',
    'Thigh.N','Shin.N','Foot.N','Thigh.P','Shin.P','Foot.P'];
  const bones=new Map(mesh.skeleton.bones.map(bone=>[bone.name,bone]));
  const orientation=new THREE.Quaternion(),turn=new THREE.Quaternion();
  const joints=Object.fromEntries(jointNames.map(name=>{
    // GLTFLoader sanitizes periods in node names for animation binding.
    const bone=bones.get(name)||bones.get(name.replace('.',''));
    if(!bone)throw Error(`Articulation ${name} absente.`);
    const axis=new THREE.Vector3(1,0,0).applyQuaternion(bone.getWorldQuaternion(orientation).invert());
    return [name,{bone,axis,base:bone.quaternion.clone(),angle:0}];
  }));
  const position=mesh.geometry.attributes.position;
  const soles=new Map(),vertex=new THREE.Vector3();
  for(let i=0;i<position.count;i++){
    vertex.fromBufferAttribute(position,i).applyMatrix4(mesh.matrixWorld);
    if(vertex.y>bounds.min.y+.075)continue;
    const cell=`${Math.floor(vertex.x/.06)}_${Math.floor(vertex.z/.05)}`;
    const old=soles.get(cell);
    if(!old||vertex.y<old.y)soles.set(cell,{index:i,y:vertex.y});
  }
  if(!soles.size)throw Error('Le modèle ne permet pas de repérer les semelles.');

  function update(player,dt,mirrored) {
    const {speed,step,crouched,jumpY}=player;
    const gait=Math.min(1,speed/.75),running=speed>2.6&&!crouched;
    const airborne=jumpY>.025;
    const swing=crouched?.22:running?.68:.40;
    const blend=1-Math.exp(-17*dt);
    function pose(name,target) {
      const joint=joints[name];
      joint.angle+=(target-joint.angle)*blend;
      joint.bone.quaternion.copy(joint.base).multiply(turn.setFromAxisAngle(joint.axis,joint.angle));
    }
    pose('Spine',crouched?.36:running?.14:.018);
    pose('Head',crouched?-.27:running?-.08:0);
    for(const [side,offset] of [['N',0],['P',Math.PI]]){
      const phase=step+offset,stride=Math.cos(phase)*gait;
      const recovery=Math.max(0,-Math.sin(phase))*gait;
      const thigh=(crouched?-.80:0)-stride*swing;
      const shin=(crouched?1.39:.025)+recovery*(running?1.30:.78);
      pose(`Thigh.${side}`,airborne?-.45+(side==='P'?.22:0):thigh);
      pose(`Shin.${side}`,airborne?.77:shin);
      pose(`Foot.${side}`,airborne?-.22:Math.max(-.65,Math.min(.34,-thigh-shin)));
      pose(`UpperArm.${side}`,airborne?-.35:(crouched?-.22:0)+stride*(running?.55:.26));
      pose(`Forearm.${side}`,airborne?-.30:-(crouched?.34:running?.68:.12)*gait-stride*.10);
    }
    model.position.y=0;
    model.scale.x=mirrored?-scale:scale;
    model.parent.updateWorldMatrix(true,false);
    // updateMatrixWorld also refreshes the attached skin's inverse bind transform.
    model.updateMatrixWorld(true);
    let floor=Infinity;
    for(const {index} of soles.values()){
      mesh.getVertexPosition(index,vertex).applyMatrix4(mesh.matrixWorld);
      floor=Math.min(floor,vertex.y);
    }
    model.position.y=model.matrixWorld.elements[13]-floor;
  }

  return {model,update};
}
