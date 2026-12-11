// SPDX-License-Identifier: MIT

// The echo of a song of the GAX Sound Engine. The sums of the mix of a song's first channels go into a buffer, and each
// sum takes the sums of up to kEchoTaps taps back in the buffer at their levels. EchoLine runs it as the driver does,
// on the mixer's 16-bit sums. FloatEchoLine runs the same recursion in floating point, without the rounding of the
// taps: the form whose decay gives the echo's reverb time.

#pragma once

#include <array>
#include <cstdint>
#include <type_traits>
#include <vector>

#include "agblib/gax/driver.h"

namespace agblib::gax
{

// The level of an echo's tap is in 16ths: the driver shifts the product right by this.
constexpr int kEchoLevelShift = 4;

// The settings of a song's echo, in samples of the mixer.
struct EchoSettings
{
    uint32_t channels = 0; // the channels that play into the echo, from the first
    uint32_t size = 0;     // the buffer's length

    // Each tap's distance back from the sample that the next sum writes, and its level in 16ths. The second tap plays
    // only with a delay, and the third only with a delay of the second and its own, at the level 1 whatever its field.
    std::array<uint32_t, kEchoTaps> delays = {};
    std::array<int32_t, kEchoTaps> levels = {};
};

// Returns the sum of the levels of the taps that an echo plays, in 16ths.
int32_t TapLevels(const EchoSettings& settings);

// An echo's buffer and taps. `Point` is the type of the buffer's sums: uint16_t for the driver's halfwords, which the
// taps read as signed, or double for the float form.
template <typename Point>
class BasicEchoLine
{
public:
    // The sum of the taps: an int32_t for the driver's halfwords, else a Point.
    using Value = std::conditional_t<std::is_floating_point_v<Point>, Point, int32_t>;

    // Starts with a buffer of `settings.size` zeros.
    explicit BasicEchoLine(const EchoSettings& settings = {}) : settings_(settings), buffer_(settings.size)
    {
    }

    // Moves the place to the next sample's, back to 0 at the buffer's end, and returns the sum of the taps. A tap that
    // reaches further back than the buffer gives 0 and sets `outside`.
    Value NextTaps(bool& outside)
    {
        if (place_ == buffer_.size())
        {
            place_ = 0;
        }

        Value taps = Scale(Tap(settings_.delays[0], outside), settings_.levels[0]);
        if (settings_.delays[1] != 0)
        {
            taps += Scale(Tap(settings_.delays[1], outside), settings_.levels[1]);
            if (settings_.delays[2] != 0)
            {
                taps += Scale(Tap(settings_.delays[2], outside), 1);
            }
        }

        return taps;
    }

    // Stores the sample's sum at the place, and moves the place on.
    void Store(Point sum)
    {
        buffer_[place_] = sum;
        ++place_;
    }

private:
    Value Tap(uint32_t delay, bool& outside) const
    {
        const auto size = int64_t(buffer_.size());
        int64_t at = int64_t(place_) + size - int64_t(delay);
        if (at >= size)
        {
            at -= size;
        }

        if (at < 0)
        {
            outside = true;
            return 0;
        }

        if constexpr (std::is_floating_point_v<Point>)
        {
            return buffer_[size_t(at)];
        }
        else
        {
            return int32_t(int16_t(buffer_[size_t(at)]));
        }
    }

    static Value Scale(Value point, int32_t level)
    {
        if constexpr (std::is_floating_point_v<Point>)
        {
            return point * level / (1 << kEchoLevelShift);
        }
        else
        {
            return (point * level) >> kEchoLevelShift;
        }
    }

    EchoSettings settings_;
    std::vector<Point> buffer_;
    size_t place_ = 0;
};

// The echo as the driver runs it, on the mixer's 16-bit sums.
using EchoLine = BasicEchoLine<uint16_t>;

// The echo's recursion in floating point.
using FloatEchoLine = BasicEchoLine<double>;

} // namespace agblib::gax
