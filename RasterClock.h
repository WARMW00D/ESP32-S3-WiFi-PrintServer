#pragma once
#include <stdint.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <esp_timer.h>
#else
#include <chrono>
#endif
namespace mobileprint {
inline uint64_t rasterClockUs(){
#if defined(ARDUINO_ARCH_ESP32)
  return uint64_t(esp_timer_get_time());
#else
  return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}
struct RasterMeasure {
  uint64_t& total;uint64_t t;
  explicit RasterMeasure(uint64_t& dst):total(dst),t(rasterClockUs()){}
  ~RasterMeasure(){total+=rasterClockUs()-t;}
};
}
