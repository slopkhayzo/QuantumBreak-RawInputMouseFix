"""Use the actual worker with Win32 and on-disk fingerprinting stubbed out for Linux tests."""
from pathlib import Path
def worker_source():
    s=Path('src/recoil/camera.c').read_text()
    s=s[s.index('#include "measure.h"'):s.index('int StartRecoil(')]
    s=s[:s.index('static int fingerprint')]+'''static int fingerprint(HMODULE m,DWORD t,DWORD size,const char*e){
    (void)m;(void)t;(void)size;(void)e;return configured;
}
    '''+s[s.index('static int table('):]
    return s
