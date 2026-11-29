// SPDX-License-Identifier: MIT

#include "agblib/sequence_export/krawall/performance.h"

#include <string>

#include "ntdlib/krawall/commands.h"
#include "ntdlib/sequence_export/krawall/performance.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"
#include "agblib/sequence_export/agb/settings.h"
#include "gba_model.h"

namespace agblib::sequence_export::krawall
{

Performance PerformSong(const agblib::agb::Rom& rom, const agblib::krawall::DriverInfo& info, int song,
                        const agb::ConvertSettings& settings)
{
    if (song < 0 || size_t(song) >= info.songs.size())
    {
        Performance perf;
        perf.warnings.push_back("there's no module " + std::to_string(song));
        return perf;
    }

    return ntdlib::sequence_export::krawall::PerformPiece(
        GbaPlayer(rom, info), rom.View(), info, info.songs[size_t(song)], ntdlib::krawall::SequenceOfSong(info, song),
        OptionsOf(settings));
}

} // namespace agblib::sequence_export::krawall
