// SPDX-License-Identifier: MIT

// Song conversion: the driver model's output -> MIDI file + SoundFont instruments.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/agb/song_plan.h"
#include "agblib/mp2k/driver.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/mp2k/soundfont.h"

namespace agblib::sequence_export::mp2k
{
using agblib::agb::Rom;
using agblib::mp2k::DriverInfo;
using agblib::sequence_export::agb::ConvertSettings;
using agblib::sequence_export::agb::SongReport;

// Returns the reverb time in seconds of a song's reverb `reverb` (0 to 127) in a driver of `info`, or of Camelot's echo
// in a driver with Camelot's mixer: the time of its enhanced form (agblib::mp2k::EnhancedReverb) on a centred impulse.
// The reverb repeats each part of the buffer a pass later. No value without a reverb, or where the measure gives none.
std::optional<double> ReverbSeconds(const DriverInfo& info, int reverb);

// Works out a song's length, loop and tracks the way ConvertSong() does, without writing anything.
SongReport InspectSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings);

// Converts one song. If `shared` is supplied, adds its presets to that SoundFont (see
// SoundfontBuilder::SharedPreset()); otherwise writes a SoundFont next to the MIDI file.
SongReport ConvertSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings,
                       SoundfontBuilder* shared);

// A song's files in memory, and the report of their conversion.
struct SongFiles
{
    SongReport report;
    std::vector<uint8_t> midi;
    std::vector<uint8_t> sf2;
};

// Converts one song as ConvertSong() does with a SoundFont of its own, and gives the files' bytes in place of writing
// them. The report names no paths, and `settings.out_dir` and `settings.base_name` don't matter. The files are whole
// only when the report is ok and not silent.
SongFiles ConvertSongFiles(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings);

// A voice group's SoundFont in memory, and the warnings of its conversion.
struct VoiceGroupFiles
{
    bool ok = false; // the SoundFont holds a preset
    std::vector<std::string> warnings;
    std::vector<uint8_t> sf2;
};

// Converts the voices at `programs` of the voice group at `voices` to a SoundFont titled `title`. Each voice becomes
// the instrument that ConvertSong's SoundFont contains for it, with a preset at its program in bank 0. A pulse or saw
// synth voice gets a zone for each key. A voice that has nothing to play gets no preset, and a warning. `settings`
// gives the program's name and psg_exclusive. Without a preset, the SoundFont stays empty.
VoiceGroupFiles ConvertVoiceGroup(const Rom& rom, const DriverInfo& info, uint32_t voices,
                                  const std::vector<int>& programs, const ConvertSettings& settings,
                                  const std::string& title);

} // namespace agblib::sequence_export::mp2k
