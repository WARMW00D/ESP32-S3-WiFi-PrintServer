"""1200 dpi encoder pixel verification and PCL5 rejection."""
import pathlib, subprocess, tempfile, struct
from pclxl_roundtrip import fixture, verify, runs
from other_roundtrip import ps_rects, compare_rects
ROOT=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td)
    xl,other,src,out=[d/x for x in ('xl','other','src','out')]
    for name,exe in [('pclxl_encoder_native.cpp',xl),('other_encoder_native.cpp',other)]:
        subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-I',str(ROOT),str(ROOT/'tests'/name),'-o',str(exe)],check=True)
    for color,fmt in [(False,'pwg'),(False,'urf'),(True,'urf'),(True,'pwg')]:
        expected,w,h,m=fixture(src,1200,color,False,fmt if color else 'pwg',stress=color)
        if fmt=='urf' and not color:
            head=bytearray(32);head[0]=8;head[1]=0
            struct.pack_into('>III',head,12,w,h,1200)
            white=b'\xff'*w
            with src.open('wb') as f:
                f.write(b'UNIRAST\0'+struct.pack('>I',1)+head)
                y=0
                while y<h:
                    if y in expected:
                        row=expected[y]
                        gray=bytearray(white)
                        for x in range(w-2*m):
                            if not row[x//8] & (128>>(x%8)):gray[x+m]=0
                        f.write(b'\0'+runs(gray,1));y+=1
                    else:
                        count=1
                        while count<256 and y+count<h and y+count not in expected:count+=1
                        f.write(bytes([count-1,128]));y+=count
        args=[str(src),str(out),fmt,str(int(color))]
        subprocess.run([str(xl)]+args,check=True)
        p=out.read_bytes()
        assert b'RESOLUTION=1200' in p and b'\xd1\xb0\x04\xb0\x04\xf8\x89' in p
        verify(p,expected,w,h,m,color)
        subprocess.run([str(other)]+args+['ps'],check=True)
        p=out.read_bytes()
        assert b'/HWResolution [1200 1200]' in p
        compare_rects(ps_rects(p,h,m),expected,w,h,m,color)
        result=subprocess.run([str(other)]+args+['pcl5'],capture_output=True)
        assert result.returncode==1 and b'Resolution not advertised' in result.stderr and out.stat().st_size==0
        print(f'PASS: 1200 dpi {fmt} {"RGB" if color else "mono"} exact pixels (XL/PS); PCL5 rejects',flush=True)
