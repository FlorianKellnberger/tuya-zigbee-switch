#include "hal/timer.h"
#pragma pack(push, 1)
#include "tl_common.h"
#pragma pack(pop)
#include <stdint.h>

// The 32-bit system timer runs at 16 MHz and wraps every ~268 s. Dividing it
// directly made the time jump back to 0 there, which broke every "now - then"
// that spans a wrap (a short press could look like a very long one). Add up
// the elapsed ticks instead, so the time only wraps at 2^32 ms (~49 days).
// Needs a call at least every 268 s, longer gaps are counted too short. The
// diagnostics tick does that on mains devices. Not for use in interrupts.
uint32_t hal_millis() {
    static uint32_t last_ticks = 0;
    static uint32_t ms         = 0;

    uint32_t elapsed_ms = (clock_time() - last_ticks) / CLOCK_16M_SYS_TIMER_CLK_1MS;

    ms         += elapsed_ms;
    last_ticks += elapsed_ms * CLOCK_16M_SYS_TIMER_CLK_1MS; // Keep the remainder
    return ms;
}
