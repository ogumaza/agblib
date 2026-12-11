// SPDX-License-Identifier: MIT

// An echo bus's delay line in the enhanced mixing mode of Konami's output stage (Output::StartEnhancedMixing gives its
// rules). A conversion runs it on an impulse for the reverb time.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "agblib/konami/driver.h"

namespace agblib::konami
{

// The mixer's points in a block.
inline constexpr uint32_t kBlockPoints = 16;

// Returns the cycles of a block of the mixer's points: 16 of the mixer's points at its rate, or at 21024 Hz where
// `info` gives no rate.
uint32_t BlockCycles(const DriverInfo& info);

// Returns the delay in the enhanced mode's samples of `delay_blocks` blocks of `block_cycles` cycles. A delay of no
// blocks reads the line's oldest block: the line's 256 blocks.
std::size_t EnhancedEchoDelay(uint32_t delay_blocks, uint32_t block_cycles);

class EnhancedEchoLine
{
public:
    EnhancedEchoLine() = default;

    // A line for blocks of `block_cycles` cycles. It contains the console's 256 blocks, and a frame's samples more.
    explicit EnhancedEchoLine(uint32_t block_cycles);

    // Runs a frame of the bus: agb::kEnhancedFrameSamples samples of FIFO A, then as many of FIFO B. Each sample of the
    // bus is its input `in` plus the line's sample `delay` samples before it times `feedback` over 256. Adds the bus to
    // `out`. The line keeps the bus's samples where `heard`, or else stays silent. A value below 2^-16 becomes 0.
    void Mix(std::size_t delay, uint8_t feedback, std::span<const float> in, std::span<float> out, bool heard);

    // Silences the line.
    void Clear();

private:
    std::size_t length_ = 0;   // the samples of each FIFO in the line
    std::size_t position_ = 0; // the next sample to write
    std::vector<float> line_;  // FIFO A's samples, then FIFO B's
};

} // namespace agblib::konami
