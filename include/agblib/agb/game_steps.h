// SPDX-License-Identifier: MIT

// The steps of a game's code that set up a sound driver or start a song, and their run on the GBA's CPU. The record
// requires no library: a driver's tables and a ripper's plan can name the steps without agb::System.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace agblib::agb
{

class System;

// A step of the game's code that sets up the driver or starts a song: a call of a routine with up to four arguments,
// or a store of `size` bytes (1, 2 or 4) of `values[0]` at `address`. A step with `later_start` runs only at a start
// after the game's first music since power-on (xsflib/player/power_on.h).
//
// Bit i of `song_values` is set where the game's code takes `values[i]` from the song, such as the song's number or
// its header. A value without the bit is a constant of the game's code: every song gets it. RunSteps() ignores the
// bits. A ripper that makes one start for every song reads them.
struct GameStep
{
    uint32_t address = 0;         // the routine (Thumb code with bit 0 set), or the address of the store
    std::vector<uint32_t> values; // the call's arguments, or the store's value
    int size = 0;                 // 0 for a call
    bool later_start = false;
    uint8_t song_values = 0;
};

// Makes each of `steps` on `system`, in order. A first music skips the steps marked GameStep::later_start.
void RunSteps(System& system, std::span<const GameStep> steps, bool first_music = true);

} // namespace agblib::agb
