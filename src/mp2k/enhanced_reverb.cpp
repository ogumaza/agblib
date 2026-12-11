// SPDX-License-Identifier: MIT

#include "agblib/mp2k/enhanced_reverb.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "agblib/agb/gba.h"

namespace agblib::mp2k
{

EnhancedReverb::EnhancedReverb(const DriverInfo& info, std::size_t parts)
    : parts_(parts),
      mono_(info.mono),
      camelot_(info.camelot_mixer),
      camelot_echo_(info.camelot_echo),
      camelot_cross_echo_(info.camelot_cross_echo),
      camelot_tap_(info.camelot_tap),
      samples_per_frame_(info.samples_per_frame),
      camelot_output_points_(info.camelot_output_points),
      history_(2 * parts * agb::kEnhancedFrameSamples, 0.0f),
      echo_(2 * std::size_t(agb::kEnhancedFrameSamples), 0.0f)
{
}

void EnhancedReverb::Start(std::size_t part, int reverb, std::span<float> out) const
{
    const std::size_t samples = agb::kEnhancedFrameSamples;
    float* right = out.data();
    float* left = right + samples;

    // Camelot's sums start with the echo that the last frame worked out.
    if (camelot_)
    {
        std::copy(echo_.begin(), echo_.end(), out.begin());
        return;
    }

    if (!reverb)
    {
        std::fill(out.begin(), out.end(), 0.0f);
        return;
    }

    // The reverb reads the parts that the console's reverb reads: the frame's part and the next, from the last pass.
    const std::size_t next = (part + 1) % parts_;
    const float* history_right = history_.data();
    const float* history_left = history_right + parts_ * samples;
    const float* here_right = history_right + part * samples;
    const float* here_left = history_left + part * samples;
    const float* next_right = history_right + next * samples;
    const float* next_left = history_left + next * samples;
    if (mono_)
    {
        const float scale = float(reverb) / 256.0f;
        for (std::size_t i = 0; i < samples; i++)
        {
            right[i] = (here_right[i] + next_right[i]) * scale;
            left[i] = right[i];
        }

        return;
    }

    const float scale = float(reverb) / 512.0f;
    for (std::size_t i = 0; i < samples; i++)
    {
        right[i] = ((here_right[i] + here_left[i]) + (next_right[i] + next_left[i])) * scale;
        left[i] = right[i];
    }
}

void EnhancedReverb::End(std::size_t part, std::span<const float> out)
{
    const std::size_t samples = agb::kEnhancedFrameSamples;
    const float* right = out.data();
    const float* left = right + samples;
    float* history_right = history_.data();
    float* history_left = history_right + parts_ * samples;
    const auto keep = [](float value)
    {
        return std::fabs(value) < 1.0f / 65536.0f ? 0.0f : value;
    };

    // Camelot's echo for the next frame: from the part of the buffer's frames before this one, before this frame takes
    // its place, from this frame's right side, and for the left side from the right side camelot_tap points before.
    if (camelot_)
    {
        const std::size_t tap = samples * std::size_t(camelot_tap_) / std::size_t(samples_per_frame_);
        const float level = float(camelot_echo_);
        const float cross = float(camelot_cross_echo_);
        const float share = camelot_output_points_ == 1 ? 1.0f / 4.0f : 1.0f / 4.0f + 1.0f / 512.0f;
        const float* last_right = history_right + (part + parts_ - 1) % parts_ * samples;
        float* echo_right = echo_.data();
        float* echo_left = echo_right + samples;
        for (std::size_t i = 0; i < samples; i++)
        {
            const float old_right = history_right[part * samples + i];
            const float old_left = history_left[part * samples + i];
            const float delayed = i >= tap ? right[i - tap] : last_right[samples - tap + i];
            echo_right[i] = keep((level * old_right + cross * old_left) / 128.0f + right[i] * share);
            echo_left[i] = keep((level * old_left + cross * old_right) / 128.0f + delayed * (1.0f / 4.0f));
        }
    }

    for (std::size_t i = 0; i < samples; i++)
    {
        history_right[part * samples + i] = keep(right[i]);
        history_left[part * samples + i] = keep(mono_ ? right[i] : left[i]);
    }
}

} // namespace agblib::mp2k
