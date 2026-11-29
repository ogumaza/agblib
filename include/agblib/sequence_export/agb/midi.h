// SPDX-License-Identifier: MIT

// The GBA conversions' names for seqlib's MIDI file builder, the drum channel, the pitch bend ranges and values and the
// levels that the drivers share, the writer of a channel's track that some drivers share (ntdlib's steps), and the laws
// of the levels (ntdlib's linear_pan.h).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ntdlib/sequence_export/linear_pan.h"
#include "ntdlib/sequence_export/steps/channel_writer.h"
#include "seqlib/midi/builder.h"

#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/agb/song_banks.h"

namespace agblib::sequence_export::agb
{

namespace cc = seqlib::midi::cc;

using ntdlib::sequence_export::LevelsToControllers;
using seqlib::midi::LevelsToControllers;
using MidiFile = seqlib::midi::FileBuilder;
using MidiTrack = seqlib::midi::TrackBuilder;

using ntdlib::sequence_export::steps::BendRangeFor;
using ntdlib::sequence_export::steps::BendValue;
using ntdlib::sequence_export::steps::kDrumChannel;
using ntdlib::sequence_export::steps::kMaxBendRange;
using ntdlib::sequence_export::steps::kSmallBend;
using ntdlib::sequence_export::steps::MelodicChannel;

// Returns the MIDI value that plays a level of `level` / `full` in a straight line: 127 × √(level / full), rounded,
// from `lowest` to 127. SoundFont players square velocity and controller 7 by default. A note-on's velocity takes a
// `lowest` of 1.
inline int SquareRootValue(double level, double full, int lowest)
{
    return std::clamp(int(std::lround(127 * std::sqrt(std::max(0.0, level) / full))), lowest, 127);
}

// Returns the pitch bend value for a pitch offset of `offset` steps, `semitone` of which make a semitone, with a bend
// range of `range` semitones, at least 1. The value is rounded to the nearest, with halves away from 0.
inline int FixedBendValue(int64_t offset, int64_t semitone, int range)
{
    const int64_t scaled = offset * 8192;
    const int64_t unit = int64_t(range) * semitone;
    const int64_t steps = scaled >= 0 ? (scaled + unit / 2) / unit : -((-scaled + unit / 2) / unit);
    return int(std::clamp<int64_t>(8192 + steps, 0, 16383));
}

using ntdlib::sequence_export::steps::ChannelWriter;
using ntdlib::sequence_export::steps::NumberedPreset;

using ntdlib::sequence_export::FullLevelsWarning;
using ntdlib::sequence_export::LevelLaw;
using ntdlib::sequence_export::LevelTally;
using ntdlib::sequence_export::TrackLevels;

// Returns the law by which a conversion with `settings` writes a voice's levels on the two sides in CC10 and CC11: the
// sin/cos law of SoundFont's players, or with ConvertSettings::linear_pans, the linear law of a mixer that pans
// linearly. `side` is the level at which the driver plays one side at full scale. The linear law plays the sum of a
// voice's levels at the full volume of ConvertSettings::linear_channels channels at `side` each (ntdlib's LevelLaw).
// With one channel, a voice plays at the driver's level, up to one channel's full scale. With two, each channel plays
// the voice at half the driver's level, and the two give the driver's level together.
inline LevelLaw LevelLawOf(const ConvertSettings& settings, double side)
{
    return {.linear = settings.linear_pans, .full = side * settings.linear_channels};
}

} // namespace agblib::sequence_export::agb
