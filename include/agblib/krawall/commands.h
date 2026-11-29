// SPDX-License-Identifier: MIT

// The patterns of Krawall's modules in the common form of `ntdlib::commands` (ntdlib/krawall/commands.h), read from a
// ROM. In the modified build, a ROM's modules are packed, and the sequences come from the unpacked modules
// (DriverInfo::unpacked).

#pragma once

#include <cstdint>

#include "ntdlib/krawall/commands.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"

namespace agblib::krawall
{

using agblib::agb::Rom;
using ntdlib::krawall::Decoded;

// The address of sequence `sequence`'s first byte: its module's first pattern, or 0 where the module's header can't be
// read. In the modified build, the address is in the unpacked modules. Throws std::out_of_range past SequenceCount().
uint32_t SequenceAddress(const Rom& rom, const DriverInfo& info, int sequence);

// Decodes sequence `sequence` of the ROM (ntdlib::krawall::DecodeModuleSequence). In the modified build, the bytes come
// from the unpacked modules. Throws the exceptions of DecodeModuleSequence().
Decoded DecodeRomSequence(const Rom& rom, const DriverInfo& info, int sequence);

} // namespace agblib::krawall
