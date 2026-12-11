// SPDX-License-Identifier: MIT

#include "agblib/gax/echo_line.h"

#include <cstdint>

namespace agblib::gax
{

int32_t TapLevels(const EchoSettings& settings)
{
    int32_t levels = settings.levels[0];
    if (settings.delays[1] != 0)
    {
        levels += settings.levels[1];
        if (settings.delays[2] != 0)
        {
            levels += 1;
        }
    }

    return levels;
}

} // namespace agblib::gax
