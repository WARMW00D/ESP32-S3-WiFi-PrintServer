#include "UsbStreamPolicy.h"
#include <cassert>
#include <cstdio>
int main(){
    usbstream::Tail t;
    assert(!t.needsZlp(64,false));
    t.submitted(4096);
    assert(t.needsZlp(64,false));
    assert(!t.needsZlp(64,true));
    t.submitted(1460);
    assert(!t.needsZlp(64,false));
    t.submitted(64);
    assert(t.needsZlp(64,false));
    assert(!t.needsZlp(0,false));
    t.reset();assert(!t.needsZlp(64,false));
    t.submitted(512);assert(t.needsZlp(512,false));
    t.submitted(511);assert(!t.needsZlp(512,false));
    std::puts("PASS: empty, full, short, split tail, 64/512 MPS, legacy policy");
}
