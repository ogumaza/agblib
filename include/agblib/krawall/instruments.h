// SPDX-License-Identifier: MIT

// The instruments and samples that Krawall's modules play (ntdlib/krawall/instruments.h), read from a ROM. The player
// reads instruments and samples through the unpacked copy of the ROM (DriverInfo::unpacked) where there is one.

#pragma once

#include <cstdint>
#include <optional>

#include "ntdlib/krawall/instruments.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"

namespace agblib::krawall
{

using agblib::agb::Rom;
using ntdlib::krawall::Instrument;
using ntdlib::krawall::Lookup;
using ntdlib::krawall::ModuleInfo;
using ntdlib::krawall::Sample;

// Read a sample, an instrument and a row's lookup of the ROM, as ntdlib::krawall::ReadSample(), ReadInstrument() and
// LookUpInstrument() do.
std::optional<Sample> ReadSample(const Rom& rom, const DriverInfo& info, int number);
std::optional<Instrument> ReadInstrument(const Rom& rom, const DriverInfo& info, const ModuleInfo& module,
                                         uint16_t instrument);
std::optional<Lookup> LookUpInstrument(const Rom& rom, const DriverInfo& info, const ModuleInfo& module,
                                       uint16_t instrument, uint8_t note);

} // namespace agblib::krawall
