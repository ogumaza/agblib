// SPDX-License-Identifier: MIT

// The conversion of a ROM's Krawall modules: ntdlib's conversion (ntdlib/sequence_export/krawall/convert.h) with the
// GBA's model of the player, writing a MIDI file and the SoundFont of its instruments.

#pragma once

#include <cstdint>
#include <vector>

#include "ntdlib/sequence_export/krawall/soundfont.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/krawall/soundfont.h"

namespace agblib::sequence_export::krawall
{

using agblib::agb::Rom;
using agblib::krawall::DriverInfo;
using agblib::sequence_export::agb::ConvertSettings;
using agblib::sequence_export::agb::SongReport;
using ntdlib::sequence_export::krawall::InstrumentSet;

// Works out a module's length, loop and channels the way ConvertSong() does, without writing anything.
// ConvertSettings::frame_timing has no effect on a module's conversion. The player's ticks fall on samples rather than
// frames.
SongReport InspectSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings);

// Converts one module. If `shared` is supplied, the module's instruments are added to it for a shared SoundFont;
// otherwise a SoundFont is written next to the MIDI file.
SongReport ConvertSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings,
                       InstrumentSet* shared);

// A module's files in memory, and the report of their conversion.
struct SongFiles
{
    SongReport report;
    std::vector<uint8_t> midi;
    std::vector<uint8_t> sf2;
};

// Converts one module as ConvertSong() does with a SoundFont of its own, and gives the files' bytes in place of writing
// them. The report names no paths, and `settings.out_dir` and `settings.base_name` don't matter. The files are whole
// only when the report is ok and not silent.
SongFiles ConvertSongFiles(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings);

} // namespace agblib::sequence_export::krawall
