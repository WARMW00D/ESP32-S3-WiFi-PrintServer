#pragma once
#include <stdint.h>
#include <stddef.h>
#if defined(ARDUINO_ARCH_ESP32)
#include "sdkconfig.h"
#endif
// Use the encoder shipped with recent Arduino ESP32 cores; older cores
// keep all lossless paths available. Native tests can supply a test encoder.
#if defined(MOBILE_PRINT_JPEG_TEST)
#define MOBILE_PRINT_HAS_JPEG 1
#elif defined(ARDUINO_ARCH_ESP32) && defined(CONFIG_IDF_TARGET_ESP32S3) && __has_include("esp_jpeg_enc.h")
#include "esp_jpeg_enc.h"
#define MOBILE_PRINT_HAS_JPEG 1
#else
#define MOBILE_PRINT_HAS_JPEG 0
#endif

namespace mobileprint {
inline bool jpegPhotoCandidate(const uint8_t* rgb,size_t width,size_t height) {
    if(width<64 || height<8)return false;
    size_t chroma=0,neutralDark=0,total=0;
    for(size_t p=0;p<width*height;p+=4) {
        const uint8_t* c=rgb+p*3;
        unsigned hi=c[0],lo=c[0];
        for(unsigned j=1;j<3;++j){if(c[j]>hi)hi=c[j];if(c[j]<lo)lo=c[j];}
        if(hi-lo>=24)++chroma;
        if(hi<190 && hi-lo<12)++neutralDark;
        ++total;
    }
    // Conservative heuristic, not document classification: prefer color
    // areas and keep bands with substantial neutral dark text lossless.
    return chroma*8>=total && neutralDark*20<=total;
}
#if defined(MOBILE_PRINT_JPEG_TEST)
size_t encodeRasterJpeg(const uint8_t*,unsigned,unsigned,uint8_t*,size_t);
#elif MOBILE_PRINT_HAS_JPEG
inline size_t encodeRasterJpeg(const uint8_t* rgb,unsigned w,unsigned h,uint8_t* out,size_t cap) {
    if(!rgb||!out||!w||!h||!cap||(reinterpret_cast<uintptr_t>(rgb)&15))return 0;
    jpeg_enc_config_t cfg=DEFAULT_JPEG_ENC_CONFIG();
    cfg.width=w;cfg.height=h;cfg.src_type=JPEG_PIXEL_FORMAT_RGB888;
    cfg.subsampling=JPEG_SUBSAMPLE_444;cfg.quality=90;cfg.task_enable=false;
    jpeg_enc_handle_t enc=nullptr;
    if(jpeg_enc_open(&cfg,&enc)!=JPEG_ERR_OK||!enc)return 0;
    int n=0;
    auto err=jpeg_enc_process(enc,rgb,int(size_t(w)*h*3),out,int(cap),&n);
    jpeg_enc_close(enc);
    if(err!=JPEG_ERR_OK||n<4||size_t(n)>cap)return 0;
    return out[0]==0xff&&out[1]==0xd8&&out[n-2]==0xff&&out[n-1]==0xd9?size_t(n):0;
}
#else
inline size_t encodeRasterJpeg(const uint8_t*,unsigned,unsigned,uint8_t*,size_t){return 0;}
#endif
}
