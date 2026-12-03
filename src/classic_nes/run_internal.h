// SPDX-License-Identifier: MIT

// The runs of a game's start on agb::System.

#pragma once

#include <cstdint>

#include "agblib/agb/system.h"

namespace agblib::classic_nes::internal
{

// Starts the CPU of `gba` at the entry code `entry`, as the console's BIOS leaves it.
void StartAt(agb::System& gba, uint32_t entry);

// Runs to the instruction at `address`. Throws std::runtime_error when the CPU stops elsewhere or doesn't get there
// within a limit.
void RunTo(agb::System& gba, uint32_t address);

// Runs the one instruction at the PC.
void RunOne(agb::System& gba);

} // namespace agblib::classic_nes::internal
