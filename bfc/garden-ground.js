export function applyGardenGround(THREE, material, base, garden) {
  const loader=new THREE.TextureLoader();
  const available={value:0};
  let loaded=0;
  const textures={};
  const maps=Object.entries({
    gardenMask:'garden-mask', grassColor:'grass-color', grassNormal:'grass-normal',
    gravelColor:'gravel-color', gravelNormal:'gravel-normal',
  });
  for(const [uniform,file] of maps){
    const texture=loader.load(new URL(`data/ground/boullerand-garden/${file}.webp?v=2`,base).href,()=>{
      if(++loaded===maps.length)available.value=1;
    },undefined,error=>console.warn('Matériau du jardin de Boullerand',file,error));
    if(uniform.endsWith('Color'))texture.colorSpace=THREE.SRGBColorSpace;
    if(uniform!=='gardenMask')texture.wrapS=texture.wrapT=THREE.RepeatWrapping;
    texture.anisotropy=4;
    textures[uniform]=texture;
  }
  material.userData.gardenTextures=Object.values(textures);
  const [x,z,east,north]=garden.bounds;
  const extent=new THREE.Vector4(x,z,east-x,north-z);
  const inherited=material.onBeforeCompile.bind(material), key=material.customProgramCacheKey();
  material.customProgramCacheKey=()=>`${key}|boullerand-garden-v1`;
  material.onBeforeCompile=shader=>{
    inherited(shader);
    for(const [name,texture] of Object.entries(textures))shader.uniforms[name]={value:texture};
    shader.uniforms.gardenExtent={value:extent};
    shader.uniforms.gardenAvailable=available;
    shader.fragmentShader=`uniform sampler2D gardenMask, grassColor, grassNormal, gravelColor, gravelNormal;
      uniform vec4 gardenExtent;
      uniform float gardenAvailable;
      ${shader.fragmentShader}`;
    shader.fragmentShader=shader.fragmentShader.replace('#include <metalnessmap_fragment>',`#include <metalnessmap_fragment>
      vec2 gardenUV=(localGroundXZ-gardenExtent.xy)/gardenExtent.zw;
      vec2 grassUV=(localGroundXZ-gardenExtent.xy)/1.25;
      vec2 gravelUV=(localGroundXZ-gardenExtent.xy)/1.5;
      vec2 gardenCover=vec2(0.0);
      if(gardenAvailable>0.0&&all(greaterThan(gardenUV,vec2(0.0)))&&all(lessThan(gardenUV,vec2(1.0)))){
        vec3 gardenDetail=texture2D(gardenMask,gardenUV).rgb;
        gardenCover=gardenDetail.rg;
        gardenCover.x*=1.0-gardenCover.y;
        vec3 grass=texture2D(grassColor,grassUV).rgb*vec3(.67,.68,.55);
        vec3 gravel=texture2D(gravelColor,gravelUV).rgb;
        float grassTone=.99+.17*sin(dot(localGroundXZ,vec2(.17,.22)))+.12*sin(dot(localGroundXZ,vec2(.41,-.31)));
        float gravelTone=.90+.06*sin(dot(localGroundXZ,vec2(.33,.24)));
        diffuseColor.rgb=mix(diffuseColor.rgb,grass*grassTone,gardenCover.x*.89);
        diffuseColor.rgb=mix(diffuseColor.rgb,gravel*gravelTone,gardenCover.y);
        diffuseColor.rgb*=1.0-.33*gardenDetail.b;
        roughnessFactor=mix(roughnessFactor,.92,gardenCover.x);
        roughnessFactor=mix(roughnessFactor,.86,gardenCover.y);
      }
    `);
    shader.fragmentShader=shader.fragmentShader.replace('#include <normal_fragment_maps>',`#include <normal_fragment_maps>
      float reliefFade=1.0-smoothstep(20.0,90.0,length(vViewPosition));
      if(reliefFade>0.0&&gardenCover.x+gardenCover.y>0.01){
        vec2 grassRelief=texture2D(grassNormal,grassUV).rg*2.0-1.0;
        vec2 gravelRelief=texture2D(gravelNormal,gravelUV).rg*2.0-1.0;
        vec2 relief=reliefFade*(grassRelief*gardenCover.x*.58+gravelRelief*gardenCover.y*.84);
        vec3 east=mat3(viewMatrix)*vec3(1.0,0.0,0.0);
        vec3 surfaceX=normalize(east-normal*dot(east,normal));
        vec3 surfaceZ=cross(surfaceX,normal);
        normal=normalize(normal+surfaceX*relief.x+surfaceZ*relief.y);
      }
    `);
  };
}
