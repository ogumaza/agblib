// SPDX-License-Identifier: MIT

#include "agblib/sequence_export/gax/soundfont.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/player.h"
#include "agblib/gax/song.h"
#include "agblib/sequence_export/agb/sf2.h"

namespace agblib::sequence_export::gax
{

using agblib::gax::kOctavePitches;
using agblib::gax::kPlaceShift;
using agblib::gax::kSilentPoint;
using agblib::gax::MovesWindow;
using agblib::gax::ReadWaveSettings;
using agblib::gax::StartWindow;
using agblib::gax::StepWindow;
using agblib::gax::Window;
using agblib::sequence_export::agb::PointsSample;
namespace sf2 = seqlib::sf2;

namespace
{

// The most frames that the search for a window's cycle runs.
constexpr uint64_t kMostCycleFrames = uint64_t(1) << 24;

// Returns the points at `places` of the wave of `played`, widened to 16 bits.
std::vector<int16_t> WavePoints(const Rom& rom, const PlayedSample& played, const std::vector<uint32_t>& places)
{
    std::vector<int16_t> data;
    data.reserve(places.size());
    for (const uint32_t place : places)
    {
        const uint8_t point = rom.U8(played.points + place);
        data.push_back(int16_t((played.signed_points ? int(int8_t(point)) : int(point) - kSilentPoint) * 256));
    }

    return data;
}

// Returns the SoundFont sample of `played`, a wave without a moving window: its points to its end, or to the end of
// its loop, and its loop. The points stop at the ROM's end, and a loop past it doesn't loop.
sf2::Sample WaveSample(const Rom& rom, const PlayedSample& played, const char* name)
{
    // The sample leaves out the points after a loop. The mixer reads a few of them only where a wave starts past its
    // loop, and such a note starts inside the loop in the file. The wave's size comes from the ROM, and the bound
    // keeps a false wave from asking for more points than the ROM has.
    const uint32_t in_rom = rom.Contains(played.points) ? rom.End() - played.points : 0;
    const bool loops = played.loop_end > played.loop_start && played.loop_end <= in_rom;
    const uint32_t end = loops ? played.loop_end : std::min(played.size, in_rom);
    std::vector<uint32_t> places;
    for (uint32_t i = 0; i < end; i++)
    {
        places.push_back(i);
    }

    // The way back of a loop that plays both ways, without its end points.
    if (loops && played.ping_pong)
    {
        for (uint32_t i = end - 1; i > played.loop_start + 1; i--)
        {
            places.push_back(i - 1);
        }
    }

    return PointsSample(WavePoints(rom, played, places), name, played.rate, kRootKey, loops, played.loop_start);
}

// Returns the SoundFont sample of `played`, a wave with a moving window: the points that UnrollWindow() gives.
sf2::Sample WindowSample(const Rom& rom, const PlayedSample& played, const char* name)
{
    const NoteWindow& w = played.window;
    const UnrolledWindow unrolled = UnrollWindow(ReadWaveSettings(rom, w.instrument, w.slot, w.layout), w.step,
                                                 w.frame_samples, w.points, w.unsigned_timer);

    return PointsSample(WavePoints(rom, played, unrolled.places), name, played.rate, kRootKey, unrolled.loops,
                        unrolled.loop_start);
}

} // namespace

uint32_t SampleRate(int16_t fine_tune)
{
    return uint32_t(std::lround(kRootRate * std::pow(2.0, double(fine_tune) / kOctavePitches)));
}

UnrolledWindow UnrollWindow(const WaveSettings& settings, uint32_t step, uint32_t frame_samples, uint64_t points,
                            bool unsigned_timer)
{
    UnrolledWindow result;
    if (!MovesWindow(settings) || step == 0 || frame_samples == 0)
    {
        return result;
    }

    // The window of each frame, after the frame's move, up to the frame that the last point falls in or the first frame
    // whose window an earlier frame had. Point n falls in frame k where n is below the frame's end, (k + 1) times
    // frame_samples times step, shifted down by kPlaceShift.
    const uint64_t frame_places = uint64_t(frame_samples) * step;
    const auto frame_of = [&](uint64_t point)
    {
        return (point << kPlaceShift) / frame_places;
    };
    const auto first_point = [&](uint64_t frame)
    {
        return (frame * frame_places + (uint64_t(1) << kPlaceShift) - 1) >> kPlaceShift;
    };
    Window window = StartWindow(settings);
    std::vector<int32_t> places;
    std::map<Window, uint64_t> seen;
    uint64_t cycle_start = 0, cycle = 0;
    const uint64_t last_frame = points != 0 ? frame_of(points - 1) : 0;
    for (uint64_t k = 0; k <= last_frame && k < kMostCycleFrames; k++)
    {
        StepWindow(settings, window, unsigned_timer);
        const auto [it, added] = seen.emplace(window, k);
        if (!added)
        {
            cycle_start = it->second;
            cycle = k - it->second;
            break;
        }

        places.push_back(window.place);
    }

    // A note that outlasts the window's cycle loops over the cycle, from the first point of its first frame up to the
    // first point of the frame after it.
    uint64_t length = points;
    if (cycle != 0 && first_point(cycle_start + cycle) < points)
    {
        length = first_point(cycle_start + cycle);
        result.loops = true;
        result.loop_start = uint32_t(first_point(cycle_start));
    }

    const uint32_t size = uint32_t(settings.window);
    for (uint64_t n = 0; n < length; n++)
    {
        uint64_t k = frame_of(n);
        if (cycle != 0 && k >= cycle_start)
        {
            k = cycle_start + (k - cycle_start) % cycle;
        }

        k = std::min<uint64_t>(k, places.size() - 1);
        result.places.push_back(uint32_t(places[k]) + uint32_t(n % size));
    }

    return result;
}

int InstrumentSet::Program(const PlayedSample& sample, int number)
{
    return instruments_.Program(sample, number);
}

Sf2File InstrumentSet::Build(const Rom& rom) const
{
    const auto make_sample = [&](const PlayedSample& played, const char* name)
    {
        return played.window.step != 0 ? WindowSample(rom, played, name) : WaveSample(rom, played, name);
    };

    return instruments_.Build<Sf2File>(make_sample);
}

} // namespace agblib::sequence_export::gax
