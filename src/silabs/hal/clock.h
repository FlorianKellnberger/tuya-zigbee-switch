#pragma once

// Runs the CPU from the 38.4 MHz crystal instead of the 80 MHz RC oscillator.
// Called by the SDK during init (see template_contribution in the .slcp file):
// after the SDK set up the clocks, before anything else uses them.
void silabs_use_crystal_as_system_clock(void);
