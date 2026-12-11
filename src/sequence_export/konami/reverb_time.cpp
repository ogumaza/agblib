// SPDX-License-Identifier: MIT

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <vector>

#include "ntdlib/sequence_export/steps/reverb_times.h"

#include "agblib/konami/echo_line.h"
#include "agblib/sequence_export/agb/echo_times.h"
#include "agblib/sequence_export/konami/convert.h"

namespace agblib::sequence_export::konami
{

namespace
{

using agblib::agb::kEnhancedFrameSamples;
using agblib::agb::kEnhancedRate;
using agblib::konami::BlockCycles;
using agblib::konami::EnhancedEchoDelay;
using agblib::konami::EnhancedEchoLine;
using agblib::sequence_export::agb::EnhancedFrame;
using agblib::sequence_export::agb::kEchoImpulse;

// What the time depends on: the feedback, the delay in blocks, and the cycles of a block.
using Key = std::tuple<uint8_t, uint8_t, uint32_t>;

} // namespace

std::optional<double> EchoSeconds(const DriverInfo& info, uint8_t feedback, uint8_t delay_blocks)
{
    if (feedback == 0)
    {
        return std::nullopt;
    }

    // The bus's input passes through it. Its echo is the line's samples from the delay before, times the feedback.
    const uint32_t block_cycles = BlockCycles(info);
    const auto respond = [feedback, delay_blocks, block_cycles](double seconds)
    {
        EnhancedEchoLine line(block_cycles);
        const size_t delay = EnhancedEchoDelay(delay_blocks, block_cycles);
        std::vector<float> in(2 * size_t(kEnhancedFrameSamples));
        std::vector<float> out(in.size());
        const auto process = [&](EnhancedFrame& frame)
        {
            for (size_t c = 0; c < 2; c++)
            {
                for (size_t i = 0; i < kEnhancedFrameSamples; i++)
                {
                    in[c * kEnhancedFrameSamples + i] = float(frame.channels[c][i]);
                }
            }

            std::fill(out.begin(), out.end(), 0.0f);
            line.Mix(delay, feedback, in, out, true);
            for (size_t c = 0; c < 2; c++)
            {
                for (size_t i = 0; i < kEnhancedFrameSamples; i++)
                {
                    const size_t at = c * kEnhancedFrameSamples + i;
                    frame.channels[c][i] = double(out[at]) - double(in[at]);
                }
            }
        };

        return ntdlib::sequence_export::steps::ImpulseResponse<EnhancedFrame>(seconds, double(kEnhancedRate),
                                                                              kEchoImpulse, process);
    };

    static ntdlib::sequence_export::steps::EffectTimes<Key> times;

    return times.Time(Key{feedback, delay_blocks, block_cycles}, respond, double(kEnhancedRate));
}

} // namespace agblib::sequence_export::konami
