// SPDX-License-Identifier: MIT

// The performance of a piece of a ROM's Krawall for an editor (ntdlib/sequence_export/krawall/performance.h), played on
// the GBA's model of the player as ConvertSong does.

#pragma once

#include "ntdlib/sequence_export/krawall/performance.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"
#include "agblib/sequence_export/agb/settings.h"

namespace agblib::sequence_export::krawall
{

using ntdlib::sequence_export::krawall::Performance;

// Plays piece `song` as ConvertSong does with `settings`, and records its performance. Offsets count from the address
// of the module's first pattern: agblib::krawall::DecodeRomSequence decodes the bytes from there, and
// ntdlib::krawall::SequenceOfSong gives the sequence. In the modified build, the addresses are in the unpacked modules
// (DriverInfo::unpacked). A piece that the game doesn't have gives a performance without tracks, with a warning.
Performance PerformSong(const agblib::agb::Rom& rom, const agblib::krawall::DriverInfo& info, int song,
                        const agb::ConvertSettings& settings);

} // namespace agblib::sequence_export::krawall
