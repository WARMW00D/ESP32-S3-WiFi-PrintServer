#!/usr/bin/env python3
"""Read-only IPP request filtering and profile verification (Python standard library)."""
import argparse, http.client, struct, time
from smart_home_smoke import attr

def decode(raw):
    if len(raw)<9: raise ValueError("Short IPP reply")
    major, minor, status, rid=struct.unpack_from(">BBHI",raw)
    if status: raise ValueError(f"IPP status {status:#06x}")
    groups={}; pos=8; group=0; depth=0; name=None
    while pos<len(raw):
        tag=raw[pos];pos+=1
        if tag==3:
            if depth: raise ValueError("Open collection")
            return rid,groups
        if tag<0x10:
            if depth: raise ValueError("Group inside collection")
            group=tag; name=None;continue
        n=struct.unpack_from(">H",raw,pos)[0];pos+=2
        k=raw[pos:pos+n].decode();pos+=n
        l=struct.unpack_from(">H",raw,pos)[0];pos+=2
        v=raw[pos:pos+l];pos+=l
        if len(v)!=l: raise ValueError("Short value")
        if not depth:
            if k:name=k
            if name is None: raise ValueError("Unnamed attribute")
            if tag==0x32 and l==9:v=struct.unpack(">IIB",v)
            elif tag in (0x21,0x23) and l==4:v=struct.unpack(">i",v)[0]
            elif tag in (0x34,0x37):v="<collection>"
            elif tag==0x22:v=bool(v[0])
            elif tag==0x12:v="<unknown>"
            else:v=v.decode("utf-8",errors="replace")
            groups.setdefault(group,{}).setdefault(name,[]).append(v)
        if tag==0x34:depth+=1
        elif tag==0x37:
            depth-=1
            if depth<0:raise ValueError("Bad collection end")
    raise ValueError("Missing end-of-attributes")

def query(host, names, rid):
    b=struct.pack(">BBHI",2,0,11,rid)+b"\x01"
    b+=attr(0x47,"attributes-charset","utf-8")+attr(0x48,"attributes-natural-language","en")
    b+=attr(0x45,"printer-uri",f"ipp://{host}:631/ipp/print")
    if names:
        for i,n in enumerate(names):b+=attr(0x44,"requested-attributes" if i==0 else "",n)
    c=http.client.HTTPConnection(host,631,timeout=20); start=time.perf_counter()
    try:
        c.request("POST","/ipp/print",b+b"\x03",{"Content-Type":"application/ipp"})
        r=c.getresponse();raw=r.read()
        if r.status!=200:raise ValueError(f"HTTP {r.status}")
    finally:c.close()
    reply_id, groups=decode(raw)
    if reply_id!=rid:raise ValueError("Request ID mismatch")
    if not all(k in groups.get(1,{}) for k in ("attributes-charset","attributes-natural-language")):raise ValueError("Missing operation attributes")
    print(f"{','.join(names or ['(omitted)']):45} {len(raw):5} bytes {(time.perf_counter()-start)*1000:7.1f} ms")
    return len(raw),groups.get(4,{})

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("host");p.add_argument("--repeat",type=int,default=3);a=p.parse_args()
    size,full=query(a.host,None,1)
    names=["printer-name","printer-state"]
    for i in range(a.repeat):
        n,small=query(a.host,names,2+i)
        assert set(small)==set(names) and n<size,"Filtering failed"
    _,coll=query(a.host,["media-col-database"],100)
    assert set(coll)<= {"media-col-database"}
    _,all_attrs=query(a.host,["all","printer-name"],101)
    assert set(all_attrs)==set(full),"all should return the full supported set (if state stable)"
    _,unknown=query(a.host,["unknown-test-attribute"],102);assert not unknown
    for name in ("printer-name","printer-resolution-supported","printer-resolution-default","urf-supported","sides-supported","media-supported","printer-input-tray","printer-output-tray","printer-supply-description","printer-supply"):
        print(f"{name}: {full.get(name,'unavailable')}")
    assert all(v[0] in (600,1200) for v in full.get("printer-resolution-supported",[]))
    print("PASS: IPP filtering and profile")
if __name__=="__main__":main()
