// SPDX-License-Identifier: MIT

// What the GBA's entry points of a Krawall conversion give ntdlib's conversion: the factory of the GBA's model of the
// player, and the settings of a piece.

#pragma once

#include <memory>

#include "ntdlib/krawall/module.h"
#include "ntdlib/sequence_export/krawall/convert.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"
#include "agblib/krawall/player.h"
#include "agblib/sequence_export/agb/midi.h"
#include "agblib/sequence_export/agb/psg.h"
#include "agblib/sequence_export/agb/settings.h"

namespace agblib::sequence_export::krawall
{

// Returns the factory of the GBA's model of the player, on `rom` and `info`. Both have to outlive the factory.
inline ntdlib::sequence_export::krawall::MakePlayer GbaPlayer(const agblib::agb::Rom& rom,
                                                              const agblib::krawall::DriverInfo& info)
{
    return [&rom, &info](const ntdlib::krawall::ModuleSong& piece)
    {
        return std::make_unique<agblib::krawall::Player>(rom, info, piece);
    };
}

// Returns the settings of a piece's conversion that `settings` gives.
inline ntdlib::sequence_export::krawall::ConvertOptions OptionsOf(const agb::ConvertSettings& settings)
{
    ntdlib::sequence_export::krawall::ConvertOptions options;
    options.loops = settings.loops;
    options.track_mask = settings.track_mask;
    options.levels = agb::LevelLawOf(settings, agb::kFifoLevel);
    return options;
}

} // namespace agblib::sequence_export::krawall
