// SPDX-License-Identifier: MIT

#include "agblib/konami/echo_line.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "agblib/agb/gba.h"

namespace agblib::konami
{

uint32_t BlockCycles(const DriverInfo& info)
{
    const double rate = info.mix_rate > 0 ? info.mix_rate : 21024.0;

    return kBlockPoints * uint32_t(std::lround(double(agb::kSecondCycles) / rate));
}

std::size_t EnhancedEchoDelay(uint32_t delay_blocks, uint32_t block_cycles)
{
    const uint32_t blocks = delay_blocks ? delay_blocks : 256;

    return std::size_t((uint64_t(blocks) * block_cycles * agb::kEnhancedFrameSamples + agb::kFrameCycles / 2) /
                       agb::kFrameCycles);
}

EnhancedEchoLine::EnhancedEchoLine(uint32_t block_cycles)
    : length_(std::size_t(uint64_t(256) * block_cycles * agb::kEnhancedFrameSamples / agb::kFrameCycles) +
              agb::kEnhancedFrameSamples + 1),
      line_(2 * length_, 0.0f)
{
}

void EnhancedEchoLine::Mix(std::size_t delay, uint8_t feedback, std::span<const float> in, std::span<float> out,
                           bool heard)
{
    const std::size_t samples = agb::kEnhancedFrameSamples;
    const float gain = float(feedback) / 256.0f;
    float* out_a = out.data();
    float* out_b = out_a + samples;
    const float* in_a = in.data();
    const float* in_b = in_a + samples;
    const auto keep = [](float value)
    {
        return std::fabs(value) < 1.0f / 65536.0f ? 0.0f : value;
    };

    std::size_t write = position_;
    for (std::size_t i = 0; i < samples; i++)
    {
        const std::size_t read = (write + length_ - delay) % length_;
        const float a = line_[read] * gain + in_a[i];
        const float b = line_[length_ + read] * gain + in_b[i];
        if (heard)
        {
            line_[write] = keep(a);
            line_[length_ + write] = keep(b);
        }

        out_a[i] += a;
        out_b[i] += b;
        write = (write + 1) % length_;
    }

    position_ = write;
}

void EnhancedEchoLine::Clear()
{
    std::fill(line_.begin(), line_.end(), 0.0f);
}

} // namespace agblib::konami
