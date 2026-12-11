// SPDX-License-Identifier: MIT

// The game's copy of the GAX Sound Engine, run on the GBA's CPU (agb::System). The game's start-up code first copies
// its images of IWRAM and EWRAM. The set-up is then the one that a game's code makes: new() on a parameters block in
// EWRAM, the game's values in the block, then init() with the song's Song::entry. Each frame runs the interrupt
// routine, which the game calls at each vertical blank, then play. The frame's bytes for FIFO A are those that play
// mixed, in the half of the library's double buffer that play wrote. It's the reference for the model of the player
// (gax::Player).

#pragma once

#include <cstdint>
#include <vector>

#include "agblib/agb/fifo_game_driver.h"
#include "agblib/agb/game_steps.h"
#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/player.h"

namespace agblib::gax
{

// The RAM that the set-up gives the library for its variables, buffers and code, and the parameters block. Both are in
// the part of EWRAM that no game read keeps its variables in.
constexpr uint32_t kGameWorkspace = 0x02030000;
constexpr uint32_t kGameWorkspaceSize = 0xC000;
constexpr uint32_t kGameParams = 0x0203F000;

// Returns the steps of a game's set-up of the library and its start of the song whose Song::entry is `song`, with
// `settings`: new(), the stores of the parameters, init(), then channel_volume() for every channel where the settings
// give the channels a level other than kFullVolume. Where the settings have a rise of the music's volume, the store of
// the volume is 0. The store of the song has bit 0 of GameStep::song_values set. Throws std::invalid_argument where
// detection didn't read the routines of the game's copy, found no channel_volume() for such a level, or where the
// settings have a rate of sound effects that the build doesn't.
std::vector<agb::GameStep> StartSteps(const DriverInfo& info, uint32_t song, const PlayerSettings& settings = {});

class GameDriver : public agb::FifoGameDriver
{
public:
    // Loads the cartridge, sets the library up and starts the song whose Song::entry is `song` (StartSteps()). Throws
    // std::invalid_argument as StartSteps() does, and std::runtime_error when a routine fails.
    GameDriver(const Rom& rom, const DriverInfo& info, uint32_t song, const PlayerSettings& settings = {});

    // Runs one frame: the interrupt routine, the store of the music's volume while it rises
    // (PlayerSettings::volume_rise), then play.
    void Frame();

    // Sets the music's volume in the parameters block. Play reads it at each frame.
    void SetVolume(uint8_t volume);

    // Returns the address of the library's variables.
    uint32_t Variables();

private:
    Routines routines_;
    Build build_;
    std::vector<uint32_t> rise_; // the music's volume at each frame of the game's rise after init
    uint64_t frames_ = 0;
};

} // namespace agblib::gax
