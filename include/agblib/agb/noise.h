// SPDX-License-Identifier: MIT

// The clock of the noise channel at an NR43 setting, for the APU model and the conversions alike (GBATEK, "Sound
// Channel 4 - Noise"). NR43 contains the clock's ratio in bits 0 to 2, the width of the sequence in bit 3 and the
// clock's shift in bits 4 to 7.

#pragma once

#include <cstdint>

namespace agblib::agb
{

// The rate in Hz of the noise channel's clock at NR43 0x00: ratio 0 and shift 0.
constexpr uint32_t kNoiseClock = 524288;

// The first clock shift that stops the clock. Shifts 14 and 15 stop it.
constexpr uint32_t kNoiseShifts = 14;

// Returns the number that kNoiseClock is divided by at NR43 setting `nr43`: (r ? 2r : 1) << s, with ratio r and shift
// s. NR43 0x01 gives 2, a clock of 262144 Hz. At shifts 14 and 15 the clock stops (NoiseClockRuns()).
constexpr uint32_t NoiseDivisor(uint8_t nr43)
{
    const uint32_t ratio = nr43 & 7u;
    const uint32_t shift = uint32_t(nr43) >> 4;
    return (ratio ? 2 * ratio : 1u) << shift;
}

// Returns true if the noise channel's clock runs at NR43 setting `nr43`: false at shifts 14 and 15.
constexpr bool NoiseClockRuns(uint8_t nr43)
{
    return (uint32_t(nr43) >> 4) < kNoiseShifts;
}

} // namespace agblib::agb
