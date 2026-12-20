#define MOBILE_PRINT_JPEG_TEST 1
#include "PwgRaster.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
namespace mobileprint {
// Test only: host Pillow supplies a real baseline JPEG (quality 90, 4:4:4).
// ESP32 firmware uses the SDK encoder, not this implementation.
size_t encodeRasterJpeg(const uint8_t* rgb,unsigned w,unsigned h,uint8_t* out,size_t cap) {
    if(getenv("RASTER_JPEG_FAIL"))return 0;
    char name[]="/tmp/raster-jpeg-XXXXXX";
    int fd=mkstemp(name);if(fd<0)return 0;
    FILE* f=fdopen(fd,"wb");if(!f){close(fd);unlink(name);return 0;}
    size_t n=size_t(w)*h*3;
    bool ok=fwrite(rgb,1,n,f)==n;fclose(f);
    char cmd[1024];
    snprintf(cmd,sizeof(cmd),"python3 -c 'from PIL import Image; import sys; p=sys.argv[1]; Image.frombytes(\"RGB\",(int(sys.argv[2]),int(sys.argv[3])),open(p,\"rb\").read()).save(p+\".jpg\",quality=90,subsampling=0)' %s %u %u",name,w,h);
    char jpg[128];snprintf(jpg,sizeof(jpg),"%s.jpg",name);
    size_t bytes=0;
    if(ok && system(cmd)==0) {
      f=fopen(jpg,"rb");
      if(f){bytes=fread(out,1,cap,f);if(fgetc(f)!=EOF)bytes=0;fclose(f);}
    }
    unlink(name);unlink(jpg);return bytes;
}
}
static FILE* out;
static bool emit(const uint8_t* p,size_t n){return fwrite(p,1,n,out)==n;}
int main(int argc,char** argv){
    if(argc!=4)return 2;
    FILE* in=fopen(argv[1],"rb");out=fopen(argv[2],"wb");
    if(!in||!out)return 2;
    mobileprint::PwgRaster r(emit);
    r.setLanguage(!strcmp(argv[3],"ps")?mobileprint::OutputLanguage::PostScript:mobileprint::OutputLanguage::PclXL,false);
    r.setJpeg(true);r.setFormat(true);r.setColor(true);
    for(int c;(c=fgetc(in))!=EOF;){
      while(r.pending())if(!r.drain())goto bad;
      if(!r.feed(uint8_t(c)))goto bad;
    }
    while(r.pending())if(!r.drain())goto bad;
    if(!r.finish())goto bad;
    fprintf(stderr,"JPEG bands=%u\n",r.jpegBands());
    fclose(in);fclose(out);return r.jpegBands() || getenv("RASTER_JPEG_FAIL") ? 0:3;
bad:
    fprintf(stderr,"%s\n",r.error()?r.error():"unknown");return 1;
}
