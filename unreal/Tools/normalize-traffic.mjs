// Convert the selected local Tevy cars: decode Meshopt, bake every node, preserve all parts.
// KTX2 normal/AO maps have no portable Unreal import here; retain originals, remove only these optional maps.
import {NodeIO} from '@gltf-transform/core';
import {ALL_EXTENSIONS} from '@gltf-transform/extensions';
import {dequantize,prune} from '@gltf-transform/functions';
import {MeshoptDecoder} from 'meshoptimizer';
import {mat3,mat4,vec3} from 'gl-matrix';
import fs from 'node:fs/promises';import path from 'node:path';
await MeshoptDecoder.ready;
const out=path.resolve(process.argv[2]),manifestPath=path.join(out,'vehicle-library.json');
const rows=JSON.parse(await fs.readFile(manifestPath,'utf8'));
const io=new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({'meshopt.decoder':MeshoptDecoder});
for(const row of rows.filter(r=>r.role==='traffic')){
 const doc=await io.read(path.join(out,row.file));await doc.transform(dequantize());
 const root=doc.getRoot(),scene=root.listScenes()[0],nodes=root.listNodes().slice(),oldMeshes=root.listMeshes().slice();
 if(root.listScenes().length!==1||root.listSkins().length)throw Error('Unexpected car scene '+row.name);
 const combined=doc.createMesh(row.name),bounds=[Infinity,Infinity,Infinity,-Infinity,-Infinity,-Infinity];
 let parts=0,triangles=0,removed=0;
 for(const node of nodes){
  const mesh=node.getMesh();if(!mesh)continue;
  const matrix=node.getWorldMatrix(),normal=mat3.normalFromMat4(mat3.create(),matrix);
  if(!normal||mat4.determinant(matrix)<0)throw Error('Unsupported transform '+node.getName());
  for(const src of mesh.listPrimitives()){
   if(src.getMode()!==4||src.listTargets().length)throw Error('Unexpected primitive');
   const prim=src.clone();
   for(const semantic of ['POSITION','NORMAL','TANGENT']){
    const a=src.getAttribute(semantic);if(!a)continue;
    const size=a.getElementSize(),array=new Float32Array(a.getCount()*size),p=[0,0,0,0];
    for(let n=0;n<a.getCount();n++){
     a.getElement(n,p);let q=vec3.fromValues(p[0],p[1],p[2]);
     if(semantic==='POSITION'){vec3.transformMat4(q,q,matrix);for(let j=0;j<3;j++){bounds[j]=Math.min(bounds[j],q[j]);bounds[j+3]=Math.max(bounds[j+3],q[j])}}
     else{vec3.transformMat3(q,q,normal);vec3.normalize(q,q);}
     array.set(q,n*size);if(size===4)array[n*size+3]=p[3];
    }
    const copy=a.clone().setArray(array).setNormalized(false);prim.setAttribute(semantic,copy);
   }
   combined.addPrimitive(prim);parts++;triangles+=(src.getIndices()?.getCount()??src.getAttribute('POSITION').getCount())/3;
  }
 }
 if(parts<2||triangles<100||!bounds.every(Number.isFinite)||bounds[4]-bounds[1]<.5||bounds[5]-bounds[2]<2)throw Error('Incomplete merged car '+row.name);
 for(const node of nodes)node.dispose();for(const mesh of oldMeshes)mesh.dispose();
 scene.addChild(doc.createNode(row.name).setMesh(combined));
 for(const texture of root.listTextures().slice())if(texture.getMimeType()==='image/ktx2'){texture.dispose();removed++}
 for(const ext of root.listExtensionsUsed().slice())if(['KHR_texture_basisu','EXT_meshopt_compression','KHR_mesh_quantization'].includes(ext.extensionName))ext.dispose();
 await doc.transform(prune({keepAttributes:true}));
 const file='library/'+row.name+'-unreal.glb';await io.write(path.join(out,file),doc);
 row.sourceFile=row.file;row.sourceBytes=row.bytes;row.file=file;row.bytes=(await fs.stat(path.join(out,file))).size;row.meshes=1;row.assembledParts=parts;row.triangles=triangles;row.removedKtx2=removed;row.bounds=bounds;
 console.log('Unreal traffic mesh',JSON.stringify(row));
}
await fs.writeFile(manifestPath,JSON.stringify(rows,null,2));
