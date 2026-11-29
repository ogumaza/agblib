// SPDX-License-Identifier: MIT

// The SoundFont file of the game's samples that a module's notes play (ntdlib/sequence_export/krawall/soundfont.h).

#pragma once

#include "ntdlib/sequence_export/krawall/soundfont.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"
#include "agblib/sequence_export/agb/sf2.h"

namespace agblib::sequence_export::krawall
{

using agblib::agb::Rom;
using agblib::krawall::DriverInfo;
using agblib::sequence_export::agb::Sf2File;
using ntdlib::sequence_export::krawall::InstrumentSet;

// Returns the SoundFont file of the instruments of `set`, with the samples of `rom`.
Sf2File SoundFontOf(const InstrumentSet& set, const Rom& rom, const DriverInfo& info);

} // namespace agblib::sequence_export::krawall
