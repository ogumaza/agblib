// SPDX-License-Identifier: MIT

// The plan of a song's conversion from its tracks' loops and ends. Every GBA driver's conversion makes it this way.

#pragma once

#include <cstdint>
#include <vector>

#include "ntdlib/sequence_export/steps/pass_comparison.h"

namespace agblib::agb
{

// The pass that the marked loop starts at, and the comparison of the first two passes.
using ntdlib::sequence_export::steps::LoopStart;
using ntdlib::sequence_export::steps::PassComparison;

// The most times as long as the longest of its tracks' loops that a song's loop can be.
constexpr uint64_t kMaxLoopFactor = 8;

// Returns the length of a song's loop from its looping tracks' loop lengths: at least one, each above 0. The length is
// the shortest one that each of them divides: every track is then back where its loop started. Where that would be
// more than kMaxLoopFactor times as long as the longest of them, it is the longest.
uint64_t LoopLength(const std::vector<uint64_t>& lengths);

// A track's loop and end in its driver's ticks, read from its commands without timing them. Each driver's ScanTrack()
// says which command counts as the last command of a track without a loop.
struct TrackLayout
{
    bool loops = false;
    uint64_t loop_start = 0;   // the tick that the loop starts at, the first time through
    uint64_t loop_end = 0;     // the tick at which the track goes back to the loop's start
    uint64_t end = 0;          // the end of a track without a loop
    uint64_t last_command = 0; // the tick by which a track without a loop has played its last command
};

// The stretch of a song that a conversion covers: its loop, and the tick at which the MIDI file ends.
struct SongPlan
{
    bool loops = false;
    uint64_t loop_start = 0; // the latest of the looping tracks' loop starts and the other tracks' last commands
    uint64_t loop_end = 0;   // the loop start plus the length LoopLength() gives for the tracks' loops
    uint64_t end = 0;
};

// The longest silence that a song without a loop keeps after its last sound has died away, in seconds. A song can end
// long after that point: a tempo change, a controller's change or a track's end can come after a long wait. When the
// end is further than this after the last sound, the song ends where that sound dies away. Nothing after that point can
// be heard, and a player would show the silence as part of the song.
constexpr double kMaxSilentEndSeconds = 10.0;

// Plans a conversion from the layouts of a song's tracks: looping songs play `loops` passes; other songs run until the
// last track ends. Tracks can have different loop points and lengths. The overall loop starts once all looping tracks
// have entered their loops and all other tracks have played their last command. It ends when all looping tracks return
// to their loop starts, subject to the length limit in LoopLength(). `start_pass` is the pass through the loop that the
// marked loop starts at.
SongPlan PlanSong(const std::vector<TrackLayout>& tracks, int loops, LoopStart start_pass);

} // namespace agblib::agb
