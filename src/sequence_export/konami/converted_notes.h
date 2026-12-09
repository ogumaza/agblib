// SPDX-License-Identifier: MIT

// The notes that the conversion of a song of Konami's driver writes, for the song's performance.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/konami/driver.h"
#include "agblib/konami/sequencer.h"
#include "agblib/sequence_export/agb/performance_steps.h"
#include "agblib/sequence_export/agb/settings.h"

namespace agblib::sequence_export::konami
{

// A note of the MIDI file, with the frames that the driver plays it in and its ticks in the file. `played` is the track
// whose output the note's channel plays in its first frame: the track before it where an older revision's pan sends
// that track's output to the next PSG channel, and else the note's track.
struct ConvertedNote
{
    int track = 0;
    int played = 0;
    uint32_t on_frame = 0;
    uint32_t off_frame = 0;
    uint32_t on_tick = 0;
    uint32_t off_tick = 0;
    int key = 0;
    int velocity = 0;
    int bank = 0;
    int program = 0;
};

// A song as its conversion plays it.
struct ConvertedSong : agb::FrameTimes
{
    std::vector<std::string> warnings;
    std::vector<agblib::konami::TrackRead> reads; // each read of the tracks' data
    std::vector<ConvertedNote> notes;             // each track's notes in order, the tracks in order
};

// Plays `song` as ConvertSong() does with `settings`. Each note of the MIDI file becomes a note of the result.
ConvertedSong ConvertedNotes(const agblib::agb::Rom& rom, const agblib::konami::DriverInfo& info, int song,
                             const agb::ConvertSettings& settings);

} // namespace agblib::sequence_export::konami
