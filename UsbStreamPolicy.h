#pragma once
#include <stddef.h>
#include <stdint.h>

namespace usbstream {
struct Tail {
    size_t lastSubmitted=0;
    void reset(){lastSubmitted=0;}
    void submitted(size_t bytes){lastSubmitted=bytes;}
    bool needsZlp(size_t packetSize,bool autoZlp) const {
        return !autoZlp && lastSubmitted && packetSize && lastSubmitted%packetSize==0;
    }
};
}
