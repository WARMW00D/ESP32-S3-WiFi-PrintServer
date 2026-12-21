#pragma once
#include <stddef.h>
// Compile-time A/B test switch. Network input queue remains 8 x 4 KiB.
// Output worker queue: 8 x 8 KiB by default; 8 x 4 KiB in reference mode.
#ifndef MOBILE_PRINT_USB_BLOCK_KIB
#define MOBILE_PRINT_USB_BLOCK_KIB 8
#endif
static_assert(MOBILE_PRINT_USB_BLOCK_KIB==4 || MOBILE_PRINT_USB_BLOCK_KIB==8,
              "IPP USB block must be 4 or 8 KiB");
namespace mobileprint {
static constexpr size_t RasterInputBlock=4096;
static constexpr size_t RasterOutputBlock=MOBILE_PRINT_USB_BLOCK_KIB*1024u;
}
