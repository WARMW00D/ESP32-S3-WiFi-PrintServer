#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace mobileprint {
// Compare complete words only inside the available range. memcpy also
// supports unaligned RGB crop starts and unaligned LZ77 candidates.
inline uint32_t rasterWord(const uint8_t* p) {
  uint32_t v;memcpy(&v,p,sizeof(v));return v;
}
inline size_t rasterEqualPrefix(const uint8_t* src,const uint8_t* seed,size_t pos,size_t n) {
  // Common case: long unchanged runs. Handle short/mismatching fragments
  // byte-wise, preserving the exact first differing byte.
  if(pos==n)return pos;
  if(seed){
    if(src[pos]!=seed[pos])return pos;
    while(n-pos>=4 && rasterWord(src+pos)==rasterWord(seed+pos))pos+=4;
    while(pos<n && src[pos]==seed[pos])++pos;
  }else{
    if(src[pos])return pos;
    while(n-pos>=4 && rasterWord(src+pos)==0)pos+=4;
    while(pos<n && src[pos]==0)++pos;
  }
  return pos;
}

// XL protocol 2.1: little-endian 16-bit count per row, no alignment
// padding in DeltaRow. A null seed denotes the zero initial image row.
// Count-only mode (out==nullptr) allows choosing a band without extra buffers.
inline size_t xlDeltaBytes(const uint8_t* src,const uint8_t* seed,size_t n,
                           uint8_t* out,size_t cap) {
  size_t o=2,pos=0;
  if(cap<2)return cap+1;
  while(pos<n){
    size_t start=pos;
    while(start<n && src[start]==(seed?seed[start]:0))++start;
    if(start==n)break;
    size_t count=1;
    while(count<8 && start+count<n && src[start+count]!=(seed?seed[start+count]:0))++count;
    size_t offset=start-pos;
    const size_t ext=offset>=31?1+(offset-31)/255:0;
    if(1+ext+count>cap-o || o+1+ext+count-2>65535)return cap+1;
    if(out)out[o]=uint8_t(((count-1)<<5)|(offset<31?offset:31));
    ++o;
    if(offset>=31){
      offset-=31;
      while(offset>=255){if(out)out[o]=255;++o;offset-=255;}
      if(out)out[o]=uint8_t(offset);
      ++o;
    }
    if(out)memcpy(out+o,src+start,count);
    o+=count;pos=start+count;
  }
  if(out){out[0]=uint8_t(o-2);out[1]=uint8_t((o-2)>>8);}
  return o;
}
struct XlSpan { size_t left,right; bool empty()const{return left==right;} };
// Byte-aligned pixel ranges: RGB groups of three, monochrome groups of one
// packed byte. All-white padding bits in the mono row are already set to 1.
inline XlSpan xlNonWhite(const uint8_t* p,size_t n,size_t pixelBytes){
  size_t a=0,b=n;
  // Skip uniform space four bytes at a time; memcpy avoids unaligned
  // access and the result is independent of host endianness.
  while(b-a>=4){uint32_t w;memcpy(&w,p+a,4);if(w!=0xffffffffu)break;a+=4;}
  while(a<b&&p[a]==255)++a;
  if(a==b)return {n,n};
  while(b-a>=4){uint32_t w;memcpy(&w,p+b-4,4);if(w!=0xffffffffu)break;b-=4;}
  while(b>a&&p[b-1]==255)--b;
  a-=a%pixelBytes;b=(b+pixelBytes-1)/pixelBytes*pixelBytes;
  return {a,b};
}
}
