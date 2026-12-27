#include "silabs/hal/clock.h"

#include "em_cmu.h"

// The SDK always runs the EFR32MG21 from the 80 MHz RC oscillator and has no
// setting for it. The stock Tuya firmware uses the 38.4 MHz crystal, which the
// radio needs anyway. The RC oscillator stops by itself once nothing uses it.
// This must run before sl_power_manager_init(): it remembers the clock and
// would otherwise go back to 80 MHz after the first sleep.
void silabs_use_crystal_as_system_clock(void) {
    // Also adjusts the flash wait states and the bus clock divider
    CMU_ClockSelectSet(cmuClock_SYSCLK, cmuSelect_HFXO);
    // Timers and ADC. hal/adc.c calculates its dividers from the actual clock.
    CMU_ClockSelectSet(cmuClock_EM01GRPACLK, cmuSelect_HFXO);
}
