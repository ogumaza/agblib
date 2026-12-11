// SPDX-License-Identifier: MIT

// Song conversion: sequencer output -> MIDI file + SoundFont instruments.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "seqlib/sfz/track_file.h"

#include "agblib/agb/rom.h"
#include "agblib/konami/driver.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/konami/soundfont.h"

namespace agblib::sequence_export::konami
{

using agblib::sequence_export::agb::ConvertSettings;
using agblib::sequence_export::agb::SongReport;
using agblib::sequence_export::agb::SongVersion;

// Returns the versions of a song that ConvertSong() writes: the song as a request leaves it, and for a song of
// DriverInfo::live_songs the song as the live stage plays it.
std::vector<SongVersion> SongVersions(const DriverInfo& info, int song);

// Returns the reverb time in seconds of an echo bus with a feedback of `feedback` over 256 and a delay of
// `delay_blocks` blocks (0 for the line's 256), in a driver of `info`: the time of its enhanced form
// (agblib::konami::EnhancedEchoLine) on a centred impulse. No value without a feedback, or where the measure gives
// none.
std::optional<double> EchoSeconds(const DriverInfo& info, uint8_t feedback, uint8_t delay_blocks);

// Works out a song's length, loop and tracks the way ConvertSong() does, without writing anything.
SongReport InspectSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings);

// Converts one song. If `shared` is supplied, adds instruments to it with bank = song; otherwise writes a separate SF2
// next to the MIDI file.
SongReport ConvertSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings,
                       SoundfontBuilder* shared);

// A song's files in memory, and the report of their conversion. The SFZ files play the MIDI file as the SoundFont
// does: one for each MIDI track, with the track's presets (agb/sfz.h).
struct SongFiles
{
    SongReport report;
    std::vector<uint8_t> midi;
    std::vector<uint8_t> sf2;
    seqlib::sfz::Instruments sfz;
};

// Converts one song as ConvertSong() does with a SoundFont of its own, and gives the files' bytes in place of writing
// them, with the SFZ files too. The report names no paths, and `settings.out_dir` and `settings.base_name` don't
// matter. The files are whole only when the report is ok and not silent.
SongFiles ConvertSongFiles(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings);

// Writes a text listing of every command of every track of a song. Returns false and sets `error` on failure.
bool DumpSong(const Rom& rom, const DriverInfo& info, int song, const std::string& path, std::string& error);

} // namespace agblib::sequence_export::konami
