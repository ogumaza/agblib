// SPDX-License-Identifier: MIT

#include "agblib/agb/fifo_game_driver.h"

#include <cstdint>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"

namespace agblib::agb
{

FifoGameDriver::FifoGameDriver(const Rom& rom) : system_(rom)
{
}

const std::vector<int8_t>& FifoGameDriver::Output() const
{
    return output_;
}

System& FifoGameDriver::Gba()
{
    return system_;
}

void FifoGameDriver::ReadOutput(uint32_t buffer, uint32_t samples)
{
    output_.resize(samples);
    for (uint32_t i = 0; i < samples; i++)
    {
        output_[i] = int8_t(system_.Load(buffer + i, 1));
    }
}

} // namespace agblib::agb
