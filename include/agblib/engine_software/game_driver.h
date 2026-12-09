// SPDX-License-Identifier: MIT

// A game's copy of Engine Software's driver, run on the GBA's CPU (agb::System), with the game's sound manager. It
// places the manager's object and its block of fields in EWRAM, then makes the manager's set-up without its
// allocation: the music and effect volumes, then the driver's reset, init, bank load and effect set with the game's
// values. It starts a song with the manager's start and its ramp of the music volume up from 0, or plays a jingle at
// the manager's music volume. Each frame runs the manager's routine of the vertical count, then its routine of the
// vertical blank. The first takes a step of the ramps and runs the frame routine, and the second swaps the buffers.
// A start with SongStart::frame_in_start runs the routine of the vertical count within the start: the first frame
// then plays what that routine mixed. It's the reference for the model of the driver (engine_software::Player).

#pragma once

#include <cstdint>

#include "agblib/agb/fifo_game_driver.h"
#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/engine_software/driver.h"

namespace agblib::engine_software
{

class GameDriver : public agb::FifoGameDriver
{
public:
    // Loads the cartridge and makes the game's set-up. Throws std::runtime_error when a routine fails.
    GameDriver(const Rom& rom, const DriverInfo& info);

    // Starts song `song` of `info.songs` as the game does. `first_music` says whether the start is the game's first
    // music since power-on. A later start makes the steps marked GameStep::later_start.
    void Start(int song, bool first_music = true);

    // Runs one frame: the routine of the vertical count, then the vertical blank's. The frame's bytes, for FIFO A, are
    // those of the buffer that the swap gives the sound DMA.
    void Frame();

private:
    const DriverInfo& info_;
    uint32_t start_buffer_ = 0; // where the start's routine of the vertical count mixed, or 0
};

// Makes the game's set-up of the manager and the driver on `system` (SetUpSteps()), with the manager's object at
// `info.build.manager.object`.
void SetUpManager(agb::System& system, const DriverInfo& info);

} // namespace agblib::engine_software
