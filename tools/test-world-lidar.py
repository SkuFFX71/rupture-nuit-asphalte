import importlib.util
import pathlib,numpy as np
p=pathlib.Path(__file__).with_name('fit-world-lidar.py')
spec=importlib.util.spec_from_file_location('lidar',p);m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
pts=np.array([[0,0],[12,0],[12,8],[0,8]],float)
p=m.fit_profile(pts,lambda xy:100+5+2*(1-2*abs(xy[:,1]/8-.5)),100)
assert p is not None and len(p[1])==18 and len(p[2])==12,p
assert m.fit_profile(pts,lambda xy:np.full(len(xy),np.nan),100) is None
q=m.fit_profile(pts,lambda xy:np.full(len(xy),106.),100)
assert q is not None and len(q[1])==12,q
assert m.fit_profile(pts[::-1],lambda xy:100+5+2*(1-2*abs(xy[:,1]/8-.5)),100) is not None
assert m.fit_profile(pts[:3],lambda xy:np.full(len(xy),106.),100) is None
assert m.fit_profile(pts,lambda xy:np.full(len(xy),106.),float('nan')) is None
print('Synthetic gable, flat, reversed winding, invalid and missing coverage tests passed')
