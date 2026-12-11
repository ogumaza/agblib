// SPDX-License-Identifier: MIT

#include "agblib/gax/game_driver.h"

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "ntdlib/arm/cpu.h"

#include "agblib/agb/fifo_game_driver.h"
#include "agblib/agb/game_steps.h"
#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/player.h"

namespace agblib::gax
{

namespace
{

// The offset of the samples a frame in the music's mixer (Build::variables_mixer).
constexpr uint32_t kMixerSamples = 0x04;

// The channel argument of the library's channel_volume routine for every channel of the music.
constexpr uint32_t kAllChannels = 0xFFFFFFFF;

// The BIOS call that the start-up code makes first: RegisterRamReset. The memory is already clear.
constexpr uint32_t kRegisterRamReset = 0x01;

// The most instructions of the start-up code's part in ARM code.
constexpr int kStartUpInstructions = 100000;

// Runs the game's start-up code from the cartridge's entry up to its first instruction in Thumb code. The ARM part
// copies the game's images of IWRAM and EWRAM: IWRAM then holds the routines in RAM that the library calls, such as
// the division.
void RunStartUp(agb::System& gba)
{
    gba.on_swi = [](uint32_t number)
    {
        return number == kRegisterRamReset;
    };
    gba.Cpu().Jump(agb::kRomBase, ntdlib::arm::Mode::kSystem);
    gba.Cpu().SetReg(13, agb::System::kStack);
    int instructions = 0;
    while ((gba.Cpu().Pc() & 1) == 0 && instructions < kStartUpInstructions)
    {
        gba.Cpu().Run(1);
        ++instructions;
    }

    gba.on_swi = nullptr;
    if ((gba.Cpu().Pc() & 1) == 0)
    {
        throw std::runtime_error("the game's start-up code doesn't reach Thumb code: it stops at " +
                                 agb::Hex(gba.Cpu().Pc()));
    }
}

} // namespace

std::vector<agb::GameStep> StartSteps(const DriverInfo& info, uint32_t song, const PlayerSettings& settings)
{
    const Routines routines = info.GameRoutines();
    if (info.build == nullptr || routines.init == 0)
    {
        throw std::invalid_argument("detection didn't read the routines of the game's copy of the library");
    }

    // The parameters that a game sets, then init, then the level of the channels. new() leaves the rates, the effects'
    // channels and the volume at their defaults.
    const Build& b = *info.build;
    std::vector<agb::GameStep> steps = {
        {.address = routines.new_params | 1, .values = {kGameParams}},
        {.address = kGameParams + kParamsWorkspace, .values = {kGameWorkspace}, .size = 4},
        {.address = kGameParams + kParamsWorkspaceSize, .values = {kGameWorkspaceSize}, .size = 4},
        {.address = kGameParams + b.params_volume,
         .values = {settings.volume_rise != 0 ? 0u : uint32_t(settings.volume)},
         .size = 2},
        {.address = kGameParams + b.params_checks, .values = {0}, .size = 1},
    };
    if (settings.rate != 0)
    {
        steps.push_back({.address = kGameParams + kParamsRate, .values = {settings.rate}, .size = 2});
    }

    if (settings.fx_rate != 0)
    {
        if (b.params_fx_rate == 0)
        {
            throw std::invalid_argument("the build of the game's copy of the library has no rate of sound effects");
        }

        steps.push_back({.address = kGameParams + b.params_fx_rate, .values = {settings.fx_rate}, .size = 2});
    }

    if (settings.fx_set != 0)
    {
        steps.push_back({.address = kGameParams + b.params_fx_set, .values = {settings.fx_set}, .size = 4});
        steps.push_back({.address = kGameParams + b.params_fx_channels, .values = {settings.fx_channels}, .size = 2});
    }

    if (b.params_speed_offset != 0)
    {
        steps.push_back(
            {.address = kGameParams + b.params_speed_offset, .values = {uint8_t(settings.speed_offset)}, .size = 1});
    }

    steps.push_back({.address = kGameParams + b.params_song, .values = {song}, .size = 4, .song_values = 1});
    steps.push_back({.address = routines.init | 1, .values = {kGameParams}});

    // The level of the channels, where the game gives them one after init.
    if (settings.channel_volume != kFullVolume)
    {
        if (routines.channel_volume == 0)
        {
            throw std::invalid_argument("detection didn't find the library's channel_volume routine");
        }

        steps.push_back({.address = routines.channel_volume | 1, .values = {kAllChannels, settings.channel_volume}});
    }

    return steps;
}

GameDriver::GameDriver(const Rom& rom, const DriverInfo& info, uint32_t song, const PlayerSettings& settings)
    : FifoGameDriver(rom), routines_(info.GameRoutines()), rise_(RisingVolumes(settings))
{
    const std::vector<agb::GameStep> steps = StartSteps(info, song, settings);
    build_ = *info.build;
    RunStartUp(system_);
    agb::RunSteps(system_, steps);
}

void GameDriver::Frame()
{
    // The games' sound updates store a step of the rise of the music's volume before play.
    system_.Call(routines_.interrupt | 1);
    if (frames_ < rise_.size())
    {
        system_.Store(kGameParams + build_.params_volume, 2, rise_[size_t(frames_)]);
    }

    ++frames_;

    // Play mixes into the half of the double buffer that the variables name, then switches to the other half.
    const uint32_t variables = Variables();
    const uint32_t half = system_.Load(variables + build_.variables_half, 4);
    system_.Call(routines_.play | 1);

    const uint32_t samples = system_.Load(system_.Load(variables + build_.variables_mixer, 4) + kMixerSamples, 2);
    ReadOutput(system_.Load(variables + build_.variables_output, 4) + half * samples, samples);
}

void GameDriver::SetVolume(uint8_t volume)
{
    system_.Store(kGameParams + build_.params_volume, 2, volume);
}

uint32_t GameDriver::Variables()
{
    return system_.Load(routines_.variables, 4);
}

} // namespace agblib::gax
