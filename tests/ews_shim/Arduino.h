#pragma once
#include <stdint.h>
#include <stddef.h>
#include <cstring>
#include <cstdio>
extern uint32_t fakeMillis;
inline uint32_t millis(){return fakeMillis;}
inline void delay(uint32_t n){fakeMillis+=n;}
#define pdMS_TO_TICKS(n) (n)
struct MockSerial {
    template<typename... Args> void printf(const char* fmt,Args... args){std::printf(fmt,args...);}
    void println(const char* s){std::puts(s);}
};
extern MockSerial Serial;
