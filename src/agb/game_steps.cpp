// SPDX-License-Identifier: MIT

#include "agblib/agb/game_steps.h"

#include <span>

#include "agblib/agb/system.h"

namespace agblib::agb
{

void RunSteps(System& system, std::span<const GameStep> steps, bool first_music)
{
    for (const GameStep& step : steps)
    {
        if (step.later_start && first_music)
        {
            continue;
        }

        if (step.size == 0)
        {
            system.Call(step.address, step.values);
        }
        else
        {
            system.Store(step.address, step.size, step.values.at(0));
        }
    }
}

} // namespace agblib::agb
