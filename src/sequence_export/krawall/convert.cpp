// SPDX-License-Identifier: MIT

#include "agblib/sequence_export/krawall/convert.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

#include "ntdlib/krawall/module.h"
#include "ntdlib/sequence_export/krawall/convert.h"

#include "agblib/sequence_export/agb/module_conversion.h"
#include "agblib/sequence_export/krawall/soundfont.h"
#include "gba_model.h"

namespace agblib::sequence_export::krawall
{
namespace
{

using ntdlib::krawall::ModuleSong;
using ntdlib::sequence_export::krawall::ConvertedPiece;
using ntdlib::sequence_export::krawall::ConvertPiece;
using ntdlib::sequence_export::krawall::PieceText;

// Converts a module, writing its files if `write` is set. With `files`, the files' bytes go there instead of to files,
// and the report names no paths.
SongReport Run(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings, InstrumentSet* shared,
               bool write, SongFiles* files = nullptr)
{
    SongReport report;
    if (song < 0 || size_t(song) >= info.songs.size())
    {
        report.warnings.push_back("there's no module " + std::to_string(song));
        return report;
    }

    // The files' names and titles, and the MIDI file's description. The description names the module by its place in
    // the list.
    const ModuleSong& entry = info.songs[size_t(song)];
    const uint32_t module = entry.module;
    const std::string number = agb::SongNumber(song, int(info.songs.size()));
    PieceText text;
    text.title = rom.Title() + " #" + number;
    const int place = int(std::find(info.modules.begin(), info.modules.end(), module) - info.modules.begin());
    char about[192];
    if (entry.song < 0)
    {
        std::snprintf(about, sizeof about, "%s (%s) module %d at 0x%08X, converted by %s", rom.Title().c_str(),
                      rom.GameCode().c_str(), place, unsigned(module), settings.program.c_str());
    }
    else
    {
        std::snprintf(about, sizeof about, "%s (%s) song %d of module %d at 0x%08X, converted by %s",
                      rom.Title().c_str(), rom.GameCode().c_str(), entry.song, place, unsigned(module),
                      settings.program.c_str());
    }

    text.description = about;

    InstrumentSet own;
    InstrumentSet& instruments = shared ? *shared : own;
    ConvertedPiece piece = ConvertPiece(GbaPlayer(rom, info), rom.View(), info, entry, OptionsOf(settings), instruments,
                                        write ? &text : nullptr);
    report.warnings = std::move(piece.warnings);
    if (!piece.played)
    {
        return report;
    }

    report.silent = piece.silent;
    report.seconds = piece.seconds;
    report.loop_start = piece.loop_start;
    report.loop_end = piece.loop_end;
    report.tracks = piece.tracks;
    report.bpm = piece.bpm;
    report.track_levels = std::move(piece.track_levels);
    if (report.silent || !write)
    {
        report.ok = true;
        return report;
    }

    // The module's SoundFont, unless the instruments go in a shared one.
    Sf2File soundfont;
    if (!shared)
    {
        soundfont = SoundFontOf(own, rom, info);
        soundfont.program = settings.program;
        soundfont.SetTitle(text.title);
    }

    report.ok =
        agb::WriteModuleFiles(agb::SongStem(settings, number), std::move(piece.midi), shared ? nullptr : &soundfont,
                              report, files ? &files->midi : nullptr, files ? &files->sf2 : nullptr);

    return report;
}

} // namespace

SongReport InspectSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings)
{
    return Run(rom, info, song, settings, nullptr, false);
}

SongReport ConvertSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings,
                       InstrumentSet* shared)
{
    return Run(rom, info, song, settings, shared, true);
}

SongFiles ConvertSongFiles(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings)
{
    SongFiles files;
    files.report = Run(rom, info, song, settings, nullptr, true, &files);
    return files;
}

} // namespace agblib::sequence_export::krawall
