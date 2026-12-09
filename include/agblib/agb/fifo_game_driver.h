// SPDX-License-Identifier: MIT

// The base of a game's copy of a driver that mixes for the FIFOs, run on the GBA's CPU (agb::System): the system, and
// the bytes of the last mix in the order that the FIFOs play them.

#pragma once

#include <cstdint>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"

namespace agblib::agb
{

class FifoGameDriver
{
public:
    FifoGameDriver(const FifoGameDriver&) = delete;
    FifoGameDriver& operator=(const FifoGameDriver&) = delete;

    // The bytes that the last mix wrote for the FIFOs.
    const std::vector<int8_t>& Output() const;

    System& Gba();

protected:
    // Loads the cartridge.
    explicit FifoGameDriver(const Rom& rom);
    ~FifoGameDriver() = default;

    // Sets the output to the `samples` bytes of the buffer at `buffer`.
    void ReadOutput(uint32_t buffer, uint32_t samples);

    System system_;
    std::vector<int8_t> output_;
};

} // namespace agblib::agb
