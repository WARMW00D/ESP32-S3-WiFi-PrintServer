"""Compare compact PackBits output against the previous specialized path."""
from pathlib import Path
import tempfile, subprocess
from pclxl_roundtrip import fixture
from stream_accel_roundtrip import gray_fixture
ROOT=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
    d=Path(td)
    ref,new=d/'ref',d/'new'
    cmd=['g++','-std=c++17','-Os','-Wall','-Wextra','-Werror','-I',str(ROOT),str(ROOT/'tests/stream_accel_native.cpp')]
    subprocess.run(cmd+['-DMOBILE_PRINT_COMPACT_PACKBITS=0','-o',str(ref)],check=True)
    subprocess.run(cmd+['-o',str(new)],check=True)
    subprocess.run(['size',str(ref),str(new)],check=True)
    for dpi,color in [(600,True),(600,False),(1200,False)]:
        for fmt in ['urf','pwg']:
            src=d/'input'
            if fmt=="urf" and not color: gray_fixture(src,dpi,fmt)
            else: fixture(src,dpi,color,False,fmt,stress=color)
            for lang in (['xl','ps','pcl5'] if dpi==600 else ['xl','ps']):
                a,b=d/'a',d/'b'
                args=[fmt,str(int(color)),lang,'4096']
                subprocess.run([str(ref),str(src),str(a),*args],check=True,capture_output=True)
                subprocess.run([str(new),str(src),str(b),*args],check=True,capture_output=True)
                assert a.read_bytes()==b.read_bytes(),(dpi,fmt,lang)
                print('PASS',dpi,fmt,lang,'RGB' if color else 'mono',a.stat().st_size,flush=True)
