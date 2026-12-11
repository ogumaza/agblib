// SPDX-License-Identifier: MIT

#include "agblib/sequence_export/agb/echo_times.h"

#include <utility>

namespace agblib::sequence_export::agb
{

namespace steps = ntdlib::sequence_export::steps;

std::vector<ReverbTime> EchoTimes(const std::string& name, const steps::ReverbSends& sends,
                                  std::vector<ReverbTime> times, uint32_t last_event_tick, SongReport& report,
                                  bool rounds_to_bytes)
{
    const steps::ReverbEffect effect = {
        .name = name, .kind = steps::ReverbKind::kEcho, .sends = sends, .times = std::move(times)};
    const steps::ReverbTimes chosen = steps::ChooseReverbTimes(std::span(&effect, 1), last_event_tick);
    for (const auto& [what, notes] : chosen.approximations)
    {
        report.approximations[what] += notes;
    }

    // The console's tail ends sooner: it rounds the echo to its 8-bit points on every pass.
    if (rounds_to_bytes && !chosen.times.empty())
    {
        const std::string cut = "reverb time of " + name + " without the console's 8-bit rounding, which ends its tail";
        report.approximations[cut] += sends.notes;
    }

    return chosen.times;
}

} // namespace agblib::sequence_export::agb
