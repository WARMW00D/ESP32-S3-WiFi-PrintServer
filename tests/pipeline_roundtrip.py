"""Full loop/worker integration with bounded queues and mocked sockets/USB."""
import pathlib, subprocess, tempfile
from pclxl_roundtrip import fixture
ROOT=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    d=pathlib.Path(d);exe=d/'pipeline';src=d/'src'
    subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-pthread','-I'+str(ROOT/'tests/shim'),'-I'+str(ROOT),str(ROOT/'tests/ipp_pipeline_native.cpp'),'-o',str(exe)],check=True)
    for dpi,fmt in [(600,'urf'),(1200,'pwg')]:
        fixture(src,dpi,True,False,fmt,stress=True)
        subprocess.run([str(exe),str(src),str(dpi),'image/urf' if fmt=='urf' else 'image/pwg-raster'],check=True)
