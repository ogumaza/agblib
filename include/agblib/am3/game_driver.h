// SPDX-License-Identifier: MIT

// am3's movie player, run on the GBA's CPU (agb::System). Play waits for each frame's time on a line clock that only
// the tick at each vertical blank moves on. A system without interrupts never runs the tick within a call, and play
// would wait forever. PlayMovie() makes play's calls itself, and runs the tick as a vertical blank would wherever the
// wait says that the next frame isn't due yet. The decode of a frame takes no time on the clock.

#pragma once

#include <cstdint>

#include "agblib/agb/system.h"
#include "agblib/am3/movie.h"

namespace agblib::am3
{

// Where PlayMovie() keeps what play keeps on its stack: the picture's size and the words that sound_space stores for
// each channel. It's the IRQ stack that the BIOS gives, above agb::System::kStack, which no call uses.
constexpr uint32_t kPlayScratch = agb::System::kStack;

// The scratch's 10 words end below the top of the IRQ stack, 0x03007FA0.
static_assert(kPlayScratch + 40 <= 0x03007FA0);

// Makes play's calls on `gba` for the movie that the game's open opened, as play makes them with no routine after each
// frame. Where the wait returns 0, it calls `tick` (Thumb, with bit 0 set) and asks again. Returns the frames that it
// drew. Throws std::runtime_error when a routine fails, or when a frame or the movie doesn't end within a limit.
uint32_t PlayMovie(agb::System& gba, const PlayRoutines& routines, uint32_t tick);

} // namespace agblib::am3
