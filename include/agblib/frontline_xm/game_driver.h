// SPDX-License-Identifier: MIT

// A game's copy of Frontline Studios' XM-like player, run on the GBA's CPU (agb::System). It makes the game's set-up of
// the player, then starts the output and runs the vertical blank's routine once. It starts a song with the player's
// calls that the game makes: the load of the module, the play of the list, the music's switch, the master volume and
// the start of the output. Then each frame it runs the game's frame routine and the vertical blank's routine. The frame
// routine mixes, and the vertical blank's routine swaps the buffers. It's the reference for the model of the player
// (frontline_xm::Player).

#pragma once

#include <cstdint>

#include "agblib/agb/fifo_game_driver.h"
#include "agblib/agb/rom.h"
#include "agblib/frontline_xm/driver.h"

namespace agblib::frontline_xm
{

class GameDriver : public agb::FifoGameDriver
{
public:
    // Loads the cartridge and makes the game's set-up. Throws std::runtime_error when a routine fails.
    GameDriver(const Rom& rom, const DriverInfo& info);

    // Starts song `song` of the driver's list.
    void Start(int song);

    // Runs one frame: the mix, then the vertical blank's swap. The frame's bytes are for FIFO A.
    void Frame();

private:
    const Rom& rom_;
    const DriverInfo& info_;
};

} // namespace agblib::frontline_xm
