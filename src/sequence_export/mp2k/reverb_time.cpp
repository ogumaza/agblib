// SPDX-License-Identifier: MIT

#include <cstddef>
#include <optional>
#include <tuple>
#include <vector>

#include "ntdlib/sequence_export/steps/reverb_times.h"

#include "agblib/mp2k/enhanced_reverb.h"
#include "agblib/sequence_export/agb/echo_times.h"
#include "agblib/sequence_export/mp2k/convert.h"

namespace agblib::sequence_export::mp2k
{

namespace
{

using agblib::agb::kEnhancedFrameSamples;
using agblib::agb::kEnhancedRate;
using agblib::mp2k::DmaPeriod;
using agblib::mp2k::EnhancedReverb;
using agblib::sequence_export::agb::EnhancedFrame;
using agblib::sequence_export::agb::kEchoImpulse;

// What the time depends on: the buffer's frames, the mono mixer, the reverb, and Camelot's echo.
using Key = std::tuple<int, bool, int, bool, int, int, int, int, int>;

} // namespace

std::optional<double> ReverbSeconds(const DriverInfo& info, int reverb)
{
    const int parts = DmaPeriod(info);
    if (parts == 0 || (!info.camelot_mixer && reverb <= 0))
    {
        return std::nullopt;
    }

    // The buffer's part of each frame, with the frame's output: the reverb or the echo of the parts before, then the
    // mixed input.
    const auto respond = [&info, parts, reverb](double seconds)
    {
        EnhancedReverb effect(info, size_t(parts));
        std::vector<float> out(2 * size_t(kEnhancedFrameSamples));
        size_t part = 0;
        const auto process = [&](EnhancedFrame& frame)
        {
            effect.Start(part, reverb, out);
            for (size_t c = 0; c < 2; c++)
            {
                for (size_t i = 0; i < kEnhancedFrameSamples; i++)
                {
                    float& sample = out[c * kEnhancedFrameSamples + i];
                    const double input = frame.channels[c][i];
                    frame.channels[c][i] = sample;
                    sample += float(input);
                }
            }

            effect.End(part, out);
            part = (part + 1) % size_t(parts);
        };

        return ntdlib::sequence_export::steps::ImpulseResponse<EnhancedFrame>(seconds, double(kEnhancedRate),
                                                                              kEchoImpulse, process);
    };

    static ntdlib::sequence_export::steps::EffectTimes<Key> times;
    const Key key = {parts,
                     info.mono,
                     info.camelot_mixer ? 0 : reverb,
                     info.camelot_mixer,
                     info.camelot_echo,
                     info.camelot_cross_echo,
                     info.camelot_tap,
                     info.samples_per_frame,
                     info.camelot_output_points};

    return times.Time(key, respond, double(kEnhancedRate));
}

} // namespace agblib::sequence_export::mp2k
