#pragma once
// The worker owns PwgRaster exclusively; the Arduino loop owns TCP and USB.
// Two bounded single-producer/single-consumer queues transfer ownership of
// each block with release/acquire ordering. No USB APIs on the worker core.
#include "PwgRaster.h"
#include <atomic>
#if defined(ARDUINO_ARCH_ESP32)
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_heap_caps.h>
#elif defined(MOBILE_PRINT_PIPELINE_TEST)
#include <thread>
#endif
#ifndef MOBILE_PRINT_PIPELINE
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(MOBILE_PRINT_PIPELINE_TEST)
#define MOBILE_PRINT_PIPELINE 1
#else
#define MOBILE_PRINT_PIPELINE 0
#endif
#endif
namespace mobileprint {
template<size_t BlockBytes> class RasterBlockQueue {
 public:
  static constexpr size_t Capacity=8, Block=BlockBytes;
  bool begin(){
    reset();
#if defined(ARDUINO_ARCH_ESP32)
    data_=static_cast<uint8_t*>(heap_caps_malloc(Capacity*Block,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
#else
    data_=static_cast<uint8_t*>(malloc(Capacity*Block));
#endif
    return data_!=nullptr;
  }
  void reset(){free(data_);data_=nullptr;in_.store(0);out_.store(0);peak_=0;}
  ~RasterBlockQueue(){reset();}
  uint8_t* reserve(){
    const uint32_t i=in_.load(std::memory_order_relaxed);
    if(i-out_.load(std::memory_order_acquire)>=Capacity)return nullptr;
    return data_+(i%Capacity)*Block;
  }
  void commit(size_t n){
    uint32_t i=in_.load(std::memory_order_relaxed);
    lengths_[i%Capacity]=n;
    uint32_t used=i+1-out_.load(std::memory_order_acquire);
    if(used>peak_)peak_=used; // peak read only after worker joins
    in_.store(i+1,std::memory_order_release);
  }
  const uint8_t* peek(size_t& n){
    const uint32_t o=out_.load(std::memory_order_relaxed);
    if(o==in_.load(std::memory_order_acquire))return nullptr;
    n=lengths_[o%Capacity];return data_+(o%Capacity)*Block;
  }
  void consume(){out_.store(out_.load(std::memory_order_relaxed)+1,std::memory_order_release);}
  size_t peak()const{return peak_;}
 private:
  uint8_t* data_=nullptr;
  size_t lengths_[Capacity]{};
  std::atomic<uint32_t> in_{0},out_{0};
  uint32_t peak_=0;
};

class RasterPipeline {
 public:
  struct Stats{uint64_t feed=0,drain=0,finish=0,inputWait=0,outputWait=0,usbSubmit=0;uint32_t inPeak=0,outPeak=0;};
  explicit RasterPipeline(PwgRaster& r):raster_(r){}
  ~RasterPipeline(){stop();}
  bool active()const{return active_;}
  bool start(bool preserveHighResolution=false){
#if MOBILE_PRINT_PIPELINE
    stop();stats=Stats{};cancel_.store(false);eof_.store(false);done_.store(false);success_=false;
    if(!input.begin()||!output.begin()){input.reset();output.reset();return false;}
    if(preserveHighResolution&&!PwgRaster::highResolutionAvailable()){input.reset();output.reset();return false;}
    raster_.setContextWriter(&RasterPipeline::writeThunk,this);
    active_=true;
#if defined(ARDUINO_ARCH_ESP32)
    // Arduino loop is normally core 1. Keep Wi-Fi/USB system tasks at
    // their existing priorities; the codec runs at low priority.
    const BaseType_t core=xPortGetCoreID()==0?1:0;
    if(xTaskCreatePinnedToCore(&RasterPipeline::entry,"ipp-raster",8192,this,1,nullptr,core)!=pdPASS){
      active_=false;raster_.setContextWriter(nullptr,nullptr);input.reset();output.reset();return false;
    }
#else
    try {worker_=std::thread([this]{run();});}
    catch(...){active_=false;raster_.setContextWriter(nullptr,nullptr);input.reset();output.reset();return false;}
#endif
    return true;
#else
    (void)preserveHighResolution;return false;
#endif
  }
  void endInput(){eof_.store(true,std::memory_order_release);}
  bool done()const{return done_.load(std::memory_order_acquire);}
  bool succeeded()const{return done()&&success_;}
  void stop(){
#if MOBILE_PRINT_PIPELINE
    if(!active_)return;
    cancel_.store(true,std::memory_order_release);
#if defined(ARDUINO_ARCH_ESP32)
    // Worker never calls USB or TCP and checks cancellation on every row,
    // input block and output enqueue. Wait for sole raster ownership back.
    while(!done())pause();
#else
    if(worker_.joinable())worker_.join();
#endif
    stats.inPeak=input.peak();stats.outPeak=output.peak();
    raster_.setContextWriter(nullptr,nullptr);
    input.reset();output.reset();active_=false;
#endif
  }
  RasterBlockQueue<RasterInputBlock> input;
  RasterBlockQueue<RasterOutputBlock> output;
  Stats stats;
 private:
  PwgRaster& raster_;
  bool active_=false,success_=false;
  std::atomic<bool> cancel_{false},eof_{false},done_{false};
#if MOBILE_PRINT_PIPELINE
#if !defined(ARDUINO_ARCH_ESP32)
  std::thread worker_;
#endif
  static void pause(){
#if defined(ARDUINO_ARCH_ESP32)
    vTaskDelay(1);
#else
    std::this_thread::sleep_for(std::chrono::microseconds(100));
#endif
  }
#if defined(ARDUINO_ARCH_ESP32)
  static void entry(void* p){static_cast<RasterPipeline*>(p)->run();vTaskDelete(nullptr);}
#endif
  static bool writeThunk(void* ctx,const uint8_t* p,size_t n){return static_cast<RasterPipeline*>(ctx)->enqueue(p,n);}
  bool enqueue(const uint8_t* p,size_t n){
    if(n>RasterOutputBlock)return false;
    uint8_t* dst=nullptr;uint64_t t=rasterClockUs();bool waiting=false;
    while(!cancel_.load(std::memory_order_acquire)&&!(dst=output.reserve())){waiting=true;pause();}
    if(waiting)stats.outputWait+=rasterClockUs()-t;
    if(!dst||cancel_.load(std::memory_order_acquire))return false;
    memcpy(dst,p,n);output.commit(n);return true;
  }
  void run(){
    bool ok=true;uint64_t lastYield=rasterClockUs();
    auto cooperate=[&](){
      if(rasterClockUs()-lastYield>=20000){pause();lastYield=rasterClockUs();}
      return !cancel_.load(std::memory_order_acquire);
    };
    auto drain=[&](){
      RasterMeasure measure(stats.drain);
      while(raster_.pending()){
        if(!cooperate()||!raster_.drain())return false;
      }
      return true;
    };
    while(ok&&cooperate()){
      if(!drain()){ok=false;break;}
      size_t n=0;const uint8_t* p=input.peek(n);
      if(!p){
        if(eof_.load(std::memory_order_acquire)){
          // EOF is published after the last block. Recheck queue after
          // observing it to avoid missing the final concurrent commit.
          p=input.peek(n);
          if(!p){RasterMeasure t(stats.finish);ok=raster_.finish();break;}
        }else {RasterMeasure t(stats.inputWait);pause();continue;}
      }
      size_t i=0;
      while(i<n&&ok){
        if(!cooperate()){ok=false;break;}
        if(!drain()){ok=false;break;}
        {RasterMeasure t(stats.feed);
#if MOBILE_PRINT_STREAM_ACCEL
          size_t consumed=0;
          ok=raster_.feedBlock(p+i,n-i,consumed);
          i+=consumed;
#else
          do {if(!raster_.feed(p[i++])){ok=false;break;}}
          while(i<n&&!raster_.pending());
#endif
        }
      }
      input.consume();
    }
    success_=ok&&!cancel_.load(std::memory_order_acquire);
    done_.store(true,std::memory_order_release);
  }
#endif
};
}
