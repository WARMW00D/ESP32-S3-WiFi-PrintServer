#pragma once
// Streaming PWG/URF -> PCL 5, PCL XL, PostScript: A4, 600/1200 dpi (legacy 300 decoder for native regression), simplex or duplex.
// Format reference: PWG 5102.4-2012, sections 4.2-4.4.
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "PrintLanguage.h"
#include "PclXlCompression.h"
#include "RasterDeflate.h"
#include "RasterClock.h"
#include "RasterTransferConfig.h"
#ifndef MOBILE_PRINT_STREAM_ACCEL
#define MOBILE_PRINT_STREAM_ACCEL 1
#endif
#ifndef MOBILE_PRINT_XL_BAND_KIB
#define MOBILE_PRINT_XL_BAND_KIB 32
#endif
static_assert(MOBILE_PRINT_XL_BAND_KIB==32||MOBILE_PRINT_XL_BAND_KIB==64||MOBILE_PRINT_XL_BAND_KIB==128||MOBILE_PRINT_XL_BAND_KIB==256,"XL band size must be 32/64/128/256 KiB");
#ifndef MOBILE_PRINT_PCL5_RGB_BANDS
#define MOBILE_PRINT_PCL5_RGB_BANDS 0
#endif
#ifndef MOBILE_PRINT_PCL5_BANDS
#define MOBILE_PRINT_PCL5_BANDS 1
#endif
#ifndef MOBILE_PRINT_PS_BANDS
#define MOBILE_PRINT_PS_BANDS 1
#endif
#ifndef MOBILE_PRINT_PS_FLATE
#define MOBILE_PRINT_PS_FLATE 1
#endif
#include <stdlib.h>
#if defined(ARDUINO_ARCH_ESP32)
#include "esp_heap_caps.h"
#endif
#ifndef MOBILE_PRINT_XL_ADAPTIVE
#define MOBILE_PRINT_XL_ADAPTIVE 1
#endif

#ifndef MOBILE_PRINT_COLOR_DELTA
#define MOBILE_PRINT_COLOR_DELTA 1
#endif

namespace mobileprint {
inline uint32_t be32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | p[3];
}

// PCL compression method 2 (TIFF PackBits). Control byte 0..127 means
// 1..128 literal bytes follow; 129..255 means repeat the next byte
// 257-control times (2..128). Output never exceeds n + ceil(n / 128).
#ifndef MOBILE_PRINT_COMPACT_PACKBITS
#define MOBILE_PRINT_COMPACT_PACKBITS 1
#endif
#if MOBILE_PRINT_COMPACT_PACKBITS
inline __attribute__((noinline)) size_t packBitsImpl(const uint8_t *in, size_t n, uint8_t *out) {
  size_t i = 0, o = 0;
  while (i < n) {
    size_t run = 1;
    while (i + run < n && run < 128 && in[i + run] == in[i]) ++run;
    if (run >= 2) {
      if (out) { out[o] = uint8_t(257 - run); out[o+1] = in[i]; }
      o += 2;
      i += run;
      continue;
    }
    // Literal block: stop before a run of three equal bytes (cheaper as a run).
    const size_t start = i;
    size_t len = 0;
    while (i < n && len < 128) {
      if (i + 2 < n && in[i] == in[i + 1] && in[i] == in[i + 2]) break;
      ++i; ++len;
    }
    if (out) { out[o] = uint8_t(len - 1); memcpy(out + o + 1, in + start, len); }
    o += 1 + len;
  }
  return o;
}

inline size_t packBits(const uint8_t* in,size_t n,uint8_t* out) {
  return packBitsImpl(in,n,out);
}
inline size_t packBitsSize(const uint8_t* in,size_t n) {
  return packBitsImpl(in,n,nullptr);
}

#else
template<bool Emit> inline size_t packBitsImpl(const uint8_t *in, size_t n, uint8_t *out) {
  size_t i = 0, o = 0;
  while (i < n) {
    size_t run = 1;
    while (i + run < n && run < 128 && in[i + run] == in[i]) ++run;
    if (run >= 2) {
      if (Emit) { out[o] = uint8_t(257 - run); out[o+1] = in[i]; }
      o += 2;
      i += run;
      continue;
    }
    // Literal block: stop before a run of three equal bytes (cheaper as a run).
    const size_t start = i;
    size_t len = 0;
    while (i < n && len < 128) {
      if (i + 2 < n && in[i] == in[i + 1] && in[i] == in[i + 2]) break;
      ++i; ++len;
    }
    if (Emit) { out[o] = uint8_t(len - 1); memcpy(out + o + 1, in + start, len); }
    o += 1 + len;
  }
  return o;
}

inline size_t packBits(const uint8_t* in,size_t n,uint8_t* out) {
  return packBitsImpl<true>(in,n,out);
}
inline size_t packBitsSize(const uint8_t* in,size_t n) {
  return packBitsImpl<false>(in,n,nullptr);
}

#endif

// Pack exactly the same black bits as the scalar reference. No extra
// staging buffers: direct input, one output write per group of 8 pixels.
inline void rasterMonoBits(const uint8_t* src,uint8_t* dst,uint32_t width,
                           uint32_t margin,uint32_t row,uint32_t depth,bool deviceK) {
  static const uint8_t bayer[4][4]={{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
  uint32_t x=0;
#if MOBILE_PRINT_STREAM_ACCEL
  if(depth==1) {
    const unsigned shift=margin&7u;
    const uint8_t* p=src+(margin>>3);
    const uint8_t polarity=deviceK?0:255;
    for(;width-x>=8;x+=8,++p) {
      // The next byte is read only when eight valid source bits straddle it.
      const uint8_t bits=shift?uint8_t((unsigned(p[0])<<shift)|(p[1]>>(8-shift))):p[0];
      dst[x>>3]=bits^polarity;
    }
  }else {
    const uint8_t* p=src+margin;
    const uint8_t* t=bayer[row&3u];
    const unsigned a=t[margin&3u]*16u+8u,b=t[(margin+1)&3u]*16u+8u;
    const unsigned c=t[(margin+2)&3u]*16u+8u,d=t[(margin+3)&3u]*16u+8u;
    for(;width-x>=8;x+=8,p+=8) {
      dst[x>>3]=uint8_t((unsigned(p[0]<a)<<7)|(unsigned(p[1]<b)<<6)|
                        (unsigned(p[2]<c)<<5)|(unsigned(p[3]<d)<<4)|
                        (unsigned(p[4]<a)<<3)|(unsigned(p[5]<b)<<2)|
                        (unsigned(p[6]<c)<<1)|unsigned(p[7]<d));
    }
  }
  if(x==width)return;
  dst[x>>3]=0; // unused trailing bits must be zero before polarity inversion
#else
  memset(dst,0,(width+7)/8);
#endif
  for(;x<width;++x) {
    const uint32_t pos=x+margin;
    const bool bit=depth==1 ? (((src[pos>>3]&(0x80u>>(pos&7u)))!=0)==deviceK)
                            : src[pos]<unsigned(bayer[row&3u][pos&3u])*16u+8u;
    if(bit)dst[x>>3]|=uint8_t(0x80u>>(x&7u));
  }
}

// PCL method 3: replace up to 8 bytes relative to the preceding row.
// Return capacity+1 if the delta does not fit the caller's budget.
inline size_t deltaRow(const uint8_t *in, const uint8_t *seed, size_t n,
                       uint8_t *out, size_t capacity) {
  size_t pos = 0, o = 0;
  while (pos < n) {
    size_t start = pos;
    while (start < n && in[start] == seed[start]) ++start;
    if (start == n) break;
    size_t count = 1;
    while (count < 8 && start + count < n &&
           in[start + count] != seed[start + count]) ++count;
    size_t offset = start - pos;
    size_t ext = offset >= 31 ? 1 + (offset - 31) / 255 : 0;
    if (1 + ext + count > capacity - o) return capacity + 1;
    out[o++] = uint8_t(((count - 1) << 5) | (offset < 31 ? offset : 31));
    if (offset >= 31) {
      offset -= 31;
      while (offset >= 255) { out[o++] = 255; offset -= 255; }
      out[o++] = uint8_t(offset);
    }
    memcpy(out + o, in + start, count);
    o += count; pos = start + count;
  }
  // An explicit one-byte replacement also represents an identical row.
  // Avoid relying on printer-specific zero-length transfer behavior.
  if (!o && n) {
    if (capacity < 2) return capacity + 1;
    out[o++] = 0; out[o++] = in[0];
  }
  return o;
}

class PwgRaster {
 public:
  typedef bool (*Writer)(const uint8_t *, size_t);
  typedef bool (*ContextWriter)(void*, const uint8_t*,size_t);
  void setContextWriter(ContextWriter cb,void* context){contextWriter_=cb;context_=context;}
  struct Profile{uint64_t span=0,rle=0,delta=0,flate=0;};
  const Profile& timings()const{return timing_;}
  explicit PwgRaster(Writer writer) : writer_(writer) { reset(); }
  ~PwgRaster() { free(xlBand_); releaseRawBand(); releaseHighRes(); }
  PwgRaster(const PwgRaster&)=delete;
  PwgRaster& operator=(const PwgRaster&)=delete;
  void reset() {
    releaseHighRes(); releaseRawBand(); bandActive_=false; bandCount_=bandWhite_=pclRaw_=psFlate_=psRle_=psDouble_=0;timing_=Profile{};
    releaseXlBand(); xlAdaptive_=false; xlRawRows_=xlRleRows_=xlDeltaRows_=xlWhiteRows_=xlBands_=0;
    state_ = Sync; pos_ = rowPos_ = row_ = pages_ = repeat_ = run_ = 0;
    urf_ = false; expectedPages_ = 0; pixelPos_ = 0; colorPage_ = false;
    started_ = pageOpen_ = false; error_ = nullptr;
    outputWrites_=0; xlPeakCapacity_=0; outLen_ = 0; blankRows_ = 0; inputBytes_ = pclBytes_ = 0; mode2Rows_ = mode3Rows_ = 0; psTupleN_=0; psTuple_=0; psColumn_=0;
  }
  const char *error() const { return error_; }
  bool usbError() const { return error_ && strcmp(error_, "USB write failed") == 0; }
  bool pending() const { return state_ == Emit; }
  uint32_t pages() const { return pages_; }
  bool started() const { return started_; }
  uint64_t inputBytes() const { return inputBytes_; }
  uint64_t pclBytes() const { return pclBytes_; }
  uint32_t mode2Rows() const { return mode2Rows_; }
  uint32_t mode3Rows() const { return mode3Rows_; }
  uint32_t xlRawRows() const { return xlRawRows_; }
  uint32_t xlRleRows() const { return xlRleRows_; }
  uint32_t xlDeltaRows() const { return xlDeltaRows_; }
  uint32_t xlWhiteRows() const { return xlWhiteRows_; }
  uint32_t outputWrites()const{return outputWrites_;}
  size_t xlPeakCapacity()const{return xlPeakCapacity_;}
  static bool highResolutionAvailable(){
#if defined(ARDUINO_ARCH_ESP32)
    return heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)>=100000;
#else
    return true;
#endif
  }
  uint32_t xlBands() const { return xlBands_; }
  bool xlAdaptive() const { return xlAdaptive_; }
  bool bandsActive() const { return bandActive_; }
  uint32_t psDoublePassBands() const { return psDouble_; }
  uint32_t bands() const { return bandCount_; }
  uint32_t whiteRows() const { return bandWhite_; }
  uint32_t pclRawRows() const { return pclRaw_; }
  uint32_t psFlateBands() const { return psFlate_; }
  uint32_t psRleBands() const { return psRle_; }
  void setDuplex(const char *sides) {
    duplex_ = sides && strcmp(sides, "two-sided-long-edge") == 0 ? 1 :
              sides && strcmp(sides, "two-sided-short-edge") == 0 ? 2 : 0;
  }

  void setLanguage(OutputLanguage language, bool pjl=true) { language_=language; usePjl_=pjl; }
  OutputLanguage language() const { return language_; }
  void setResolutionMask(unsigned mask){resolutionMask_=mask;}
  void setColor(bool enable) { allowColor_ = enable; }
  void setFormat(bool urf) { format_ = urf ? 1 : 0; }

  // Caller must drain pending rows before feeding more input. Never retain a page.
  bool feed(uint8_t byte) {
    if (error_) return false;
    ++inputBytes_;
    switch (state_) {
      case Sync:
        if (!pos_) urf_ = byte == 'U';
        if ((format_ == 1) != urf_) return fail("Raster format does not match IPP document-format");
        if (pos_ < (urf_ ? 8u : 4u) && byte != uint8_t((urf_ ? "UNIRAST" : "RaS2")[pos_]))
          return fail("Invalid raster signature");
        if (++pos_ == (urf_ ? 8u : 4u)) { pos_ = 0; state_ = urf_ ? FileCount : Header; }
        break;
      case FileCount:
        header_[pos_++] = byte;
        if (pos_ == 4) {
          expectedPages_ = be32(header_);
          if (expectedPages_ > 1000 && expectedPages_ != UINT32_MAX) return fail("Too many declared pages");
          pos_ = 0; state_ = Header;
        }
        break;
      case Header:
        header_[pos_++] = byte;
        if (pos_ == (urf_ ? 32u : sizeof(header_))) {
          pos_ = 0; blankRows_ = 0;
          if (!openPage()) return false;
          row_ = 0; state_ = Repeat;
        }
        break;
      case Repeat:
        repeat_ = uint16_t(byte) + 1;
        if (repeat_ > height_ - row_) return fail("Row repeat exceeds page");
        rowPos_ = 0; state_ = Control;
        break;
      case Control:
        // PWG: 0..127 repeat count+1, 129..255 literal count 257-control.
        // 128 is not a valid PWG run (unlike extensions in some CUPS readers).
        if (byte == 128) {
          if (!urf_) return fail("Invalid PWG run");
          memset(rowData_ + rowPos_, 255, bytesPerLine_ - rowPos_);
          rowPos_ = bytesPerLine_; state_ = Emit; break;
        }
        literal_ = byte > 128;
        run_ = literal_ ? 257 - byte : byte + 1;
        if (size_t(run_) * pixelBytes_ > bytesPerLine_ - rowPos_) return fail("Run exceeds row");
        pixelPos_ = 0; state_ = Value;
        break;
      case Value:
        if (literal_) {
          rowData_[rowPos_++] = byte;
          if (++pixelPos_ == pixelBytes_) { pixelPos_ = 0; --run_; }
        } else {
          pixel_[pixelPos_++] = byte;
          if (pixelPos_ == pixelBytes_) {
            const size_t count=size_t(run_)*pixelBytes_;
            uint8_t* dst=rowData_+rowPos_;
            if(pixelBytes_==1 || (pixel_[0]==pixel_[1] && pixel_[1]==pixel_[2]))memset(dst,pixel_[0],count);
            else { // Replicate an RGB pattern by doubling non-overlapping spans.
              memcpy(dst,pixel_,pixelBytes_);
              for(size_t done=pixelBytes_;done<count;){
                size_t n=(count-done<done)?count-done:done;
                memcpy(dst+done,dst,n);done+=n;
              }
            }
            rowPos_+=count;run_=0;
          }
        }
        if (!run_) state_ = rowPos_ == bytesPerLine_ ? Emit : Control;
        break;
      case Emit: return fail("Decoder must drain before input");
    }
    return true;
  }

  // Consume up to the next emitted row. Literal RGB/gray packets are copied
  // directly from the existing input queue; no allocation or new staging.
  // On error consumed includes the byte rejected by the scalar parser.
  bool feedBlock(const uint8_t* data,size_t n,size_t& consumed) {
    consumed=0;
    if(error_)return false;
    while(consumed<n&&!pending()) {
#if MOBILE_PRINT_STREAM_ACCEL
      if(state_==Value && literal_) {
        const size_t remaining=size_t(run_)*pixelBytes_-pixelPos_;
        const size_t take=remaining<n-consumed?remaining:n-consumed;
        memcpy(rowData_+rowPos_,data+consumed,take);
        rowPos_+=take;inputBytes_+=take;consumed+=take;
        const size_t left=remaining-take;
        if(!left) {
          run_=0;pixelPos_=0;state_=rowPos_==bytesPerLine_?Emit:Control;
        }else if(pixelBytes_==1) {
          run_=uint16_t(left);pixelPos_=0;
        }else {
          run_=uint16_t((left+2)/3);pixelPos_=uint8_t(size_t(run_)*3-left);
        }
        continue;
      }
#endif
      if(!feed(data[consumed++]))return false;
    }
    return true;
  }

  // One physical row per call; the caller decides how many rows to drain
  // per loop() pass. Output is buffered, so a row rarely costs a USB write.
  bool drain() {
    if (error_) return false;
    if (state_ != Emit) return true;
    if (row_ >= margin_ && row_ < height_ - margin_) {
      const uint32_t outWidth = width_ - 2 * margin_;
      if (colorPage_ && language_ != OutputLanguage::Pcl5) {
        const uint8_t *rgb=rowData_+3*margin_;
        if (!otherRow(rgb,outWidth*3)) return false;
      } else if (colorPage_) {
        if(bandActive_) {
          if(!rawBandRow(rowData_+3*margin_,outWidth*3))return false;
        } else {
        // A continuous full-width raster preserves the delta seed across
        // buffer boundaries; white repeat rows are cheap Mode 3 data.
        if(!pcl5StreamRow(rowData_+3*margin_,outWidth*3))return false;
        }
      } else {
      const size_t count = (outWidth + 7) / 8;
      rasterMonoBits(rowData_,bits_,outWidth,margin_,row_,depth_,colorSpace_==3);
      if (language_ != OutputLanguage::Pcl5) {
        // Both PS DeviceGray and the XL indexed palette use 0=black, 1=white.
        for(size_t i=0;i<count;++i) bits_[i]^=255;
        if(!otherRow(bits_,count)) return false;
      } else if(bandActive_) {
        for(size_t i=0;i<count;++i)bits_[i]^=255;
        if(!rawBandRow(bits_,count))return false;
      } else {
      // PCL zero-fills the rest of a short row, so trailing white bytes are
      // dropped. Fully white rows are not sent at all: they are counted and
      // skipped with one Raster Y Offset before the next non-white row.
      size_t used = count;
      while (used && !bits_[used - 1]) --used;
      if (!used) ++blankRows_;
      else {
        char command[32];
        if (blankRows_) {
          int n = snprintf(command, sizeof(command), "\033*b%uY", unsigned(blankRows_));
          if (!write(reinterpret_cast<const uint8_t *>(command), size_t(n))) return false;
          blankRows_ = 0;
        }
        const size_t packed = profRle(bits_, used, packed_);
        int n = snprintf(command, sizeof(command), "\033*b%uW", unsigned(packed));
        if (!write(reinterpret_cast<const uint8_t *>(command), size_t(n)) ||
            !write(packed_, packed)) return false;
      }
      }
      }
    }
    ++row_;
    if (--repeat_) return true;
    if (row_ == height_) {
      blankRows_ = 0; // trailing white rows never need to be printed
      if(bandActive_) {
        if(!emitRawBand())return false;
        if(language_==OutputLanguage::PclXL) {
          if(!xlU16(1,0x31)||!xlOp(0x44))return false;
        }else if(!text(language_==OutputLanguage::Pcl5?"\f":"grestore\nshowpage\n"))return false;
      } else if (language_ == OutputLanguage::Pcl5) { if (!text("\033*rB\f")) return false; }
      else if (language_ == OutputLanguage::PclXL) {
        if(xlAdaptive_ ? !xlEndBandPage() : !xlOp(0xb2))return false;
        if(!xlU16(1,0x31) || !xlOp(0x44)) return false;
      } else if (!psEndRaster() || !text("grestore\nshowpage\n")) return false;
      pageOpen_ = false; ++pages_; state_ = Header;
    } else state_ = Repeat;
    return true;
  }

  bool finish() {
    if (error_) return false;
    if (!pages_ || state_ != Header || pos_ || (urf_ && expectedPages_ && expectedPages_ != UINT32_MAX && pages_ != expectedPages_)) return fail("Truncated or incomplete raster document");
    // Close the PCL language and the PJL job explicitly.  Some LaserJet
    // firmware keeps the USB status LED blinking until it sees EOJ/UEL.
    if(language_==OutputLanguage::Pcl5 && !text("\033E"))return false;
    if(language_==OutputLanguage::PclXL && (!xlOp(0x49)||!xlOp(0x42)))return false;
    if(language_==OutputLanguage::PostScript) {
      char trailer[64];int n=snprintf(trailer,sizeof(trailer),"%%%%Trailer\n%%%%Pages: %u\n%%%%EOF\n",unsigned(pages_));
      if(n<=0||size_t(n)>=sizeof(trailer)||!text(trailer))return false;
    }
    const bool ok=closeLanguage() && flushOut();
    releaseXlBand(); releaseRawBand(); releaseHighRes();
    return ok;
  }
  void abort() {
    // A partial page may already have printed. Never resend failed USB bytes:
    // flushOut() drops its buffer before calling the writer. Buffered rows
    // that were never attempted are sent first so the PCL stream stays whole.
    if (started_) {
      if(language_==OutputLanguage::Pcl5) text("\033*rB\033E");
      else if(language_==OutputLanguage::PclXL) {
        // Do not synthesize the missing image data or finish a partial page.
        // On PJL devices UEL aborts the language; otherwise close the USB job.
      } else if(language_==OutputLanguage::PostScript && !usbError()) {
        if(pageOpen_) { if(!bandActive_)psEndRaster(); text("grestore\n"); }
        text("%%EOF\n");
      }
      closeLanguage();
      flushOut();
    }
    reset();
  }

 private:
  enum State { Sync, FileCount, Header, Repeat, Control, Value, Emit } state_;
  Writer writer_;
  ContextWriter contextWriter_=nullptr;void* context_=nullptr;
  bool output(const uint8_t* p,size_t n){return contextWriter_?contextWriter_(context_,p,n):writer_(p,n);}
  Profile timing_;
  size_t profRle(const uint8_t* p,size_t n,uint8_t* out){RasterMeasure t(timing_.rle);return packBits(p,n,out);}
  size_t profDelta(const uint8_t* p,const uint8_t* seed,size_t n,uint8_t* out,size_t cap){RasterMeasure t(timing_.delta);return deltaRow(p,seed,n,out,cap);}
  size_t profXlDelta(const uint8_t* p,const uint8_t* seed,size_t n,uint8_t* out,size_t cap){RasterMeasure t(timing_.delta);return xlDeltaBytes(p,seed,n,out,cap);}
  XlSpan profSpan(const uint8_t* p,size_t n,size_t pixel){RasterMeasure t(timing_.span);return xlNonWhite(p,n,pixel);}
  template<class Sink> bool profFlate(const uint8_t* p,size_t n,size_t rb,uint16_t* hash,Sink sink){RasterMeasure t(timing_.flate);return rasterDeflate(p,n,rb,hash,sink);}

  static constexpr size_t normalRow=4961*3, highRow=9922*3;
  static constexpr size_t normalPacked=normalRow+normalRow/128+1, highPacked=highRow+highRow/128+1;
  uint8_t header_[1796], normalData_[normalRow], bits_[1241];
  uint8_t normalPacked_[normalPacked];
  uint8_t *rowData_=normalData_,*packed_=normalPacked_,*highStorage_=nullptr;
  size_t rowCapacity_=normalRow,packedCapacity_=normalPacked;
  #if MOBILE_PRINT_COLOR_DELTA || MOBILE_PRINT_XL_ADAPTIVE || MOBILE_PRINT_PCL5_BANDS
  uint8_t normalSeed_[normalRow];
  uint8_t *seed_=normalSeed_;
  uint8_t colorMode_ = 2;
  bool seedValid_ = false;
#endif
  uint8_t* rawStorage_=nullptr;
  uint8_t* rawBand_=nullptr;
  uint8_t* psWork_=nullptr;
  uint32_t psDouble_=0;
  size_t rawCapacity_=0,rawLeft_=0,rawRight_=0;
  uint16_t rawRows_=0,rawY_=0;
  bool bandActive_=false;
  uint32_t bandCount_=0,bandWhite_=0,pclRaw_=0,psFlate_=0,psRle_=0;
  uint8_t* xlBand_=nullptr;
  size_t xlCapacity_=0,xlUsed_=0,xlLeft_=0,xlRight_=0;
  uint16_t xlRows_=0,xlStartRow_=0;
  uint8_t xlMode_=0;
  bool xlAdaptive_=false,xlPending_=false;
  uint32_t xlRawRows_=0,xlRleRows_=0,xlDeltaRows_=0,xlWhiteRows_=0,xlBands_=0;
  uint64_t inputBytes_ = 0, pclBytes_ = 0;
  uint32_t mode2Rows_ = 0, mode3Rows_ = 0;
  uint8_t pixel_[3], pixelBytes_ = 1, pixelPos_ = 0;
  bool urf_ = false, allowColor_ = false, colorPage_ = false, previousColor_ = false;
  uint8_t format_ = 0; uint32_t expectedPages_ = 0;
  uint8_t out_[RasterOutputBlock];       // matches requested DMA slot capacity
  uint32_t outputWrites_=0;size_t xlPeakCapacity_=0;
  size_t outLen_ = 0;
  uint32_t blankRows_ = 0;
  unsigned resolutionMask_=3;
  uint32_t dpi_ = 300, margin_ = 75; // 6.35 mm: dpi / 4
  uint32_t width_ = 0, height_ = 0, depth_ = 0, colorSpace_ = 0;
  uint32_t bytesPerLine_ = 0, row_, pages_;
  size_t pos_, rowPos_;
  uint16_t repeat_, run_;
  bool literal_ = false, started_, pageOpen_;
  uint8_t duplex_ = 0;
  const char *error_;
  bool fail(const char *s) { error_ = s; return false; }
  static uint8_t* allocPsram(size_t n){
#if defined(ARDUINO_ARCH_ESP32)
    return static_cast<uint8_t*>(heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
#else
    return static_cast<uint8_t*>(malloc(n));
#endif
  }
  void releaseHighRes(){
    free(highStorage_);highStorage_=nullptr;rowData_=normalData_;packed_=normalPacked_;
    rowCapacity_=normalRow;packedCapacity_=normalPacked;
#if MOBILE_PRINT_COLOR_DELTA || MOBILE_PRINT_XL_ADAPTIVE || MOBILE_PRINT_PCL5_BANDS
    seed_=normalSeed_;
#endif
  }
  bool initHighRes(){
    if(highStorage_)return true;
    highStorage_=allocPsram(highRow+highPacked+highRow);
    if(!highStorage_)return fail("1200 dpi requires available PSRAM");
    rowData_=highStorage_;packed_=highStorage_+highRow;
    rowCapacity_=highRow;packedCapacity_=highPacked;
#if MOBILE_PRINT_COLOR_DELTA || MOBILE_PRINT_XL_ADAPTIVE || MOBILE_PRINT_PCL5_BANDS
    seed_=highStorage_+highRow+highPacked;
#endif
    return true;
  }
  // Aggregate USB writes to existing 4 KiB slots; large blocks bypass
  // the intermediate buffer when aligned to its logical boundary.
  bool write(const uint8_t *p, size_t n) {
    while (n) {
      if (outLen_ == sizeof(out_) && !flushOut()) return false;
      if(!outLen_ && n>=sizeof(out_)){
        if(!output(p,sizeof(out_)))return fail("USB write failed");
        ++outputWrites_;pclBytes_+=sizeof(out_);p+=sizeof(out_);n-=sizeof(out_);continue;
      }
      size_t take = sizeof(out_) - outLen_;
      if (take > n) take = n;
      memcpy(out_ + outLen_, p, take);
      outLen_ += take; p += take; n -= take;
    }
    return true;
  }
  bool flushOut() {
    if (!outLen_) return true;
    const size_t n = outLen_;
    outLen_ = 0;
    if (!output(out_, n)) return fail("USB write failed");
    ++outputWrites_;pclBytes_ += n;
    return true;
  }
  bool text(const char *s) { return write(reinterpret_cast<const uint8_t *>(s), strlen(s)); }
  OutputLanguage language_=OutputLanguage::Pcl5;
  bool usePjl_=true;
  uint32_t psTuple_=0;
  uint8_t psTupleN_=0, psColumn_=0;
  bool xlOp(uint8_t v) { return write(&v,1); }
  bool xlU8(uint8_t v,uint8_t attr) {
    const uint8_t b[]={0xc0,v,0xf8,attr};return write(b,sizeof(b));
  }
  bool xlU16(uint16_t v,uint8_t attr) {
    const uint8_t b[]={0xc1,uint8_t(v),uint8_t(v>>8),0xf8,attr};return write(b,sizeof(b));
  }
  bool xlXY(uint16_t x,uint16_t y,uint8_t attr) {
    const uint8_t b[]={0xd1,uint8_t(x),uint8_t(x>>8),uint8_t(y),uint8_t(y>>8),0xf8,attr};return write(b,sizeof(b));
  }
  bool xlData(size_t n) {
    const uint8_t b[]={0xfa,uint8_t(n),uint8_t(n>>8),uint8_t(n>>16),uint8_t(n>>24)};
    return write(b,sizeof(b));
  }
  bool closeLanguage() {
    return !usePjl_ || text("\033%-12345X@PJL EOJ NAME=\"IPP\"\r\n\033%-12345X");
  }
  bool startOtherJob() {
    if(usePjl_) {
      if(!text("\033%-12345X@PJL JOB NAME=\"IPP\"\r\n"))return false;
      // XL/PS also carry their own page duplex controls.
      if(language_==OutputLanguage::PclXL) {
        if(!text(colorPage_?"@PJL SET RENDERMODE=COLOR\r\n":"@PJL SET RENDERMODE=GRAYSCALE\r\n"))return false;
        if(!text(dpi_==1200?"@PJL SET RESOLUTION=1200\r\n":dpi_==600?"@PJL SET RESOLUTION=600\r\n":"@PJL SET RESOLUTION=300\r\n"))return false;
      }
      if(!text(language_==OutputLanguage::PclXL?"@PJL ENTER LANGUAGE=PCLXL\r\n":"@PJL ENTER LANGUAGE=POSTSCRIPT\r\n")) return false;
    }
    started_=true;
    if(language_==OutputLanguage::PclXL) {
      // Allocate only for an XL job; constrained devices fall back to the
      // previous protocol class 1.1 if even the smaller buffer is unavailable.
#if MOBILE_PRINT_XL_ADAPTIVE
      // Large compressed band in PSRAM, preserving the original internal
      // RAM fallback. At 1200 dpi a full RGB row is almost 30 KiB.
      for(size_t cap=MOBILE_PRINT_XL_BAND_KIB*1024u;cap>=32768 && !xlBand_;cap/=2){xlCapacity_=cap;xlBand_=allocPsram(cap);}
      if(!xlBand_){xlCapacity_=32768;xlBand_=static_cast<uint8_t*>(malloc(xlCapacity_));}
      if(!xlBand_){xlCapacity_=16384;xlBand_=static_cast<uint8_t*>(malloc(xlCapacity_));}
      xlAdaptive_=xlBand_!=nullptr;xlPeakCapacity_=xlAdaptive_?xlCapacity_:0;
      if(dpi_==1200 && xlCapacity_<32768){releaseXlBand();xlAdaptive_=false;}
#endif
      // Little endian protocol class 2.1 for DeltaRow, or 1.1 fallback.
      // UnitsPerMeasure, Measure, ErrorReport,
      // BeginSession, SourceType, DataOrg, OpenDataSource.
      return text(xlAdaptive_?") HP-PCL XL;2;1;Comment ESP32 IPP\n":") HP-PCL XL;1;1;Comment ESP32 IPP\n") &&
        xlXY(dpi_,dpi_,0x89)&&xlU8(0,0x86)&&xlU8(3,0x8f)&&xlOp(0x41)&&
        xlU8(0,0x88)&&xlU8(1,0x82)&&xlOp(0x48);
    }
    if(!text(bandActive_ && MOBILE_PRINT_PS_FLATE?"%!PS-Adobe-3.0\n%%Pages: (atend)\n%%LanguageLevel: 3\n%%EndComments\n":"%!PS-Adobe-3.0\n%%Pages: (atend)\n%%LanguageLevel: 2\n%%EndComments\n"))return false;
    if(!text(dpi_==1200?
             "<< /PageSize [595.2756 841.8898] /HWResolution [1200 1200] >> setpagedevice\n":
             "<< /PageSize [595.2756 841.8898] >> setpagedevice\n")||
       !text("currentpagedevice /Duplex known { "))return false;
    if(!text(duplex_? "<< /Duplex true >> setpagedevice ":"<< /Duplex false >> setpagedevice "))return false;
    if(duplex_ && !text(duplex_==2?"currentpagedevice /Tumble known { << /Tumble true >> setpagedevice } if ":"currentpagedevice /Tumble known { << /Tumble false >> setpagedevice } if "))return false;
    return text("} if\n");
  }
  bool openOtherPage() {
    // XL uses job/session units; reject a mixed-resolution XL job rather than
    // drawing subsequent pages at an incorrect scale.
    if(started_ && dpi_!=sessionDpi_ && (language_==OutputLanguage::PclXL||dpi_==1200||sessionDpi_==1200))return fail("Mixed raster resolutions unsupported");
    if(!started_) { sessionDpi_=dpi_; if(!startOtherJob())return false; }
    uint16_t w=width_-2*margin_,h=height_-2*margin_;
    pageOpen_=true;
    if(language_==OutputLanguage::PclXL) {
      // BeginPage (portrait, A4, auto source, simplex or explicit duplex side).
      if(!xlU8(0,0x28)||!xlU8(2,0x25)||!xlU8(1,0x26))return false;
      if(duplex_) {
        if(!xlU8(duplex_==1?1:0,0x35)||!xlU8(pages_&1,0x36))return false;
      }else if(!xlU8(0,0x34))return false;
      if(!xlOp(0x43)||!xlU8(0xcc,0x2c)||!xlOp(0x7b))return false;
      // DeviceRGB direct pixels, or DeviceGray indexed palette [black,white].
      if(!xlU8(colorPage_?2:1,0x03))return false;
      if(!colorPage_) {
        const uint8_t palette[]={0xc0,2,0xf8,0x02,0xc8,0xc0,2,0,255,0xf8,0x06};
        if(!write(palette,sizeof(palette)))return false;
      }
      if(!xlOp(0x6a))return false;
      if(xlAdaptive_){xlUsed_=xlRows_=0;xlPending_=false;return true;}
      if(!xlXY(margin_,margin_,0x4c)||!xlOp(0x6b))return false;
      // ColorDepth, ColorMapping, SourceWidth, SourceHeight, DestinationSize.
      return xlU8(colorPage_?2:0,0x62)&&xlU8(colorPage_?0:1,0x64)&&
        xlU16(w,0x6c)&&xlU16(h,0x6b)&&xlXY(w,h,0x67)&&xlOp(0xb0);
    }
    if(bandActive_) {
      char cmd[80];int n=snprintf(cmd,sizeof(cmd),"%%%%Page: %u %u\ngsave\n",unsigned(pages_+1),unsigned(pages_+1));
      return n>0&&size_t(n)<sizeof(cmd)&&write(reinterpret_cast<const uint8_t*>(cmd),size_t(n));
    }
    psTuple_=0;psTupleN_=0;psColumn_=0;
    char cmd[650];
    int n=snprintf(cmd,sizeof(cmd),
      "%%%%Page: %u %u\n"
      "gsave 18 18 translate %u 72 mul %u div %u 72 mul %u div scale\n"
      "/%s setcolorspace\n/A85 currentfile /ASCII85Decode filter def\n/Rsrc A85 /RunLengthDecode filter def\n"
      "<< /ImageType 1 /Width %u /Height %u /BitsPerComponent %u /Decode [%s] "
      "/ImageMatrix [%u 0 0 -%u 0 %u] /DataSource Rsrc >> image\n",
      unsigned(pages_+1),unsigned(pages_+1),
      unsigned(w),unsigned(dpi_),unsigned(h),unsigned(dpi_),colorPage_?"DeviceRGB":"DeviceGray",
      unsigned(w),unsigned(h),colorPage_?8u:1u,colorPage_?"0 1 0 1 0 1":"0 1",
      unsigned(w),unsigned(h),unsigned(h));
    return n>0 && size_t(n)<sizeof(cmd) && write(reinterpret_cast<const uint8_t*>(cmd),size_t(n));
  }
  uint32_t sessionDpi_=0;
  bool psAscii85Group(uint32_t value,unsigned n) {
    char out[5];
    if(n==4 && value==0) {out[0]='z';n=0;}
    else for(int i=4;i>=0;--i){out[i]=char(value%85+33);value/=85;}
    unsigned length=n?n+1:1;
    if(!write(reinterpret_cast<const uint8_t*>(out),length))return false;
    psColumn_+=length;
    if(psColumn_>=75){psColumn_=0;return text("\n");}
    return true;
  }
  bool psAscii85(const uint8_t *p,size_t n) {
    for(size_t i=0;i<n;++i){
      psTuple_=(psTuple_<<8)|p[i];
      if(++psTupleN_==4){if(!psAscii85Group(psTuple_,4))return false;psTuple_=0;psTupleN_=0;}
    }
    return true;
  }
  bool psEndRaster(bool rle=true) {
    const uint8_t eod=128;
    if(rle && !psAscii85(&eod,1))return false;
    if(psTupleN_ && !psAscii85Group(psTuple_<<(8*(4-psTupleN_)),psTupleN_))return false;
    psTupleN_=0;psTuple_=0;
    return text("~>\nRsrc flushfile Rsrc closefile A85 flushfile A85 closefile\n");
  }
  void releaseRawBand() {
    free(rawStorage_);rawStorage_=rawBand_=nullptr;
    free(psWork_);psWork_=nullptr;
    rawCapacity_=0;rawRows_=0;
  }
  void initRawBand() {
    if(language_==OutputLanguage::Pcl5 && (!MOBILE_PRINT_PCL5_BANDS || (colorPage_&&!MOBILE_PRINT_PCL5_RGB_BANDS)))return;
    if(language_==OutputLanguage::PostScript && !MOBILE_PRINT_PS_BANDS)return;
    if(language_==OutputLanguage::None||language_==OutputLanguage::PclXL)return;
    const size_t extra=language_==OutputLanguage::PostScript&&MOBILE_PRINT_PS_FLATE ? 4096 : 0;
    // Keep PS bands <=65535 for the portable Deflate encoder.
    const size_t caps[]={65520,32768,16384};
    for(size_t cap: caps) {
      if(cap<(colorPage_?(width_-2*margin_)*3:(width_-2*margin_+7)/8))continue;
      rawStorage_=static_cast<uint8_t*>(malloc(cap+extra+15));
      if(!rawStorage_)continue;
      rawBand_=reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(rawStorage_)+15)&~uintptr_t(15));
      rawCapacity_=cap;bandActive_=true;break;
    }
    if(!bandActive_)return;
    if(language_==OutputLanguage::PostScript && MOBILE_PRINT_PS_FLATE)
      psWork_=static_cast<uint8_t*>(malloc(rawCapacity_));
  }
  // One independent raster rectangle. RGB stays full bytes; mono crop is
  // byte-aligned, with the rightmost pixel width clipped to page bounds.
  bool rawBandRow(const uint8_t* p,size_t n) {
    XlSpan span=profSpan(p,n,colorPage_?3:1);
    if(span.empty()){++bandWhite_;if(language_==OutputLanguage::PclXL)++xlWhiteRows_;return emitRawBand();}
    if(rawRows_ && (span.left<rawLeft_ || span.right>rawRight_ ||
        (size_t(rawRows_)+1)*(rawRight_-rawLeft_)>rawCapacity_ || rawRows_>=256)) {
      if(!emitRawBand())return false;
    }
    if(!rawRows_) {
      // Add small horizontal slack to avoid a band break for every glyph edge.
      const size_t slack=colorPage_?96:4;
      rawLeft_=span.left>slack?span.left-slack:0;
      rawRight_=span.right+slack<n?span.right+slack:n;
      rawY_=uint16_t(row_-margin_);
    }
    const size_t rb=rawRight_-rawLeft_;
    if(!rb || (size_t(rawRows_)+1)*rb>rawCapacity_)return fail("Raster band capacity");
    memcpy(rawBand_+size_t(rawRows_)*rb,p+rawLeft_,rb);
    ++rawRows_;return true;
  }
  bool pcl5StreamRow(const uint8_t* row,size_t rb) {
    size_t bytes=rb;
    uint8_t mode=0;
#if MOBILE_PRINT_COLOR_DELTA
    const bool identical=seedValid_ && memcmp(seed_,row,rb)==0;
    if(identical) {
      // Common for white/gradient rows. Avoid scanning/compressing twice.
      packed_[0]=0;packed_[1]=row[0];mode=3;bytes=2;
    }else {
      size_t rle=profRle(row,rb,packed_);
      size_t best=bytes+(colorMode_==0?0:5);
      size_t cost=rle+(colorMode_==2?0:5);
      if(cost<=best){mode=2;bytes=rle;best=cost;}
      if(seedValid_) {
        const size_t overhead=colorMode_==3?0:5;
        // A delta which is not smaller cannot win; abort early.
        if(best>overhead) {
          size_t budget=best-overhead-1;
          if(budget>rb)budget=rb;
          size_t delta=profDelta(row,seed_,rb,packed_,budget);
          if(delta<=budget){mode=3;bytes=delta;}
          else if(mode==2)bytes=profRle(row,rb,packed_);
        }
      }
    }
    if(mode!=colorMode_) {
      if(!text(mode==0?"\033*b0M":mode==2?"\033*b2M":"\033*b3M"))return false;
      colorMode_=mode;
    }
    if(!MOBILE_PRINT_STREAM_ACCEL || !identical)memcpy(seed_,row,rb);
    seedValid_=true;
#else
    mode=2;bytes=profRle(row,rb,packed_);
#endif
    char cmd[32];int n=snprintf(cmd,sizeof(cmd),"\033*b%uW",unsigned(bytes));
    if(n<=0||size_t(n)>=sizeof(cmd)||!write(reinterpret_cast<const uint8_t*>(cmd),size_t(n))||
       !write(mode==0?row:packed_,bytes))return false;
    if(mode==0)++pclRaw_;else if(mode==2)++mode2Rows_;else ++mode3Rows_;
    return true;
  }
  bool pcl5Band(size_t rb,unsigned x,unsigned w) {
#if MOBILE_PRINT_PCL5_BANDS
    char cmd[120];
    int n=snprintf(cmd,sizeof(cmd),"\033*p%uX\033*p%uY\033*r%uS\033*r%uT\033*r1A",x,unsigned(margin_+rawY_),w,unsigned(rawRows_));
    if(n<=0||size_t(n)>=sizeof(cmd)||!write(reinterpret_cast<const uint8_t*>(cmd),size_t(n)))return false;
    uint8_t current=255;
    uint8_t mono[621];
    for(unsigned y=0;y<rawRows_;++y) {
      const uint8_t* row=rawBand_+size_t(y)*rb;
      if(!colorPage_){for(size_t k=0;k<rb;++k)mono[k]=row[k]^255;row=mono;}
      size_t rle=profRle(row,rb,packed_);
      uint8_t mode=0;size_t bytes=rb;
      size_t best=bytes+(current==0?0:5);
      size_t cost=rle+(current==2?0:5);
      if(cost<best){mode=2;bytes=rle;best=cost;}
      if(y) {
        size_t delta=profDelta(row,seed_,rb,packed_,rb); // bounded; seed from prior full cropped row
        cost=delta+(current==3?0:5);
        if(delta<=rb && cost<best){mode=3;bytes=delta;}
      }
      if(mode==2)bytes=profRle(row,rb,packed_);
      if(mode!=current) {
        if(!text(mode==0?"\033*b0M":mode==2?"\033*b2M":"\033*b3M"))return false;
        current=mode;
      }
      n=snprintf(cmd,sizeof(cmd),"\033*b%uW",unsigned(bytes));
      if(n<=0||size_t(n)>=sizeof(cmd)||!write(reinterpret_cast<const uint8_t*>(cmd),size_t(n))||
          !write(mode==0?row:packed_,bytes))return false;
      memcpy(seed_,row,rb);
      if(mode==0)++pclRaw_;else if(mode==2)++mode2Rows_;else ++mode3Rows_;
    }
    return text("\033*rB");
#else
    return false;
#endif
  }
  bool psBand(size_t rb,unsigned x,unsigned w) {
    size_t rleSize=1; // EOD byte
    for(unsigned y=0;y<rawRows_;++y) {
#if MOBILE_PRINT_STREAM_ACCEL
      RasterMeasure t(timing_.rle);
      rleSize+=packBitsSize(rawBand_+size_t(y)*rb,rb);
#else
      rleSize+=profRle(rawBand_+size_t(y)*rb,rb,packed_);
#endif
    }
    size_t zsize=0;bool flate=false;
#if MOBILE_PRINT_PS_FLATE
    uint16_t* hash=reinterpret_cast<uint16_t*>(rawBand_+rawCapacity_);
    // Store winning output on the first pass, stop at the work-buffer
    // or RLE bound. With insufficient RAM, use the tested count/replay path.
    if(psWork_) {
      bool fit=profFlate(rawBand_,size_t(rawRows_)*rb,rb,hash,[&](uint8_t c){
        if(zsize>=rawCapacity_||zsize+1>=rleSize)return false;
        psWork_[zsize++]=c;return true;
      });
      if(fit)flate=zsize<rleSize;
      else if(zsize>=rawCapacity_ && zsize+1<rleSize) {
        // Rare incompressible band: capacity is smaller than RLE.
        zsize=0;
        if(!profFlate(rawBand_,size_t(rawRows_)*rb,rb,hash,[&](uint8_t){++zsize;return true;}))return false;
        flate=zsize<rleSize;
      }
    }else {
      if(!profFlate(rawBand_,size_t(rawRows_)*rb,rb,hash,[&](uint8_t){++zsize;return true;}))return false;
      flate=zsize<rleSize;
    }
#endif
    char cmd[650];
    unsigned bottom=height_-2*margin_-rawY_-rawRows_;
    int n=snprintf(cmd,sizeof(cmd),
      "gsave 18 18 translate %u 72 mul %u div %u 72 mul %u div translate %u 72 mul %u div %u 72 mul %u div scale\n"
      "/%s setcolorspace\n/A85 currentfile /ASCII85Decode filter def\n/Rsrc A85 /%s filter def\n"
      "<< /ImageType 1 /Width %u /Height %u /BitsPerComponent %u /Decode [%s] /ImageMatrix [%u 0 0 -%u 0 %u] /DataSource Rsrc >> image\n",
      x,unsigned(dpi_),bottom,unsigned(dpi_),w,unsigned(dpi_),unsigned(rawRows_),unsigned(dpi_),
      colorPage_?"DeviceRGB":"DeviceGray",flate?"FlateDecode":"RunLengthDecode",w,unsigned(rawRows_),colorPage_?8u:1u,
      colorPage_?"0 1 0 1 0 1":"0 1",w,unsigned(rawRows_),unsigned(rawRows_));
    if(n<=0||size_t(n)>=sizeof(cmd)||!write(reinterpret_cast<const uint8_t*>(cmd),size_t(n)))return false;
    psTuple_=0;psTupleN_=0;psColumn_=0;
    if(flate) {
#if MOBILE_PRINT_PS_FLATE
      if(psWork_&&zsize<=rawCapacity_) {
        if(!psAscii85(psWork_,zsize))return false;
      }else {
        if(!profFlate(rawBand_,size_t(rawRows_)*rb,rb,hash,[&](uint8_t c){return psAscii85(&c,1);}))return false;
        ++psDouble_;
      }
      ++psFlate_;
#endif
    }else {
      for(unsigned y=0;y<rawRows_;++y) {
        size_t count=profRle(rawBand_+size_t(y)*rb,rb,packed_);
        if(!psAscii85(packed_,count))return false;
      }
      ++psRle_;
    }
    return psEndRaster(!flate)&&text("grestore\n");
  }
  bool emitRawBand() {
    if(!rawRows_)return true;
    const size_t rb=rawRight_-rawLeft_;
    const unsigned x=colorPage_?rawLeft_/3:rawLeft_*8;
    const unsigned right=colorPage_?rawRight_/3:
      (rawRight_*8>width_-2*margin_?width_-2*margin_:rawRight_*8);
    if(right<=x)return fail("Raster band geometry");
    bool ok=language_==OutputLanguage::Pcl5?pcl5Band(rb,x,right-x):
        psBand(rb,x,right-x);
    if(ok){++bandCount_;rawRows_=0;}
    return ok;
  }
  void releaseXlBand() {
    free(xlBand_);xlBand_=nullptr;xlCapacity_=xlUsed_=0;xlRows_=0;xlPending_=false;
  }
#if MOBILE_PRINT_XL_ADAPTIVE
  size_t xlRowSize(uint8_t mode,const uint8_t* p,const uint8_t* seed,size_t n) {
    if(mode==3)return profXlDelta(p,seed,n,nullptr,65537);
    size_t pad=(4-n%4)%4;
    return mode==0?n+pad:profRle(p,n,packed_)+(pad?pad+1:0);
  }
  bool xlAppendRow(const uint8_t* p,const uint8_t* seed,size_t n) {
    const size_t available=xlCapacity_-xlUsed_;
    uint8_t* dst=xlBand_+xlUsed_;
    size_t cost=0;
    if(xlMode_==3){
      // Encode once into scratch. Fall back to the original count/write
      // only if a pathological delta exceeds the scratch capacity.
      const size_t cap=available<packedCapacity_?available:packedCapacity_;
      cost=profXlDelta(p,seed,n,packed_,cap);
      if(cost<=cap)memcpy(dst,packed_,cost);
      else{
        if(cap==available)return false;
        cost=profXlDelta(p,seed,n,nullptr,65537);
        if(cost>available||cost>65537)return false;
        if(profXlDelta(p,seed,n,dst,available)!=cost)return false;
      }
    }else{
      size_t pad=(4-n%4)%4;
      if(xlMode_==0){cost=n+pad;if(cost>available)return false;memcpy(dst,p,n);memset(dst+n,0,pad);}
      else{
        const size_t k=profRle(p,n,packed_);
        cost=k+(pad?pad+1:0);if(cost>available)return false;
        memcpy(dst,packed_,k);
        if(pad){dst[k]=uint8_t(pad-1);memset(dst+k+1,0,pad);}
      }
    }
    xlUsed_+=cost;++xlRows_;return true;
  }
  bool xlEmitBand() {
    if(!xlRows_)return true;
    const uint16_t width=width_-2*margin_;
    const uint16_t x=colorPage_?xlLeft_/3:xlLeft_*8;
    const uint16_t right=colorPage_?xlRight_/3:
      (xlRight_*8>width?width:xlRight_*8);
    const uint16_t w=right-x;
    if(!w||!xlXY(margin_+x,margin_+xlStartRow_,0x4c)||!xlOp(0x6b)||
       !xlU8(colorPage_?2:0,0x62)||!xlU8(colorPage_?0:1,0x64)||
       !xlU16(w,0x6c)||!xlU16(xlRows_,0x6b)||!xlXY(w,xlRows_,0x67)||!xlOp(0xb0)||
       !xlU16(0,0x6d)||!xlU16(xlRows_,0x63)||!xlU8(xlMode_,0x65)||
       !xlOp(0xb1)||!xlData(xlUsed_)||!write(xlBand_,xlUsed_)||!xlOp(0xb2))return false;
    if(xlMode_==0)xlRawRows_+=xlRows_;
    else if(xlMode_==1)xlRleRows_+=xlRows_;
    else xlDeltaRows_+=xlRows_;
    ++xlBands_;xlRows_=0;xlUsed_=0;
    return true;
  }
  // Choose a single mode for each independent image, with one-row lookahead.
  // DeltaRow's seed is zero in a new image and is never shared across modes.
  uint8_t xlChooseMode(const uint8_t* first,const uint8_t* second,size_t n,size_t& cost) {
    const uint8_t modes[]={0,1,3};
    uint8_t best=0;cost=size_t(-1);
    for(uint8_t m:modes){
      size_t c=xlRowSize(m,first,nullptr,n);
      if(second)c+=xlRowSize(m,second,first,n);
      if(c<cost){best=m;cost=c;}
    }
    return best;
  }
  bool xlFlushPending() {
    if(!xlPending_)return true;
    size_t cost=0,n=xlRight_-xlLeft_;
    xlMode_=xlChooseMode(seed_+xlLeft_,nullptr,n,cost);
    xlPending_=false;
    if(!xlAppendRow(seed_+xlLeft_,nullptr,n))return fail("XL single row buffer");
    return xlEmitBand();
  }
  void xlStage(const uint8_t* p,size_t n,XlSpan span,uint16_t y) {
    memcpy(seed_,p,n);
    xlStartRow_=y;xlLeft_=span.left;xlRight_=span.right;
    xlPending_=true;
  }
  bool xlAdaptiveRow(const uint8_t* p,size_t n) {
    const XlSpan span=profSpan(p,n,colorPage_?3:1);
    const uint16_t y=row_-margin_;
    if(span.empty()){
      ++xlWhiteRows_;
      return xlFlushPending()&&xlEmitBand();
    }
    if(xlPending_){
      const size_t left=span.left<xlLeft_?span.left:xlLeft_;
      const size_t right=span.right>xlRight_?span.right:xlRight_;
      const size_t count=right-left;
      size_t cost=0;
      const uint8_t mode=xlChooseMode(seed_+left,p+left,count,cost);
      if(cost<=xlCapacity_){
        xlMode_=mode;xlLeft_=left;xlRight_=right;xlPending_=false;
        if(!xlAppendRow(seed_+left,nullptr,count)||
           !xlAppendRow(p+left,seed_+left,count))return fail("XL pair buffer");
        memcpy(seed_,p,n);
        return true;
      }
      if(!xlFlushPending())return false;
    }
    if(xlRows_){
      if(span.left>=xlLeft_ && span.right<=xlRight_ && xlRows_<256 &&
          xlAppendRow(p+xlLeft_,seed_+xlLeft_,xlRight_-xlLeft_)){
        memcpy(seed_,p,n);return true;
      }
      if(!xlEmitBand())return false;
    }
    xlStage(p,n,span,y);
    return true;
  }
#endif
  bool xlEndBandPage() {
#if MOBILE_PRINT_XL_ADAPTIVE
    return xlFlushPending()&&xlEmitBand();
#else
    return false;
#endif
  }
  bool otherRow(const uint8_t* p,size_t n) {
    if(bandActive_)return rawBandRow(p,n);
#if MOBILE_PRINT_XL_ADAPTIVE
    if(language_==OutputLanguage::PclXL && xlAdaptive_)return xlAdaptiveRow(p,n);
#endif
    // RunLengthEncode / TIFF PackBits. XL rows have 4-byte alignment;
    // encode the padding as a separate literal run, or send uncompressed
    // if RLE is larger. Each ReadImage is one complete row.
    size_t packed=profRle(p,n,packed_);
    if(language_==OutputLanguage::PostScript)return psAscii85(packed_,packed);
    size_t pad=(4-n%4)%4;
    const uint8_t zeros[]={0,0,0};
    uint16_t line=row_-margin_;
    size_t compressed=packed+(pad?pad+1:0);
    bool rle=compressed<n+pad;
    if(!xlU16(line,0x6d)||!xlU16(1,0x63)||!xlU8(rle?1:0,0x65)||!xlOp(0xb1)||!xlData(rle?compressed:n+pad))return false;
    if(rle) {
      ++xlRleRows_;
      if(!write(packed_,packed))return false;
      if(pad) {uint8_t control=uint8_t(pad-1);if(!write(&control,1)||!write(zeros,pad))return false;}
      return true;
    }
    ++xlRawRows_;return write(p,n)&&write(zeros,pad);
  }
  bool openPage() {
    if (urf_) {
      width_ = be32(header_ + 12); height_ = be32(header_ + 16);
      depth_ = header_[0] == 24 ? 8 : header_[0];
      colorPage_ = header_[0] == 24 && header_[1] == 1;
      if (!colorPage_ && !(header_[0] == 8 && header_[1] == 0)) return fail("Unsupported URF color space");
      colorSpace_ = colorPage_ ? 19 : 18; pixelBytes_ = colorPage_ ? 3 : 1;
      dpi_ = be32(header_ + 20); bytesPerLine_ = width_ * pixelBytes_;
      if (expectedPages_ && expectedPages_ != UINT32_MAX && pages_ >= expectedPages_) return fail("Unexpected extra page");
    } else {
    width_ = be32(header_ + 372); height_ = be32(header_ + 376);
    depth_ = be32(header_ + 384); colorSpace_ = be32(header_ + 400);
    bytesPerLine_ = be32(header_ + 392);
    dpi_ = be32(header_ + 276);
    colorPage_ = depth_ == 8 && colorSpace_ == 19;
    pixelBytes_ = colorPage_ ? 3 : 1;
    }
    margin_ = dpi_ / 4;
    const bool geometry = dpi_ == 300
      ? width_ >= 2480 && width_ <= 2481 && height_ >= 3507 && height_ <= 3508
      : dpi_ == 600 ? width_ >= 4960 && width_ <= 4961 && height_ >= 7015 && height_ <= 7016
      : dpi_ == 1200 && width_ >= 9920 && width_ <= 9922 && height_ >= 14030 && height_ <= 14032;
    if((dpi_==300 && !(resolutionMask_&1)) || (dpi_==600 && !(resolutionMask_&2)) ||
       (dpi_==1200 && (!(resolutionMask_&4)||language_==OutputLanguage::Pcl5)))return fail("Resolution not advertised for this printer");
    if(!geometry || (!urf_ && be32(header_ + 280) != dpi_))return fail("Unsupported A4 raster geometry");
    if(dpi_==1200&&!initHighRes())return false;
    if(bytesPerLine_>rowCapacity_)return fail("Raster row exceeds buffer");
    // CUPS/PWG sets Duplex at +272 and Tumble at +368 for two-sided jobs.
    // They are boolean fields; accept either value and let the IPP sides
    // attribute select the PCL binding direction.
    if (!urf_ && (be32(header_ + 272) > 1 || be32(header_ + 368) > 1 || be32(header_ + 340) > 1 ||
        be32(header_ + 344) || be32(header_ + 456) > 1 || be32(header_ + 460) > 1 ||
        be32(header_ + 396) || be32(header_ + 420) != (colorPage_ ? 3u : 1u) ||
        be32(header_ + 388) != depth_ * pixelBytes_ ||
        !((depth_ == 1 && (colorSpace_ == 3 || colorSpace_ == 18)) ||
          (depth_ == 8 && (colorSpace_ == 18 || colorPage_))) ||
        bytesPerLine_ != (width_ * depth_ * pixelBytes_ + 7) / 8))
      return fail("Unsupported PWG page settings");
    if (colorPage_ && !allowColor_) return fail("Color raster not enabled for this printer");
    // Prevent interpreting RGB bytes as mono if a client changes pixel format mid-job.
    if (pages_ && previousColor_ != colorPage_) return fail("Mixed RGB/mono pages unsupported");
    previousColor_ = colorPage_;
    if (pages_ >= 1000) return fail("Too many pages");
    if(language_==OutputLanguage::None) return fail("No supported printer language selected");
    if(!started_)initRawBand();
    if(language_!=OutputLanguage::Pcl5) return openOtherPage();
    if (!started_) {
      // HP P2015 supports PCL 5. No PDF/PostScript interpreter on the ESP32.
      const char *pjlDuplex = duplex_ == 1
        ? "@PJL SET DUPLEX=ON\n@PJL SET BINDING=LONGEDGE\n"
        : duplex_ == 2
          ? "@PJL SET DUPLEX=ON\n@PJL SET BINDING=SHORTEDGE\n"
          : "@PJL SET DUPLEX=OFF\n";
      char start[220];
      int startLen = snprintf(start, sizeof(start),
        "\033%%-12345X@PJL JOB NAME=\"IPP\"\n%s@PJL ENTER LANGUAGE=PCL\n\033E", pjlDuplex);
      if(usePjl_) {
        if (startLen <= 0 || size_t(startLen)>=sizeof(start) || !write(reinterpret_cast<const uint8_t *>(start), size_t(startLen))) return false;
      } else if(!text("\033E")) return false;
      started_ = true;
    }
    char command[180];
    // Duplex is a job-level setting. Repeating it before page 2 can make
    // older LaserJet firmware start a new physical sheet instead of using
    // the back side of the current one.
    const char *duplexCommand = pages_ ? "" :
      (duplex_ == 1 ? "\033&l1S" : duplex_ == 2 ? "\033&l2S" : "\033&l0S");
    const char *jobPageSetup = pages_ ? "" : "\033&l26A\033&l0O\033&l0E\033&l0L\033&l1X";
    // PCL logical left edge is 1/4 inch from physical paper; crop that margin.
    // Top margin zero, then move down 1/4 inch in the selected device units.
    int n = snprintf(command, sizeof(command),
      "%s%s"
      "\033&a0L\033&u%uD\033*p0X\033*p%uY\033*t%uR\033*r%uS\033*r%uT"
      , jobPageSetup, duplexCommand,
      unsigned(dpi_), unsigned(margin_), unsigned(dpi_),
      unsigned(width_ - 2 * margin_), unsigned(height_ - 2 * margin_));
    pageOpen_ = true;
    if (!write(reinterpret_cast<const uint8_t *>(command), size_t(n))) return false;
    if (colorPage_) {
      const uint8_t cid[] = {27, '*', 'v', '6', 'W', 0, 3, 0, 8, 8, 8};
      if (!write(cid, sizeof(cid))) return false;
    }
    #if MOBILE_PRINT_COLOR_DELTA
    seedValid_ = false; colorMode_ = 2;
#endif
    return bandActive_ || text("\033*r1A\033*b2M");
  }
};
} // namespace mobileprint

