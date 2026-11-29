// SPDX-License-Identifier: MIT

#include "agblib/krawall/commands.h"

#include <cstdint>

#include "ntdlib/krawall/commands.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"

namespace agblib::krawall
{

uint32_t SequenceAddress(const Rom& rom, const DriverInfo& info, int sequence)
{
    return ntdlib::krawall::SequenceAddress(ModulesRom(rom, info).View(), info, sequence);
}

Decoded DecodeRomSequence(const Rom& rom, const DriverInfo& info, int sequence)
{
    return ntdlib::krawall::DecodeModuleSequence(ModulesRom(rom, info).View(), info, sequence);
}

} // namespace agblib::krawall
