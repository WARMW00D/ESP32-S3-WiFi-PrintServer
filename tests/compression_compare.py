"""Compare lossless compression bytes and native timings against a previous source tree."""
import pathlib, subprocess, tempfile, argparse
ROOT=pathlib.Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('previous',type=pathlib.Path,help='directory containing previous PwgRaster.h')
a=p.parse_args()
with tempfile.TemporaryDirectory() as d:
    d=pathlib.Path(d)
    for name,root in [('previous',a.previous.resolve()),('current',ROOT)]:
        exe=d/name
        subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-I'+str(root),str(ROOT/'tests/compression_speed_native.cpp'),'-o',str(exe)],check=True)
        print(name,flush=True)
        subprocess.run([str(exe),str(d/(name+'.bin'))],check=True)
    assert (d/'previous.bin').read_bytes()==(d/'current.bin').read_bytes()
    print('PASS: identical compressed bytes and bounded cases (native timings only)')
