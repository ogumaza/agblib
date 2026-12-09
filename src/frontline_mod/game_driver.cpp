// SPDX-License-Identifier: MIT

#include "agblib/frontline_mod/game_driver.h"

#include <cstdint>

#include "agblib/agb/game_steps.h"
#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/frontline_mod/driver.h"

namespace agblib::frontline_mod
{
namespace
{

using agblib::agb::kIwramBase;

// The mixer's context: the word of the buffer that it filled last as an offset from the first buffer.
constexpr uint32_t kContextBuffer = 0x10;

} // namespace

GameDriver::GameDriver(const Rom& rom, const DriverInfo& info) : FifoGameDriver(rom), info_(info)
{
    for (uint32_t address = info_.copy_start; address < info_.copy_end; address++)
    {
        system_.Store(address, 1, rom.U8(info_.image_base + (address - kIwramBase)));
    }

    agb::RunSteps(system_, info_.init);
}

void GameDriver::Start(uint32_t module, uint32_t order, int32_t step)
{
    agb::RunSteps(system_, StartSteps(info_, module, order, step));
}

void GameDriver::Frame()
{
    system_.Call(info_.player);
    system_.Call(info_.mixer, std::array<uint32_t, 1>{info_.context});

    ReadOutput(info_.output + system_.Load(info_.context + kContextBuffer, 4), info_.mixer_settings.samples);
}

} // namespace agblib::frontline_mod
