// SPDX-License-Identifier: MIT

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "ntdlib/sequence_export/steps/reverb_times.h"

#include "agblib/gax/echo_line.h"
#include "agblib/sequence_export/agb/echo_times.h"
#include "agblib/sequence_export/gax/convert.h"

namespace agblib::sequence_export::gax
{

namespace
{

using agblib::gax::EchoSettings;
using agblib::gax::FloatEchoLine;
using agblib::sequence_export::agb::kEchoImpulse;

// The CC91 of a tap's level in 16ths: MP2K's scale of 128ths.
constexpr int kSendPerLevel = 8;
constexpr int kMostSend = 127;

// A block of the mixer's samples, for steps::ImpulseResponse. The echo runs a sample at a time. While every tap reads
// inside the buffer, the length of the block only sets where the run ends.
constexpr size_t kEchoFrameSamples = 1024;

struct EchoFrame
{
    std::array<std::array<double, kEchoFrameSamples>, 2> channels = {};
};

} // namespace

int EchoSend(const EchoSettings& settings)
{
    return std::clamp(kSendPerLevel * agblib::gax::TapLevels(settings), 0, kMostSend);
}

std::optional<double> EchoSeconds(const EchoSettings& settings, uint32_t rate)
{
    if (rate == 0 || settings.size == 0)
    {
        return std::nullopt;
    }

    // The driver mixes mono: the left side is the mix, and both sides take the taps of the line, without the impulse
    // itself.
    const auto respond = [&settings, rate](double seconds)
    {
        FloatEchoLine line(settings);
        const auto process = [&line](EchoFrame& frame)
        {
            for (size_t i = 0; i < frame.channels[0].size(); i++)
            {
                bool outside = false;
                const double taps = line.NextTaps(outside);
                line.Store(frame.channels[0][i] + taps);
                frame.channels[0][i] = frame.channels[1][i] = taps;
            }
        };
        return ntdlib::sequence_export::steps::ImpulseResponse<EchoFrame>(seconds, double(rate), kEchoImpulse, process);
    };

    return agblib::sequence_export::agb::EchoTime(respond, double(rate));
}

} // namespace agblib::sequence_export::gax
