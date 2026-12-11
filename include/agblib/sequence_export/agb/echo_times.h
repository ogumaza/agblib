// SPDX-License-Identifier: MIT

// The reverb time of a GBA driver's echo in a MIDI file. CC91 sends to the echo, and General MIDI 2's Reverb Time
// gives the decay of the echo's repeats (ntdlib's steps::ChooseReverbTimes). The time is that of the echo's arithmetic
// in floating point: the driver's enhanced mode. The console rounds the echo to its 8-bit points on every pass, and
// its tail ends where the points reach 0.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "ntdlib/sequence_export/steps/reverb_times.h"
#include "seqlib/midi/performance.h"

#include "agblib/agb/gba.h"
#include "agblib/sequence_export/agb/settings.h"

namespace agblib::sequence_export::agb
{

using ReverbTime = seqlib::midi::Performance::ReverbTime;

// A frame of an enhanced mode's output, the right side first, for ntdlib's steps::ImpulseResponse.
struct EnhancedFrame
{
    std::array<std::array<double, agblib::agb::kEnhancedFrameSamples>, 2> channels = {};
};

// The impulse that a driver's echo takes for its time: a centred point at the full scale of the console's 8-bit points.
inline constexpr int32_t kEchoImpulse = 127;

// Returns the reverb time of an echo, measured at `rate`, by default the enhanced mode's (steps::MeasureEffect).
// `respond(seconds)` runs the echo's float form on kEchoImpulse for that long, as steps::ImpulseResponse does.
template <typename Respond>
std::optional<double> EchoTime(const Respond& respond, double rate = agblib::agb::kEnhancedRate)
{
    return ntdlib::sequence_export::steps::MeasureEffect(respond, rate);
}

// Returns the reverb times that a song's MIDI file gets for the driver's echo `name`, whose times are `times`, in order
// of tick. `sends` contains the sends of the song's notes to the echo. The file's last event is at `last_event_tick`.
// Adds the approximations to `report`: each that ChooseReverbTimes() gives, and, where `rounds_to_bytes` says that the
// driver rounds the echo to 8-bit points on every pass, the console's cut of the tail.
std::vector<ReverbTime> EchoTimes(const std::string& name, const ntdlib::sequence_export::steps::ReverbSends& sends,
                                  std::vector<ReverbTime> times, uint32_t last_event_tick, SongReport& report,
                                  bool rounds_to_bytes = true);

} // namespace agblib::sequence_export::agb
