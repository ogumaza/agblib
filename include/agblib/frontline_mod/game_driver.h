// SPDX-License-Identifier: MIT

// A game's copy of Frontline Studios' MOD player, run on the GBA's CPU (agb::System). It copies the game's image of
// IWRAM, makes the game's set-up of the driver and starts a module at an order as the game does. Then each frame it
// runs the player and the mixer as the game's vertical blank does. It's the reference for the model of the player
// (frontline_mod::Player).
//
// The vertical blank first restarts the sound DMA on the buffer that the last frame filled. That changes nothing that
// the mixer writes, and the driver here leaves it out.

#pragma once

#include <cstdint>

#include "agblib/agb/fifo_game_driver.h"
#include "agblib/agb/rom.h"
#include "agblib/frontline_mod/driver.h"

namespace agblib::frontline_mod
{

class GameDriver : public agb::FifoGameDriver
{
public:
    // Loads the cartridge, copies the image of IWRAM and makes the game's set-up. Throws std::runtime_error when a
    // routine fails.
    GameDriver(const Rom& rom, const DriverInfo& info);

    // Starts the module at `module` at order `order` through the game's start, with the fade step `step`.
    void Start(uint32_t module, uint32_t order, int32_t step);

    // Runs the player and the mixer once. The frame's bytes are for FIFO A.
    void Frame();

private:
    const DriverInfo& info_;
};

} // namespace agblib::frontline_mod
