"""Apply the camera and daylight changes to bfc/index.html, without changing driving physics.
Run from the repository root: python tools/apply_camera_lighting.py
Use --check to validate all replacements without writing.
The script aborts before writing if source anchors have changed.
"""
import argparse
from pathlib import Path
import json

EDITS = json.loads("[[\"const padInput={steer:0,gas:0,brake:0,hand:false};\",\"const padInput={steer:0,gas:0,brake:0,hand:false,lookX:0,lookY:0};\\nlet driveOrbitYaw=0,driveOrbitPitch=0,driveOrbitIdle=0,driveOrbitView=-1;\",1],[\"padInput.steer=padInput.gas=padInput.brake=0;padInput.hand=false;\",\"padInput.steer=padInput.gas=padInput.brake=padInput.lookX=padInput.lookY=0;padInput.hand=false;\\n driveOrbitYaw=driveOrbitPitch=driveOrbitIdle=0;driveOrbitView=-1;\",2],[\"padInput.gas=trigger(7);padInput.brake=trigger(6);padInput.hand=Boolean(padButtons[0]);\",\"padInput.gas=trigger(7);padInput.brake=trigger(6);padInput.hand=Boolean(padButtons[0]);\\n   [padInput.lookX,padInput.lookY]=radialWalkStick(pad.axes[2]||0,pad.axes[3]||0);\",1],[\"const bearing=p.heading+(view===2?0:slipAngle*.75);\",\"const bearing=p.heading+(view===2?0:slipAngle*.75);\\n // Right stick controls an orbit relative to the vehicle, independent of steering.\\n if(driveOrbitView!==view){driveOrbitYaw=driveOrbitPitch=driveOrbitIdle=0;driveOrbitView=view;}\\n const orbitInput=view!==2&&(Math.abs(padInput.lookX)+Math.abs(padInput.lookY)>.001);\\n if(orbitInput){\\n  driveOrbitIdle=0;\\n  driveOrbitYaw+=padInput.lookX*dt*2.7*(isBfcActive()?-1:1);\\n  driveOrbitYaw=Math.atan2(Math.sin(driveOrbitYaw),Math.cos(driveOrbitYaw));\\n  driveOrbitPitch=clamp(driveOrbitPitch-padInput.lookY*dt*1.35,-.18,.75);\\n  bfcArrival=null;\\n }else{\\n  driveOrbitIdle+=dt;\\n  if(driveOrbitIdle>1.4){const fade=Math.exp(-dt*3.2);driveOrbitYaw*=fade;driveOrbitPitch*=fade;}\\n }\\n const orbiting=view!==2&&(orbitInput||Math.abs(driveOrbitYaw)+Math.abs(driveOrbitPitch)>.003);\",1],[\"look.set(x+s*ahead,altitude+(view===2?1.05:.8),z+c*ahead);\",\"look.set(x+s*ahead,altitude+(view===2?1.05:.8),z+c*ahead);\\n if(orbiting){\\n  const angle=bearing+driveOrbitYaw-Math.atan2(side,rear);\\n  const distance=Math.hypot(rear,side,height-.85);\\n  const pitch=clamp(Math.atan2(height-.85,Math.hypot(rear,side))+driveOrbitPitch,.09,1.12);\\n  const flat=distance*Math.cos(pitch);\\n  wanted.set(x-Math.sin(angle)*flat,altitude+.85+Math.sin(pitch)*distance,z-Math.cos(angle)*flat);\\n  look.set(x,altitude+.85,z);\\n  if(isBfcActive()&&bfcRegion){const floor=bfcHeight(wanted.x,wanted.z);if(Number.isFinite(floor))wanted.y=Math.max(wanted.y,floor+.65);}\\n }\",1],[\"new THREE.HemisphereLight(0xe4f2ff, 0x78805f, 1.9)\",\"new THREE.HemisphereLight(0xdcecff, 0x82775c, 1.22)\",1],[\"new THREE.DirectionalLight(0xffe1c2, 1.65)\",\"new THREE.DirectionalLight(0xffefda, 2.45)\",1],[\"new THREE.HemisphereLight(0xe3f3ff,0x807262,1.8)\",\"new THREE.HemisphereLight(0xdcecff,0x82775c,1.22)\",1],[\"new THREE.DirectionalLight(0xffe2b6,1.65);sun.position.set(-150,240,80)\",\"new THREE.DirectionalLight(0xffefda,2.45);sun.position.set(-150,230,94)\",1],[\"vec3 zenith=vec3(.094,.221,.333),haze=vec3(.364,.455,.476);\",\"vec3 zenith=vec3(.065,.195,.39),haze=vec3(.33,.46,.57);\",1],[\"vec3 sun=normalize(vec3(-.61,.29,.52));float glow=pow(max(0.,dot(d,sun)),16.);\",\"vec3 sun=normalize(vec3(-150.,230.,94.));float mu=max(0.,dot(d,sun));float glow=pow(mu,18.);float disc=smoothstep(.99993,.99998,mu);\",1],[\"color=mix(color,vec3(.56,.62,.63),cloud)+vec3(.48,.25,.105)*glow;\",\"color=mix(color,vec3(.65,.70,.74),cloud)+vec3(.55,.38,.20)*glow+vec3(7.,5.8,4.4)*disc;\",1],[\"renderer.render(world,camera);\\n}\",\"const exposure=renderer.toneMappingExposure;\\n if(mode==='explore'&&world===worldState.scene)renderer.toneMappingExposure=1.13;\\n try{renderer.render(world,camera);}finally{renderer.toneMappingExposure=exposure;}\\n}\",1],[\"tex.anisotropy=Math.min(6,renderer.capabilities.getMaxAnisotropy());\",\"tex.anisotropy=Math.min(8,renderer.capabilities.getMaxAnisotropy());\",1]]")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    path = Path(__file__).resolve().parents[1] / "bfc" / "index.html"
    raw = path.read_bytes()
    source = raw.decode("utf-8")
    crlf = "\r\n" in source
    source = source.replace("\r\n", "\n")
    for before, after, expected in EDITS:
        count = source.count(before)
        if count != expected:
            raise SystemExit(f"Anchor mismatch ({count}/{expected}): {before[:120]}. No file written; rebase the patch manually.")
        source = source.replace(before, after)
    if not args.check:
        result = source.replace("\n", "\r\n") if crlf else source
        path.write_bytes(result.encode("utf-8"))
    print(f"{len(EDITS)} edits validated" + (" (dry run)" if args.check else " and applied. Browser tests still required."))

if __name__ == "__main__":
    main()
