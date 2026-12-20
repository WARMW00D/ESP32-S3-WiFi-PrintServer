"""JPEG wrapper test with host Pillow encoder. Firmware codec is SDK-specific."""
import pathlib, tempfile, subprocess, re, base64, io, struct, random, shutil, zlib, os
from PIL import Image
from pclxl_roundtrip import ROOT,runs,decode_delta,unpack_rle

def fixture(p):
    w,h,m=2481,3508,75;ow=w-2*m;white=b'\xff'*(w*3);rows={}
    rng=random.Random(137)
    for y in range(m+10,m+58):
        r=bytearray(white)
        for x in range(m+30,m+630):
            # colored, noisy, photo-like content with no dark neutral pixels
            r[x*3:x*3+3]=bytes((max(0,min(255,195+rng.randint(-38,38))),
                  max(0,min(255,95+(x%61)+rng.randint(-25,25))),max(0,min(255,45+rng.randint(-30,30)))))
        rows[y]=bytes(r)
    for y in range(m+74,m+84): # neutral text-like, JPEG must not be used
        r=bytearray(white)
        r[(m+15)*3:(m+115)*3]=b'\0'*300;rows[y]=bytes(r)
    hdr=bytearray(32);hdr[0]=24;hdr[1]=1;struct.pack_into('>III',hdr,12,w,h,300)
    with p.open('wb') as f:
        f.write(b'UNIRAST\0'+struct.pack('>I',1)+hdr);y=0
        while y<h:
            row=rows.get(y,white);rep=1
            while rep<256 and y+rep<h and rows.get(y+rep,white)==row:rep+=1
            f.write(bytes([rep-1])+runs(row,3));y+=rep
    return rows,w,h,m

def xl_rects(b):
    i=b.index(b'\n',b.index(b') HP-PCL XL;'))+1;attrs={};value=None;cursor=None;image=None;last=None
    while i<len(b):
        tag=b[i];i+=1
        if tag==0xc0:value=b[i];i+=1
        elif tag==0xc1:value=int.from_bytes(b[i:i+2],'little');i+=2
        elif tag==0xd1:value=struct.unpack_from('<HH',b,i);i+=4
        elif tag==0xf8:attrs[b[i]]=value;i+=1
        elif tag==0xfa:
            n=int.from_bytes(b[i:i+4],'little');i+=4;body=b[i:i+n];i+=n
            assert last[0]==0xb1 and image
            mode=last[1][101];x,y,w,h=image;line,bh=last[1][109],last[1][99];assert line==0 and bh==h
            if mode==2:
                jpg=Image.open(io.BytesIO(body));assert jpg.size==(w,h);raw=jpg.convert('RGB').tobytes()
            elif mode==3:raw=b''.join(decode_delta(body,w*3,h))
            else:
                stride=(w*3+3)//4*4
                rawpad=body if mode==0 else unpack_rle(body,stride*h)
                raw=b''.join(rawpad[k*stride:k*stride+w*3] for k in range(h))
            yield x,y,w,h,raw,mode==2
        elif 0x40<=tag<=0xbf:
            if tag==0x6b:cursor=attrs[76]
            elif tag==0xb0:image=(*cursor,attrs[108],attrs[107])
            elif tag==0xb2:image=None
            last=(tag,attrs);attrs={}
        else:raise AssertionError(hex(tag))

def ps_rects(b,h,m):
    pat=rb'gsave 18 18 translate (\d+) 72 mul (\d+) div (\d+) 72 mul \d+ div translate (\d+) 72 mul \d+ div (\d+) 72 mul \d+ div scale\n/\w+ setcolorspace\n/A85 currentfile /ASCII85Decode filter def\n/Rsrc A85 /(\w+) filter def\n[^\n]+ image\n(.*?)~>'
    for a in re.finditer(pat,b,re.S):
        x,dpi,bottom,iw,ih=map(int,a.groups()[:5]);flt=a[6];body=base64.a85decode(a[7])
        if flt==b'DCTDecode':
            j=Image.open(io.BytesIO(body));assert j.size==(iw,ih);raw=j.convert('RGB').tobytes()
        elif flt==b'FlateDecode':raw=zlib.decompress(body)
        else:
            assert flt==b'RunLengthDecode' and body[-1]==128
            raw=unpack_rle(body[:-1],iw*ih*3)
        yield x+m,h-m-bottom-ih,iw,ih,raw,flt==b'DCTDecode'

def verify(rects,rows,w,h,m,expect_jpeg=True):
    seen=set();jpeg=0;exact=0;err=0;pixels=0
    for x,y,iw,ih,raw,lossy in rects:
        assert m<=x<x+iw<=w-m and m<=y<y+ih<=h-m
        assert len(raw)==iw*ih*3
        jpeg+=int(lossy);exact+=int(not lossy)
        for k in range(ih):
            assert y+k not in seen;seen.add(y+k)
            orig=rows.get(y+k,b'\xff'*(w*3))
            assert all(c==255 for c in orig[:x*3]+orig[(x+iw)*3:])
            a=orig[x*3:(x+iw)*3];b=raw[k*iw*3:(k+1)*iw*3]
            if lossy:
                assert y+k<m+58 # neutral rows must remain lossless
                err+=sum(abs(i-j) for i,j in zip(a,b));pixels+=len(a)
            else:assert a==b
    assert set(rows).issubset(seen) and exact
    assert bool(jpeg)==expect_jpeg
    if pixels:assert err/pixels<18,(err/pixels,jpeg,exact)
    return jpeg,exact,err/pixels if pixels else 0
with tempfile.TemporaryDirectory() as d:
    p=pathlib.Path(d);exe=p/'jpeg';src=p/'src';out=p/'out'
    subprocess.check_call(['g++','-std=c++11','-O2','-I',str(ROOT),str(ROOT/'tests/jpeg_encoder_native.cpp'),'-o',str(exe)])
    rows,w,h,m=fixture(src)
    for lang in ['xl','ps']:
        subprocess.check_call([str(exe),str(src),str(out),lang]);b=out.read_bytes()
        print(lang,verify(xl_rects(b) if lang=='xl' else ps_rects(b,h,m),rows,w,h,m),len(b))
        if lang=='ps' and shutil.which('gs'):
            subprocess.check_call(['gs','-q','-dBATCH','-dNOPAUSE','-sDEVICE=nullpage',str(out)])
        subprocess.check_call([str(exe),str(src),str(out),lang],env=dict(os.environ,RASTER_JPEG_FAIL="1"))
        b=out.read_bytes()
        print(lang,"JPEG failure fallback",verify(xl_rects(b) if lang=='xl' else ps_rects(b,h,m),rows,w,h,m,False))
