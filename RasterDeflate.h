#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "PclXlCompression.h"

namespace mobileprint {
  // RFC 1951 fixed Huffman symbols: (reversed code << 4) | bit count.
  // Read-only tables avoid reversing every literal on the CPU.
static constexpr uint16_t deflateFixedCode[288]={
    0x00c8,0x08c8,0x04c8,0x0cc8,0x02c8,0x0ac8,0x06c8,0x0ec8,0x01c8,0x09c8,0x05c8,0x0dc8,
    0x03c8,0x0bc8,0x07c8,0x0fc8,0x0028,0x0828,0x0428,0x0c28,0x0228,0x0a28,0x0628,0x0e28,
    0x0128,0x0928,0x0528,0x0d28,0x0328,0x0b28,0x0728,0x0f28,0x00a8,0x08a8,0x04a8,0x0ca8,
    0x02a8,0x0aa8,0x06a8,0x0ea8,0x01a8,0x09a8,0x05a8,0x0da8,0x03a8,0x0ba8,0x07a8,0x0fa8,
    0x0068,0x0868,0x0468,0x0c68,0x0268,0x0a68,0x0668,0x0e68,0x0168,0x0968,0x0568,0x0d68,
    0x0368,0x0b68,0x0768,0x0f68,0x00e8,0x08e8,0x04e8,0x0ce8,0x02e8,0x0ae8,0x06e8,0x0ee8,
    0x01e8,0x09e8,0x05e8,0x0de8,0x03e8,0x0be8,0x07e8,0x0fe8,0x0018,0x0818,0x0418,0x0c18,
    0x0218,0x0a18,0x0618,0x0e18,0x0118,0x0918,0x0518,0x0d18,0x0318,0x0b18,0x0718,0x0f18,
    0x0098,0x0898,0x0498,0x0c98,0x0298,0x0a98,0x0698,0x0e98,0x0198,0x0998,0x0598,0x0d98,
    0x0398,0x0b98,0x0798,0x0f98,0x0058,0x0858,0x0458,0x0c58,0x0258,0x0a58,0x0658,0x0e58,
    0x0158,0x0958,0x0558,0x0d58,0x0358,0x0b58,0x0758,0x0f58,0x00d8,0x08d8,0x04d8,0x0cd8,
    0x02d8,0x0ad8,0x06d8,0x0ed8,0x01d8,0x09d8,0x05d8,0x0dd8,0x03d8,0x0bd8,0x07d8,0x0fd8,
    0x0139,0x1139,0x0939,0x1939,0x0539,0x1539,0x0d39,0x1d39,0x0339,0x1339,0x0b39,0x1b39,
    0x0739,0x1739,0x0f39,0x1f39,0x00b9,0x10b9,0x08b9,0x18b9,0x04b9,0x14b9,0x0cb9,0x1cb9,
    0x02b9,0x12b9,0x0ab9,0x1ab9,0x06b9,0x16b9,0x0eb9,0x1eb9,0x01b9,0x11b9,0x09b9,0x19b9,
    0x05b9,0x15b9,0x0db9,0x1db9,0x03b9,0x13b9,0x0bb9,0x1bb9,0x07b9,0x17b9,0x0fb9,0x1fb9,
    0x0079,0x1079,0x0879,0x1879,0x0479,0x1479,0x0c79,0x1c79,0x0279,0x1279,0x0a79,0x1a79,
    0x0679,0x1679,0x0e79,0x1e79,0x0179,0x1179,0x0979,0x1979,0x0579,0x1579,0x0d79,0x1d79,
    0x0379,0x1379,0x0b79,0x1b79,0x0779,0x1779,0x0f79,0x1f79,0x00f9,0x10f9,0x08f9,0x18f9,
    0x04f9,0x14f9,0x0cf9,0x1cf9,0x02f9,0x12f9,0x0af9,0x1af9,0x06f9,0x16f9,0x0ef9,0x1ef9,
    0x01f9,0x11f9,0x09f9,0x19f9,0x05f9,0x15f9,0x0df9,0x1df9,0x03f9,0x13f9,0x0bf9,0x1bf9,
    0x07f9,0x17f9,0x0ff9,0x1ff9,0x0007,0x0407,0x0207,0x0607,0x0107,0x0507,0x0307,0x0707,
    0x0087,0x0487,0x0287,0x0687,0x0187,0x0587,0x0387,0x0787,0x0047,0x0447,0x0247,0x0647,
    0x0147,0x0547,0x0347,0x0747,0x0038,0x0838,0x0438,0x0c38,0x0238,0x0a38,0x0638,0x0e38
  };
static constexpr uint8_t deflateDistanceCode[32]={0,16,8,24,4,20,12,28,2,18,10,26,6,22,14,30,1,17,9,25,5,21,13,29,3,19,11,27,7,23,15,31};

// Small bounded zlib encoder (RFC 1950/1951), fixed Huffman + LZ77.
// Input is a complete <=65535 byte raster band. No heap/ROM API dependency;
// caller provides a 2048-entry hash table and an output byte sink.
template<class Sink> bool rasterDeflate(const uint8_t* src,size_t n,size_t stride,uint16_t* hash,Sink sink) {
  if(n>65535 || !stride)return false;
  memset(hash,0,2048*sizeof(*hash));
  uint32_t bits=0;unsigned count=0;bool ok=true;
  auto byte=[&](uint8_t b){if(ok)ok=sink(b);};
  auto put=[&](unsigned v,unsigned k){
    bits|=uint32_t(v)<<count;count+=k;
    while(count>=8){byte(uint8_t(bits));bits>>=8;count-=8;}
  };
  auto symbol=[&](unsigned v){
    const uint16_t code=deflateFixedCode[v];put(code>>4,code&15u);
  };
  static const uint16_t lb[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
  static const uint8_t le[]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
  static const uint16_t db[]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
  static const uint8_t de[]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
  auto slot=[&](size_t p){return (unsigned(src[p])*251u+unsigned(src[p+1])*31u+src[p+2])&2047u;};
  byte(0x78);byte(0x01);put(3,3); // final fixed-Huffman block
  for(size_t p=0;p<n && ok;){
    size_t best=0,dist=0,limit=n-p<258?n-p:258;
    unsigned currentSlot=0;
    auto match=[&](size_t d){
      if(!d||d>p||d>32768||limit<3)return;
      if(best==limit && d>=dist)return; // cannot beat the length or tie-break
      if(best>=3 && d>=dist && src[p+best-1]!=src[p+best-1-d])return;
      if(src[p]!=src[p-d]||src[p+1]!=src[p-d+1]||src[p+2]!=src[p-d+2])return;
      size_t k=rasterEqualPrefix(src+p,src+p-d,3,limit);
      if(k>best || (k==best && d<dist)){best=k;dist=d;}
    };
    if(limit>=3){
      match(1);match(3);match(stride);
      currentSlot=slot(p);
      const uint16_t prev=hash[currentSlot];
      if(prev)match(p-(size_t(prev)-1));
    }
    const size_t consumed=best>=3?best:1;
    if(best>=3){
      // Binary search the same RFC code ranges (including 258 -> 285).
      auto code=[](const uint16_t* bases,unsigned hi,size_t value){
        unsigned lo=0;
        while(lo<hi){unsigned mid=(lo+hi+1)/2;if(bases[mid]<=value)lo=mid;else hi=mid-1;}
        return lo;
      };
      unsigned l=best<=10?unsigned(best-3):code(lb,28,best);
      unsigned d=dist<=4?unsigned(dist-1):code(db,29,dist);
      symbol(257+l);put(unsigned(best-lb[l]),le[l]);
      put(deflateDistanceCode[d],5);put(unsigned(dist-db[d]),de[d]);
    }else symbol(src[p]);
    // Rolling three-byte hash: one new source byte per position.
    // Keep every original table update, including overlapping matches.
    if(limit>=3 && consumed==1)hash[currentSlot]=uint16_t(p+1);
    else if(p+2<n){
      unsigned a=src[p],b=src[p+1];
      for(size_t q=p;q<p+consumed&&q+2<n;++q){
        unsigned c=src[q+2];
        hash[(a*251u+b*31u+c)&2047u]=uint16_t(q+1);
        a=b;b=c;
      }
    }
    p+=consumed;
  }
  symbol(256);if(count)byte(uint8_t(bits));
  uint32_t a=1,b=0;
  // Adler-32 reduction after bounded batches, rather than modulo-like
  // branches per byte. NMAX=5552 keeps both accumulators within uint32_t.
  for(size_t p=0;p<n;){
    const size_t end=p+(n-p<5552?n-p:5552);
    while(end-p>=4){
      const uint32_t x=src[p],y=src[p+1],z=src[p+2],w=src[p+3];
      b+=4*a+4*x+3*y+2*z+w;a+=x+y+z+w;p+=4;
    }
    while(p<end){a+=src[p++];b+=a;}
    a%=65521u;b%=65521u;
  }
  byte(uint8_t(b>>8));byte(uint8_t(b));byte(uint8_t(a>>8));byte(uint8_t(a));
  return ok;
}
}
