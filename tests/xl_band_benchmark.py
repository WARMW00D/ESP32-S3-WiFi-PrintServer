"""Compare four XL band limits; reconstruct pixels independently."""
import pathlib, subprocess, tempfile, time
from pclxl_roundtrip import fixture, verify
ROOT=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    d=pathlib.Path(d);src=d/'src';out=d/'out'
    comp={}
    for kib in (32,64,128,256):
        exe=d/f'xl{kib}';comp[kib]=exe
        subprocess.run(['g++','-std=c++17','-O2',f'-DMOBILE_PRINT_XL_BAND_KIB={kib}','-I'+str(ROOT),str(ROOT/'tests/pclxl_encoder_native.cpp'),'-o',str(exe)],check=True)
    for dpi in (600,1200):
        expected,w,h,m=fixture(src,dpi,True,False,'urf',stress=True)
        print(f'{dpi} dpi synthetic RGB:',flush=True)
        for kib,exe in comp.items():
            t=time.perf_counter();subprocess.run([str(exe),str(src),str(out),'urf','1'],check=True);elapsed=time.perf_counter()-t
            data=out.read_bytes();modes,bands=verify(data,expected,w,h,m,True)
            print(f'  {kib:3} KiB: {len(data):9,} B, {bands:4} bands, {elapsed:.3f}s host; exact pixels',flush=True)
