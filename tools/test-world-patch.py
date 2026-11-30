import importlib.util, pathlib, tempfile, gzip, json, struct, zipfile
p=pathlib.Path(__file__).with_name('apply-world-patch.py')
spec=importlib.util.spec_from_file_location('patch',p);m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
with tempfile.TemporaryDirectory() as tmp:
    root=pathlib.Path(tmp);data=root/'bfc/data';b=data/'buildings';r=data/'roofs';b.mkdir(parents=True);r.mkdir()
    (b/'manifest.json').write_text(json.dumps({'tiles':{'0_0':3},'models':{'0_0':[{'parts':['3']}]}}))
    (r/'manifest.json').write_text(json.dumps({'tiles':{'0_0':1},'total':1,'modeled':0}))
    raw=b'BFCB'+struct.pack('<I',3)
    for i in [1,2,3]:
        raw+=struct.pack('<QHBBBB',i,60,0,0,0,1)+struct.pack('<H8H',4,0,0,0,32,32,32,32,0)
    (b/'0_0.bin.gz').write_bytes(gzip.compress(raw))
    prof=[0,[0,0,500,0,8000,500,8000,8000,500,8000,0,500],[0,1,2,0,2,3],[0,1,1,2,2,3,3,0]]
    measured=[1,*prof[1:]]
    (r/'0_0.json.gz').write_bytes(gzip.compress(json.dumps({'1':measured}).encode()))
    patch=root/'patch.zip'; style={'family':'stone','variant':3,'source':'estimated'}
    with zipfile.ZipFile(patch,'w') as z:z.writestr('bfc/data/roofs/0_0.json.gz',gzip.compress(json.dumps({'1':prof,'2':prof,'3':prof,'__facades':{'2':style,'3':style}}).encode()))
    before=(r/'0_0.json.gz').read_bytes()
    assert m.run(root,patch,False)==(1,1)
    assert (r/'0_0.json.gz').read_bytes()==before
    assert m.run(root,patch,True)==(1,1)
    result=json.loads(gzip.decompress((r/'0_0.json.gz').read_bytes()))
    assert result['1']==measured and result['2']==prof and '3' not in result and result['__facades']=={'2':style}
    assert m.run(root,patch,True)==(0,0)
    assert json.loads((r/'manifest.json').read_text())['total']==2
    with zipfile.ZipFile(patch,'w') as z:z.writestr('../bad.txt','bad')
    try:m.run(root,patch,True)
    except ValueError:pass
    else:raise AssertionError('unsafe ZIP accepted')
print('Patch dry run, merge, preserved LiDAR, protected GLB, idempotence and path validation passed')
