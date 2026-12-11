// SPDX-License-Identifier: MIT

// The reverb of MP2K's enhanced mixing mode, or the echo of Camelot's mixer, in floating point: the console's buffer of
// parts, with a part for each frame that it contains. Sequencer's enhanced mode runs it (Sequencer::StartEnhancedMixing
// gives its rules). A conversion runs it on an impulse for the reverb time.

#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "agblib/mp2k/driver.h"

namespace agblib::mp2k
{

class EnhancedReverb
{
public:
    EnhancedReverb() = default;

    // The reverb or the echo of a driver of `info`, whose buffer contains `parts` frames.
    EnhancedReverb(const DriverInfo& info, std::size_t parts);

    // Starts the output `out` of a frame in part `part` of the buffer: agb::kEnhancedFrameSamples samples of the right
    // side, then as many of the left side. The SDK's reverb `reverb` (0 to 127) adds up both sides of the part and the
    // next, from the last pass over the buffer. Camelot's echo gives what End() worked out for the frame.
    void Start(std::size_t part, int reverb, std::span<float> out) const;

    // Ends the frame of Start(): keeps its output `out` in part `part`, in the same layout. With Camelot's mixer, works
    // out the echo of the next frame first. The mono mixer keeps its right side on both sides.
    void End(std::size_t part, std::span<const float> out);

private:
    std::size_t parts_ = 0;
    bool mono_ = false;
    bool camelot_ = false;
    int camelot_echo_ = 0;
    int camelot_cross_echo_ = 0;
    int camelot_tap_ = 0;
    int samples_per_frame_ = 0;
    int camelot_output_points_ = 0;
    std::vector<float> history_; // the buffer's parts: the right side's, then the left side's
    std::vector<float> echo_;    // Camelot's echo for the next frame: the right side, then the left
};

} // namespace agblib::mp2k
