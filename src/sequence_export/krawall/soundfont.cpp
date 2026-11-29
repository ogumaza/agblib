// SPDX-License-Identifier: MIT

#include "agblib/sequence_export/krawall/soundfont.h"

#include "ntdlib/sequence_export/krawall/soundfont.h"
#include "seqlib/sf2/soundfont.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"
#include "agblib/sequence_export/agb/sf2.h"

namespace agblib::sequence_export::krawall
{

Sf2File SoundFontOf(const InstrumentSet& set, const Rom& rom, const DriverInfo& info)
{
    Sf2File f;
    static_cast<seqlib::sf2::SoundFont&>(f) = set.Build(rom.View(), info);
    return f;
}

} // namespace agblib::sequence_export::krawall
