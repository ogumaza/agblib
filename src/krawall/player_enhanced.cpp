// SPDX-License-Identifier: MIT

// The enhanced mix of the GBA's Krawall: each mixer channel's points interpolated in floating point at
// agb::kEnhancedRate.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "agblib/agb/gba.h"
#include "agblib/krawall/player.h"

namespace agblib::krawall
{

void Player::MixEnhanced(bool on)
{
    mix_enhanced_ = on;
    enhanced_[0].clear();
    enhanced_[1].clear();
}

void Player::BeginMix(uint32_t amount)
{
    if (mix_enhanced_)
    {
        // The enhanced samples whose times fall in the amount.
        const auto rate = uint64_t(agb::kEnhancedRate);
        const auto mix_rate = uint64_t(info_.mix_rate);
        enhanced_first_ = (elapsed_ * rate + mix_rate - 1) / mix_rate;
        const uint64_t end = ((elapsed_ + amount) * rate + mix_rate - 1) / mix_rate;
        enhanced_at_ = enhanced_[0].size();
        enhanced_[0].resize(enhanced_at_ + size_t(end - enhanced_first_), 0.0f);
        enhanced_[1].resize(enhanced_at_ + size_t(end - enhanced_first_), 0.0f);
    }
}

double Player::EnhancedPoint(const MixChannel& m, int64_t at) const
{
    // A forward loop goes on from its start after its last point, and a loop back and forth turns at each end. The loop
    // turns at its start only while it plays backwards. Before that, the points before the loop are the attack. A
    // sample without a loop is silent past its end.
    const int64_t end = m.end;
    const int64_t length = m.loop_length;
    if (m.loop == 1 && length > 0 && at >= end)
    {
        at = end - length + (at - end) % length;
    }
    else if (m.loop == 2 && length > 0 && at >= end)
    {
        at = std::max(end - 1 - (at - end), end - length);
    }
    else if (m.loop == 2 && length > 0 && m.inc < 0 && at < end - length)
    {
        at = std::min(2 * (end - length) - 1 - at, end - 1);
    }
    else if (at >= end || at < 0)
    {
        return 128.0;
    }

    return double(image_.U8(uint32_t(at)));
}

void Player::MixedPoints(const MixChannel& m, uint32_t at, uint32_t samples)
{
    if (!mix_enhanced_)
    {
        return;
    }

    // Each enhanced sample takes the channel's place at its time: between two points of its sample, or on the ramp.
    const auto rate = uint64_t(agb::kEnhancedRate);
    const auto mix_rate = uint64_t(info_.mix_rate);
    const uint64_t start = elapsed_ + at;
    const uint64_t first = (start * rate + mix_rate - 1) / mix_rate;
    const uint64_t end = ((start + samples) * rate + mix_rate - 1) / mix_rate;
    const bool old = info_.build < Build::kV1_4;
    const double level = old ? double(info_.master_volume) : double(info_.master_volume & 0xFF);
    const double scale = level / (1024.0 * double(1u << shift_));
    const bool left = m.mix != 3;
    const bool right = m.mix != 1;
    const double left_volume = double(m.left) * scale;
    const double right_volume = double(m.mix == 4 ? m.left : m.right) * scale;
    const uint32_t ramp = m.mix == 7 ? std::min<uint32_t>(m.sfx, samples) : 0;

    for (uint64_t e = first; e < end; e++)
    {
        const double offset = double(e * mix_rate - start * rate) / double(rate);
        double value = 128.0;
        if (m.mix == 7)
        {
            if (offset >= double(ramp))
            {
                continue;
            }

            value = (double(int16_t(m.loop_from)) + double(int16_t(m.loop_from >> 16)) * offset) / 16.0;
        }
        else
        {
            const double x = (double(m.frac) + offset * double(m.inc)) / 65536.0;
            const double whole = std::floor(x);
            const int64_t at_point = int64_t(m.pos) + int64_t(whole);
            const double a = EnhancedPoint(m, at_point);
            value = a + (EnhancedPoint(m, at_point + 1) - a) * (x - whole);
        }

        const size_t i = enhanced_at_ + size_t(e - enhanced_first_);
        if (left)
        {
            enhanced_[0][i] += float((value - 128.0) * left_volume);
        }

        if (right)
        {
            enhanced_[1][i] += float((value - 128.0) * right_volume);
        }
    }
}

} // namespace agblib::krawall
