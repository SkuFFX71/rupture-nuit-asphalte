
(function(root){
  const restPositions=new WeakMap();
  function updateImpactBody(model, vehicle, spec, THREE) {
    const d=vehicle.damage;
    if(!d||!model?.chassis)return;
    const revision=vehicle.damageRevision;
    if(model.impactVehicle===vehicle&&model.impactRevision===revision&&model.impactImported===model.importedBody)return;
    model.impactVehicle=vehicle;model.impactRevision=revision;model.impactImported=model.importedBody;
    const damaged=Math.max(d.front,d.rear,d.left,d.right)>0;
    model.root.updateMatrixWorld(true);
    const inverse=new THREE.Matrix4().copy(model.chassis.matrixWorld).invert();
    const halfL=spec.length/2, halfW=spec.width/2;
    const weight=(value,start,end)=>{const a=Math.max(0,Math.min(1,(value-start)/(end-start)));return a*a*(3-2*a);};
    model.chassis.traverse(mesh=>{
      if(!mesh.isMesh||!mesh.geometry?.attributes.position)return;
      const attr=mesh.geometry.attributes.position;
      if(attr.isInterleavedBufferAttribute||!attr.array||attr.itemSize!==3)return;
      let rest=restPositions.get(mesh);
      if(!rest&&!damaged)return;
      if(!rest||rest.geometry!==mesh.geometry){rest={positions:attr.array.slice(),geometry:mesh.geometry};restPositions.set(mesh,rest);}
      const local=new THREE.Matrix4().multiplyMatrices(inverse,mesh.matrixWorld);
      const back=local.clone().invert();
      const p=new THREE.Vector3();
      for(let i=0;i<attr.count;i++){
        p.fromArray(rest.positions,i*3).applyMatrix4(local);
        const f=weight(p.z/halfL,.55,1),r=weight(-p.z/halfL,.55,1);
        const left=weight(-p.x/halfW,.58,1),right=weight(p.x/halfW,.58,1);
        const lower=1-.65*weight(p.y/Math.max(.5,spec.height),.7,1);
        const ripple=1+.12*Math.sin(p.x*19+p.y*13+p.z*8);
        p.z+=(d.rear*r-d.front*f)*Math.min(.48,halfL*.23)*lower*ripple;
        p.x+=(d.left*left-d.right*right)*Math.min(.25,halfW*.30)*lower*ripple;
        p.y+=(d.front*f+d.rear*r)*.09*Math.sin(p.x*10+p.z*7)*lower;
        p.applyMatrix4(back);
        attr.setXYZ(i,p.x,p.y,p.z);
      }
      attr.needsUpdate=true;
      mesh.geometry.computeVertexNormals();
      mesh.geometry.computeBoundingSphere();
      mesh.geometry.computeBoundingBox();
    });
  }
  root.RuptureDamageVisual={updateImpactBody};
})(globalThis);
