// SPDX-License-Identifier: MIT

// The start of a game of the Classic NES Series on the GBA's CPU (agb::System), up to the point where the NES program
// is in the work memory. It runs the game's entry code and loader, and in the second generation the emulator's first
// code that enters the loader again. The emulator itself isn't run: agb::System has no interrupts, timers or display.

#pragma once

#include <cstdint>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/classic_nes/build.h"

namespace agblib::classic_nes
{

struct BootedMemory
{
    // The work memory from agb::kEwramBase on.
    std::vector<uint8_t> ewram;

    // A byte for each byte of the cartridge, in whole pages: 1 where the start reads it, from the entry code on.
    std::vector<uint8_t> reads;
};

// Starts the game and returns the memory once the loader has left for the last time. Throws std::runtime_error when the
// code doesn't reach it.
BootedMemory Boot(const Rom& rom, const Build& build);

} // namespace agblib::classic_nes
