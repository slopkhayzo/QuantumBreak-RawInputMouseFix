#!/usr/bin/env python3
"""Summarize a QBCamera 1.0.0 or 0.8.3 log. Standard Python 3.10+. Read-only."""
import math, re, sys
from collections import defaultdict
from statistics import median

def yaw(p):
    return math.degrees(math.atan2(p[0],p[2]))
def pitch(p):
    return math.degrees(math.atan2(p[1],math.hypot(p[0],p[2])))
def diff(a,b):
    return (a-b+180)%360-180
def run(path):
    frames,channel,layouts={},defaultdict(dict),{}
    times=[]; changes=defaultdict(list); sent={}; diagnostics={}
    print(path)
    with open(path,encoding='ascii') as f:
        for line in f:
            if line.startswith('#'):
                if line.startswith(('# status','# complete','# discovery','# reused','# executable','# preview','# viewValid','# recoveryStart','# recoveryEnd')):print(line.strip())
                m=re.match(r'# ([VX])(\d+) camera=(\d+) offset=(\S+) strideBytes=(\d+) sign=(\S+)',line)
                if m:layouts[m[1],int(m[2])]=int(m[3]),m[4],int(m[5]),m[6]
                continue
            r=line.strip().split(',')
            if len(r)<3:continue
            k,i=r[0],int(r[1])
            if k=='R':frames[i]=r
            if k=='P':times.append(float(r[2]))
            if k=='B':sent[i]=(int(r[4]),int(r[7]),float(r[8]),float(r[9]))
            if k=='D':diagnostics[i]=r
            if k=='W':changes[int(r[2])].append((i,float(r[3]),float(r[4])))
            if k=='C':
                channel['C',int(r[2])][i]=tuple(map(float,r[6:9]))
                channel['Z',int(r[2])][i]=tuple(map(float,r[9:12]))
            if k in ('V','X'):channel[k,int(r[2])][i]=tuple(map(float,r[3:6]))
    if len(frames)<2:
        print('Insufficient renderWorld entries. Check log header.');return []
    def t(i):return float(frames[i][2])
    def series(ts):
        gaps=[b-a for a,b in zip(ts,ts[1:])]
        if not gaps:return 'insufficient'
        return 'median %.3f ms, gaps >12 ms %d'%(median(gaps),sum(g>12 for g in gaps))
    print('renderWorld',series([t(i) for i in frames]),'| present wrapper',series(times))
    presses=sum(i-1 in frames and frames[i-1][7]=='0' and r[7]=='1' for i,r in frames.items())
    print('Left button down transitions %d (separate from weapon timer resets)'%presses)
    us=sorted(float(r[5]) for r in frames.values())
    print('Probe cost median %.1f us, p99 %.1f us'%(median(us),us[int(.99*len(us))]))
    windows=[];interrupted=set()
    def reset(prev,cur):
        _,a,b=cur
        _,x,y=prev
        n=round(30*a);left=round(30*y)
        return (n in (11,14) and abs(a-n/30)<.0001 and abs(b-14/30)<.0001 and
                a-x>.03 and b-y>.03 and 0<=left<14 and abs(y-left/30)<.0001 and
                abs(x-max(0,left-14+n)/30)<.0001)
    for gun,events in changes.items():
        # Slot presence comes from weaponMaskHex, not camMaskHex.
        # A camera window can end before the secondary timer reaches zero.
        for j,(i,a,b) in enumerate(events):
            ticks=round(30*a)
            if not j or not reset(events[j-1],events[j]):continue
            end=None;steps=0;early=False
            for k,(l,x,y) in enumerate(events[j+1:],j+1):
                if steps>=2 and reset(events[k-1],events[k]):
                    # The next kick belongs to the new interval.
                    end=l-1;early=True;break
                if abs(x-(ticks-steps-1)/30)>.0001 or abs(y-(14-steps-1)/30)>.0001:break
                steps+=1
                if steps==ticks:end=l;break
            if end is None or abs(t(end)-t(i)-steps*1000/30)>70:continue
            ids=[u for u in range(i,end+1) if int(frames[u][15],16)&(1<<gun)]
            if len(ids)!=end-i+1:continue
            windows.append((i,end))
            if early:interrupted.add((i,end))
            raw=[];resets=0
            for u in ids[1:]:
                r,q=frames[u],frames[u-1]
                if r[9:11]!=['1','1'] or q[9:11]!=['1','1']:continue
                dl,dx,dy=(int(r[v])-int(q[v]) for v in (11,12,13))
                if min(dl,dx,dy)<0:resets+=1;continue
                if dl>0:raw.append((dx,dy))
            print('W%d %.2f-%.2f ms, %d timer drops (%s). Mouse abs counts X/Y %d/%d over %d/%d intervals, %d counter resets'%
                (gun,t(i),t(end),steps,'next shot' if early else 'rest',sum(x for x,y in raw),sum(y for x,y in raw),len(raw),end-i,resets))
    for num,(i,end) in enumerate(windows,1):
        if not sent:break
        from collections import Counter
        a=[sent[l] for l in range(i,end+1) if l in sent]
        if len(a)<2:continue
        ref=channel['C',0]
        if i in ref and i-1 in ref:
            print('Shot %d | pitch before kick %+.3f deg | kick %+.3f deg | initial status %d'%
                  (num,pitch(ref[i-1]),pitch(ref[i])-pitch(ref[i-1]),a[0][0]))
        print('  %.2f ms | preview copies %d | status histogram %s'%(t(i),sum(u[1] for u in a),dict(Counter(u[0] for u in a))))
        if all(l in diagnostics and diagnostics[l][2]=='1' for l in range(i,end+1)):
            dp=[v[2]-u[2] for v,u in zip(a,a[1:])]
            print('  Sent pitch changes %d/%d, largest absolute step %.4f deg'%(sum(abs(d)>.02 for d in dp),len(dp),max(map(abs,dp))))
    if not windows:print('No supported timer sequence. No inference from button state.')
    else:
        print('Timer windows %d, followed by another shot %d, reached rest %d'%(len(windows),len(interrupted),len(windows)-len(interrupted)))
        if sent:
            adjusted=[sum(sent[j][1] for j in range(i+1,e+1) if j in sent) for i,e in windows]
            print('Windows with any correction %d/%d, adjusted views %d'%(sum(x>0 for x in adjusted),len(windows),sum(adjusted)))
            covered=sum(end>i+1 and all(j in sent and sent[j][1] for j in range(i+1,end+int((i,end) in interrupted))) for i,end in windows)
            print('All intermediate views adjusted in %d/%d windows'%(covered,len(windows)))
    result=[]
    for key,(cam,off,stride,sign) in sorted(layouts.items()):
        k,j=key; v=channel[key]; ref=channel['C' if k=='V' else 'Z',cam]
        common=sorted(v.keys()&ref.keys())
        if len(common)<8:continue
        print('Original %s%d %s stride %d sign %s paired with camera %d'%(k,j,off,stride,sign,cam))
        pan=False
        if k=='V':
            u=common[0]
            yaw1=[diff(yaw(ref[z]),yaw(ref[u])) for z in common]
            yaw2=[diff(yaw(v[z]),yaw(v[u])) for z in common]
            err=(sum(diff(a,b)**2 for a,b in zip(yaw1,yaw2))/len(common))**.5
            pan=max(map(abs,yaw1))>8 and err<2 and len(common)>.85*len(frames)
            print('  Max yaw travel player/view %.2f/%.2f deg, relative yaw RMS %.3f deg, pan check %s'%(
              max(map(abs,yaw1)),max(map(abs,yaw2)),err,'pass' if pan else 'optional / not verified'))
        else:
            error=[math.dist(v[z],ref[z]) for z in common]
            print('  Median position distance %.6f world units'%median(error))
        for begin,end in windows:
            ids=[z for z in range(begin,end+1) if z in v and z in ref]
            if len(ids)<10:continue
            if k=='V':
                # Use the first post-kick observation as the common origin.
                peak=ids[0]  # start at the paired timer reset, even during camera shake
                z=[h for h in ids if h>=peak]
                a=[pitch(ref[h]) for h in z];b=[pitch(v[h]) for h in z]
                size=b[0]-b[-1]
                moved=[z[n] for n in range(1,len(z)) if abs(b[n]-b[n-1])>.02]
                gaps=[t(l)-t(h) for h,l in zip(moved,moved[1:])]
                # Camera and renderer may track together even if the player sweeps
                # upward faster than the recoil decays, or the kick is below 5 deg.
                paired=(len(z)>.8*(end-begin) and max(a)-min(a)>.3 and
                        max(abs(c-d) for c,d in zip(a,b))<1.1 and
                        max(abs((a[n]-a[n-1])-(b[n]-b[n-1])) for n in range(1,len(a)))<.7)

                print('  %.2f ms | player/view pitch drop %.2f/%.2f deg | >0.02 deg changes %d/%d | median interval %s | player/view tracking %s'%(
                    t(begin),a[0]-a[-1],size,len(moved),len(z)-1,'%.2f ms'%median(gaps) if gaps else 'n/a',
                    'interrupted by next shot' if (begin,end) in interrupted else 'consistent' if paired else 'inconclusive'))
                result.append((pan,paired,len(moved)))
            else:
                moves=[math.dist(v[x],v[y]) for x,y in zip(ids,ids[1:])]
                print('  %.2f ms | player/view displacement %.5f/%.5f | >0.0005 unit changes %d/%d'%(
                    t(begin),math.dist(ref[ids[0]],ref[ids[-1]]),math.dist(v[ids[0]],v[ids[-1]]),
                    sum(x>.0005 for x in moves),len(moves)))
    return result
if __name__=='__main__':
    if len(sys.argv)<2:sys.exit('Usage: python3 tests/recoil/analyze.py QBCamera100_....log')
    for fn in sys.argv[1:]:run(fn)
