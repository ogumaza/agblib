// SPDX-License-Identifier: MIT

// The known bugs of the GAX Sound Engine (xsflib/known_bugs.h).

#pragma once

#include "xsflib/known_bugs.h"

namespace agblib::gax
{

// A song louder than kSongVolume drops bits of the odd samples. The mixer multiplies two samples in one word, the odd
// one in the high halfword, and clears the three low bits of the odd product so that none of them reaches the even
// sample at the shift by 3. For a louder song, the driver patches the shift down to 2 or 1, and the product's other
// bits then keep their place. The mask stays, and the odd sample loses one or two bits that the even sample keeps. The
// fix clears only the bits that the shift moves into the even sample.
inline constexpr xsflib::KnownBug kOddSampleBits{
    .id = "gax-odd-sample-bits",
    .console = "GBA",
    .driver = "GAX Sound Engine",
    .description =
        "Songs louder than the samples' level lose up to two bits of every second sample; the fix keeps "
        "them, as the other samples do.",
};

} // namespace agblib::gax
