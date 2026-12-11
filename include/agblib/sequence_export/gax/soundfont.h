// SPDX-License-Identifier: MIT

// The SoundFont of the waves that a song's notes play.

#pragma once

#include <compare>
#include <cstdint>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/song.h"
#include "agblib/sequence_export/agb/module_conversion.h"
#include "agblib/sequence_export/agb/sf2.h"

namespace agblib::sequence_export::gax
{

using agblib::agb::Rom;
using agblib::gax::WaveSettings;
using agblib::sequence_export::agb::kModuleSampleDigits;
using agblib::sequence_export::agb::ModuleInstruments;
using agblib::sequence_export::agb::Sf2File;

// The MIDI key that a SoundFont sample is recorded on, and the rate at which the driver plays a wave on it before the
// wave's fine tune: the pitch 0x600, four octaves below the table's octave.
constexpr int kRootKey = 60;
constexpr double kRootRate = 8372.02;

// Returns the rate in hertz at which the driver plays a wave with the fine tune `fine_tune` on kRootKey. The wave's
// SoundFont sample has that rate.
uint32_t SampleRate(int16_t fine_tune);

// A window that moves through a wave, as a note plays it: the instrument and the slot whose settings move it, the
// mixer's step at the note's start in 2048ths of a point a sample, the samples of a frame, and the points that the
// longest note of the song at that step plays. All 0 for a wave without a moving window. `layout` is the layout of the
// instrument, and `unsigned_timer` is Build::unsigned_countdowns.
struct NoteWindow
{
    auto operator<=>(const NoteWindow&) const = default;

    uint32_t instrument = 0;
    uint8_t slot = 0;
    uint32_t step = 0;
    uint32_t frame_samples = 0;
    uint64_t points = 0;
    agblib::gax::Layout layout = agblib::gax::Layout::kHeader;
    bool unsigned_timer = false;
};

// A wave as a note plays it: its points, its loop, its fine tune, the rate at which kRootKey plays it, the point that
// the note starts from, and its moving window. Lengths and loop points count whole points.
struct PlayedSample
{
    auto operator<=>(const PlayedSample&) const = default;

    uint32_t points = 0;     // the address of the wave's first point
    uint32_t size = 0;       // the wave's points
    uint32_t loop_start = 0; // the loop, up to loop_end. Both are 0 for a wave that plays once or moves a window
    uint32_t loop_end = 0;
    bool ping_pong = false; // the loop plays forwards and backwards in turn
    int16_t fine_tune = 0;
    uint32_t rate = 0;   // Hz
    uint32_t offset = 0; // the point of the SoundFont sample that the note starts from
    NoteWindow window;
    bool signed_points = false; // the points are signed bytes (gax::Mixer::kSignedPoints), not unsigned
};

// The places in a wave of the points that the mixer reads while a window moves, one for each point that it passes,
// and the loop over them: from `loop_start` to the end, or none where `loops` is false.
struct UnrolledWindow
{
    std::vector<uint32_t> places;
    bool loops = false;
    uint32_t loop_start = 0;
};

// Unrolls a moving window of a wave with `settings` for a note at the mixer's step `step` (in 2048ths of a point a
// sample), with `frame_samples` samples a frame, that plays `points` points. The place within the window goes on point
// by point and goes back by the window's size at its end. The window moves at the end of each frame that
// gax::StepWindow() moves it in, with its `unsigned_timer`. The result is as long as `points`, or as the window's first
// cycle where `points` outlasts it: from the first frame whose window comes back, the result loops over the frames
// since its earlier time.
UnrolledWindow UnrollWindow(const WaveSettings& settings, uint32_t step, uint32_t frame_samples, uint64_t points,
                            bool unsigned_timer = false);

// Each instrument is a wave played from a given point, at a pitch where its window moves. Instruments become SoundFont
// presets, numbered in order of first use. A shared SoundFont can use one set for all the game's songs.
//
// A sample's points are the wave's, from 8 bits, unsigned or signed as the build's mixer reads them, to signed 16. A
// forward loop stays as it is. A loop that plays forwards and backwards becomes the wave's points up to the loop's end,
// then the loop's points backwards without its two end points: the mixer turns round one step back from the last point
// that it read. A wave with a moving window becomes the points that UnrollWindow() gives for the note's step. The zones
// keep the default release, the shortest that the format allows: the driver's envelopes are in the notes' levels.
class InstrumentSet
{
public:
    // Returns the program of `sample`, wave `number` of its song's table of waves, adding it if it's new. Programs from
    // 128 on go in the banks after the first.
    int Program(const PlayedSample& sample, int number);

    // Returns the SoundFont of the instruments.
    Sf2File Build(const Rom& rom) const;

private:
    ModuleInstruments<PlayedSample> instruments_{kModuleSampleDigits};
};

} // namespace agblib::sequence_export::gax
