// SPDX-License-Identifier: MIT

// The known bugs of Engine Software's driver (xsflib/known_bugs.h).

#pragma once

#include "xsflib/known_bugs.h"

namespace agblib::engine_software
{

// The first music after power-on starts with a frame at full scale. The game's allocator gives every clip table the
// same address. The first play after the set-up stores the centre of a table for more channels than the init's, then
// builds the table over the old one from the top down. A mix before the build reaches the centre reads the old table's
// entry there: 127 in B33E (SongStart::frame_in_start). Every later start finds a table of its size, whose centre entry
// is 0. The fix plays that frame as a later start does: silent, with the song's timing kept.
inline constexpr xsflib::KnownBug kPowerOnClick{
    .id = "engine-software-power-on-click",
    .console = "GBA",
    .driver = "Engine Software",
    .description =
        "The first music after power-on starts with a click, a frame at full scale that the fix plays silent "
        "as every later start does.",
};

} // namespace agblib::engine_software
