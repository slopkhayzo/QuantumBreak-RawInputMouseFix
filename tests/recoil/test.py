from pathlib import Path
import tempfile,subprocess,sys
from harness import worker_source
s=worker_source()
def simulate(source,ticks,frames,burst=False):
    copies=2*(frames-1)+29*burst
    flags=['-DSIM_SHOTGUN'] if ticks==11 else []
    if burst:flags+=['-DSIM_BURST']
    with tempfile.TemporaryDirectory() as tmp:
        d=Path(tmp)
        (d/'under_test.h').write_text(source)
        subprocess.run(['gcc',*flags,'-std=gnu11','-O1','-Wall','-Wextra','-Wno-unused-variable',
          '-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer',
          '-no-pie','-I','src/recoil','-I',tmp,'tests/recoil/sim.c','-lm','-o',str(d/'sim')],check=True)
        subprocess.run(['./sim'],cwd=d,check=True)
        assert len(list(d.glob('*.log')))==6
        status=(d/'QBCamera.log').read_text()
        assert len(status)<8192 and status.count('# ACTIVE')==6
        assert status.count('status=stopped restored=1')==6 and status.count('# OFF')==3
        assert not list(d.glob('*_P*.log'))
        for line,count in zip((v for v in status.splitlines() if 'status=stopped' in v),[2,2,1,2,4,2]):
            handed=burst*(2 if count==4 else 1)
            assert f'adjusted={count*(frames-1)+handed*29} completed={count} handoffs={handed}' in line,line
            assert f'recentTaps={int(burst)*(count+handed)}' in line
        assert 'status=partial_restart' in next(d.glob('*T0005.log')).read_text()
        assert 'status=full' in next(d.glob('*T0004.log')).read_text()
        logs=sorted(d.glob('*T*.log'))[:3]
        assert len(logs)==3
        for i,p in enumerate(logs,1):
            s=p.read_text()
            assert 'T%04d'%i in p.name
            assert 'status='+('partial_restart' if i==1 else 'full')+' restored=1 overflowWorld=0 overflowPresent=0' in s
            assert 'camera=1 weapon=1' in s
            assert '# V0 camera=0 offset=0xa0 strideBytes=8 sign=+1' in s
            assert '# X0 camera=0 offset=0xb8 strideBytes=8 sign=+1' in s
            extra=int(burst and i==2)
            assert s.count('\nW,')==31+7*extra
            assert (f'previewCalls={copies}' if i==2 else 'previewCalls=0') in s
            if i==2:
                assert s.count(f'cameraTicks={ticks} secondaryTicks=14')==2+extra
                assert s.count("outcome=preview")==2 and not s.count("outcome=baseline")
            assert ("completedPreviews=2" if i==2 else "completedPreviews=0") in s
            assert f'refires={extra} handoffs={extra}' in s
            assert f'recentTaps={3*extra}' in s
            assert s.count('recentTap=1 downAgeMs=80.000')==3*extra
            assert ('previewRequested=1' if i<3 else 'previewRequested=0') in s
            print(p.name,s.splitlines()[-1])
            if len(sys.argv)>1:
                (Path(sys.argv[1])/(str(ticks)+'_'+p.name)).write_text(s)
            import analyze
            from contextlib import redirect_stdout
            import io
            with redirect_stdout(io.StringIO()):
                results=analyze.run(p)
            # The first six ticks track the player even when the next shot interrupts.
            assert results==[(True,True,6)]*extra+[[(False,False,0)],[(True,True,ticks)],[(True,True,frames)]][i-1]*2,results
            print(['Frozen view rejected',f'{ticks} of {frames} pitch intervals changed',f'{frames} of {frames} pitch intervals changed'][i-1])
            if i==2:
                alt=d/'negative.txt'
                with redirect_stdout(io.StringIO()):
                    alt.write_text('\n'.join(row for row in s.splitlines() if not row.startswith('W,')))
                    assert analyze.run(alt)==[]
                    alt.write_text('\n'.join(row.rsplit(',',1)[0]+',0' if row.startswith('W,') else row for row in s.splitlines()))
                    assert analyze.run(alt)==[]
                print('Mouse presses without paired timer evidence excluded')
        if not burst:
            for case in (4,5,6,7):
                subprocess.run(['./sim',str(case)],cwd=d,check=True)
        if ticks==14 and not burst:
            for case in (1,2,3):
                subprocess.run(['./sim',str(case)],cwd=d,check=True)
simulate(s,14,59)
simulate(s,11,46)
simulate(s,14,59,True)
simulate(s,11,46,True)
with tempfile.TemporaryDirectory() as tmp:
    binary=str(Path(tmp)/'tracking')
    subprocess.run(['gcc','-std=gnu11','-O2','-fsanitize=address,undefined','-fno-sanitize-recover=all',
        '-no-pie','-I','src/recoil','tests/recoil/tracking.c','-lm','-o',binary],check=True)
    subprocess.run([binary],check=True)
