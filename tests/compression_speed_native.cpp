#include "PwgRaster.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <vector>
#include <random>
#include <algorithm>
#include <cstring>
// Compile against the current tree or a preceding release with -I.
// Each run produces a deterministic binary stream and native CPU timings.
using namespace mobileprint;
static uint64_t ns(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
int main(int argc,char** argv){
  assert(argc==2);FILE* f=fopen(argv[1],"wb");assert(f);
  std::mt19937 rnd(1330);
  uint16_t hash[2048];
  std::vector<uint8_t> v(65535),encoded(v.size()*2+8);
  const char* names[]={"uniform","stripes","gradient","random","mixed","repeat-row"};
  for(unsigned kind=0;kind<6;++kind){
    for(size_t i=0;i<v.size();++i){
      unsigned x=i%4095,y=i/4095;
      switch(kind){
      case 0:v[i]=255;break;
      case 1:v[i]=((x/51)%2)?uint8_t(y):255;break;
      case 2:v[i]=uint8_t(x/3+y);break;
      case 3:v[i]=uint8_t(rnd());break;
      case 4:v[i]=x%400<320?255:uint8_t(rnd());break;
      default:v[i]=y?v[x]:uint8_t(rnd());break;
      }
    }
    size_t result=0;
    uint64_t t=ns();
    for(unsigned rep=0;rep<100;++rep){
      result=0;
      assert(rasterDeflate(v.data(),v.size(),4095,hash,[&](uint8_t c){encoded[result++]=c;return true;}));
    }
    auto elapsed=ns()-t;
    printf("Flate %-10s %6zu bytes %9.3f ms/100\n",names[kind],result,elapsed/1e6);
    assert(fwrite(encoded.data(),1,result,f)==result);
  }
  std::vector<uint8_t> seed(30001),row(seed.size()),delta(seed.size()*2+8);
  for(unsigned kind=0;kind<4;++kind){
    for(size_t i=0;i<row.size();++i){seed[i]=uint8_t(rnd());row[i]=kind==0?seed[i]:kind==1?(i%271?seed[i]:uint8_t(rnd())):kind==2?(i%9?uint8_t(rnd()):seed[i]):uint8_t(rnd());}
    for(bool xl:{false,true}){
      size_t n=0;uint64_t t=ns();
      for(unsigned rep=0;rep<1500;++rep)
        n=xl?xlDeltaBytes(row.data(),seed.data(),row.size(),delta.data(),delta.size()):deltaRow(row.data(),seed.data(),row.size(),delta.data(),delta.size());
      printf("%s delta case %u: %6zu bytes %9.3f ms/1500\n",xl?"XL ":"PCL",kind,n,(ns()-t)/1e6);
      assert(n<=delta.size()&&fwrite(delta.data(),1,n,f)==n);
    }
  }
  // Randomized bounded inputs around match/window/tail and capacity boundaries.
  // Emit the full output plus success sizes so the reference comparison also
  // checks byte-for-byte compatibility, including failure caps and null seeds.
  for(unsigned test=0;test<400;++test){
    size_t len=test<260?test:1+rnd()%65535;v.resize(len);
    for(size_t i=0;i<len;++i)v[i]=(i&&rnd()%4)?v[i-1]:uint8_t(rnd());
    size_t stride=1+rnd()%35000;encoded.resize(len*2+32);
    size_t n=0;assert(rasterDeflate(v.data(),len,stride,hash,[&](uint8_t c){encoded[n++]=c;return true;}));
    assert(fwrite(&n,sizeof(n),1,f)==1&&fwrite(encoded.data(),1,n,f)==n);
    for(size_t cap:{size_t(0),size_t(1),size_t(2),len/4,len*2+8}){
      n=xlDeltaBytes(v.data(),nullptr,len,encoded.data(),cap);
      assert(n==xlDeltaBytes(v.data(),nullptr,len,nullptr,cap));
      assert(fwrite(&n,sizeof(n),1,f)==1);
      if(n<=cap)assert(fwrite(encoded.data(),1,n,f)==n);
    }
  }
  fclose(f);
}
