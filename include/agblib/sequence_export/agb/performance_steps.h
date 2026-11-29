// SPDX-License-Identifier: MIT

// The steps that the GBA drivers' performances for an editor share (each driver's PerformSong()): the stretch that runs
// a command, the times of a performance in frames, the changes of a track's mix, and a track's preset and note events.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "ntdlib/sequence_export/performance.h"
#include "ntdlib/sequence_export/steps/performance_events.h"

#include "agblib/agb/gba.h"

namespace agblib::sequence_export::agb
{

// The stretch that runs a command (ntdlib's steps).
using ntdlib::sequence_export::steps::StretchOf;

// The times of a song that a frame-timed conversion played.
struct FrameTimes
{
    bool truncated = false; // the conversion stopped at its time limit
    bool loops = false;
    uint32_t loop_start = 0; // frames
    uint32_t loop_end = 0;
    uint32_t end_frame = 0;
    uint32_t end_tick = 0;     // the MIDI file's end
    double quarter_frames = 0; // the frames of a quarter note at the song's first tempo, or 0 where it has none
};

// Sets the times of a performance `perf` whose ticks are the driver's frames, from what a conversion played,
// `converted`: whether it stopped at the time limit, its end, its length in seconds, the end of its MIDI file, its loop
// of `loops` passes, and one tempo, with a quarter note of the song's first tempo rounded to whole frames, or 24 frames
// where the song has none.
template <typename Perf>
void SetFrameTimes(Perf& perf, const FrameTimes& converted, int loops)
{
    perf.truncated = converted.truncated;
    perf.end_tick = converted.end_frame;
    perf.seconds = double(converted.end_frame) / agblib::agb::kFrameRate;
    perf.midi_end_tick = converted.end_tick;
    if (converted.loops)
    {
        perf.loop = seqlib::midi::Performance::Loop{converted.loop_start, converted.loop_end};
        perf.loops = loops;
    }

    perf.timebase = uint32_t(std::max(std::lround(converted.quarter_frames), 1L));
    if (converted.quarter_frames <= 0)
    {
        perf.timebase = 24;
    }

    perf.tempo.push_back({0, 60 * agblib::agb::kFrameRate / perf.timebase});
}

// Sets `setting` of a track's mix to `value` at `tick`. A later change of the setting in the same tick replaces an
// earlier one.
inline void AddMixChange(std::vector<ntdlib::sequence_export::MixChange>& changes, uint32_t tick,
                         ntdlib::sequence_export::Mix setting, int value)
{
    const auto same = std::find_if(changes.rbegin(), changes.rend(), [&](const ntdlib::sequence_export::MixChange& c)
                                   { return c.tick == tick && c.setting == setting; });
    if (same != changes.rend())
    {
        same->value = int16_t(value);
    }
    else
    {
        changes.push_back({tick, setting, int16_t(value)});
    }
}

// Sets the volume of a track's mix to `value` at `tick`, where the track's mix changes only its volume. A later change
// in the same tick replaces an earlier one.
inline void AddVolumeChange(std::vector<ntdlib::sequence_export::MixChange>& changes, uint32_t tick, int value)
{
    if (!changes.empty() && changes.back().tick == tick)
    {
        changes.back().value = int16_t(value);
        return;
    }

    changes.push_back({tick, ntdlib::sequence_export::Mix::kVolume, int16_t(value)});
}

// A track's preset and note events (ntdlib's steps).
using ntdlib::sequence_export::steps::AddNoteEvents;
using ntdlib::sequence_export::steps::AddPresetEvent;
using ntdlib::sequence_export::steps::SortTrackEvents;

} // namespace agblib::sequence_export::agb
