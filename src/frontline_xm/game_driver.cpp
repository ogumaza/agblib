// SPDX-License-Identifier: MIT

#include "agblib/frontline_xm/game_driver.h"

#include <cstdint>

#include "agblib/agb/game_steps.h"
#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/frontline_xm/driver.h"

namespace agblib::frontline_xm
{

GameDriver::GameDriver(const Rom& rom, const DriverInfo& info) : FifoGameDriver(rom), rom_(rom), info_(info)
{
    agb::RunSteps(system_, SetUpSteps(info_));
}

void GameDriver::Start(int song)
{
    agb::RunSteps(system_, StartSteps(info_, song));
}

void GameDriver::Frame()
{
    const uint32_t buffer = system_.Load(info_.library.state + kStateOutput, 4);
    system_.Call(info_.library.frame);
    ReadOutput(buffer, info_.FrameSamples(rom_));
    system_.Call(info_.library.swap);
}

} // namespace agblib::frontline_xm
