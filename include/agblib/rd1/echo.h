// SPDX-License-Identifier: MIT

// The echo of R&D1's mixer in ArchivePlayer's enhanced mode, run on an impulse for the reverb time.

#pragma once

#include <cstdint>
#include <vector>

#include "agblib/rd1/game_driver.h"

namespace agblib::rd1
{

// Returns the echo's output on each FIFO, FIFO A first, for `seconds` and a frame more, at agb::kEnhancedRate: the
// mixer's echo with the settings `settings`, at the console's rate of a sample each `period` cycles. The first frame
// runs empty. The second frame's first sample gets `impulse` on both FIFOs. The output doesn't contain the impulse.
std::vector<std::vector<double>> EchoResponse(const MixSettings& settings, uint32_t period, double seconds,
                                              float impulse);

} // namespace agblib::rd1
