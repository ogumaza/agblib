// SPDX-License-Identifier: MIT

#include "agblib/krawall/instruments.h"

#include <cstdint>
#include <optional>

#include "ntdlib/krawall/instruments.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"

namespace agblib::krawall
{

std::optional<Sample> ReadSample(const Rom& rom, const DriverInfo& info, int number)
{
    return ntdlib::krawall::ReadSample(ModulesRom(rom, info).View(), info, number);
}

std::optional<Instrument> ReadInstrument(const Rom& rom, const DriverInfo& info, const ModuleInfo& module,
                                         uint16_t instrument)
{
    return ntdlib::krawall::ReadInstrument(ModulesRom(rom, info).View(), info, module, instrument);
}

std::optional<Lookup> LookUpInstrument(const Rom& rom, const DriverInfo& info, const ModuleInfo& module,
                                       uint16_t instrument, uint8_t note)
{
    return ntdlib::krawall::LookUpInstrument(ModulesRom(rom, info).View(), info, module, instrument, note);
}

} // namespace agblib::krawall
