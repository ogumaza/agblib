// SPDX-License-Identifier: MIT

// What the tests of the GBA's conversions share: the check of a conversion in memory against the files that a
// conversion writes, and of a driver's ConvertSongFiles() and InspectSong() against its ConvertSong().

#pragma once

#include "seqlib/testing/check.h"

#include "agblib/agb/rom.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/testing/agb_files.h"

namespace agblib::testing::agb_tests
{

// Checks a song's files in memory, `files`, from a driver's ConvertSongFiles(), against the files that its
// ConvertSong() wrote with the same settings, `written`: the same bytes and report, without paths.
template <typename Files>
void CheckFilesInMemory(const agblib::sequence_export::agb::SongReport& written, const Files& files)
{
    using agblib::testing::agb_files::ReadAll;

    SEQLIB_REQUIRE(written.ok && files.report.ok && !files.report.silent);
    SEQLIB_CHECK(!written.midi_path.empty() && !written.sf2_path.empty());
    SEQLIB_CHECK(files.report.midi_path.empty() && files.report.sf2_path.empty());
    SEQLIB_CHECK(!files.midi.empty() && files.midi == ReadAll(written.midi_path));
    SEQLIB_CHECK(!files.sf2.empty() && files.sf2 == ReadAll(written.sf2_path));
    SEQLIB_CHECK(files.report.warnings == written.warnings && files.report.seconds == written.seconds);
    SEQLIB_CHECK(files.report.loop_start == written.loop_start && files.report.loop_end == written.loop_end);
    SEQLIB_CHECK_EQ(files.report.tracks, written.tracks);
}

// Checks a driver's `convert_files` (its ConvertSongFiles()) and `inspect` (its InspectSong()) against `convert` (its
// ConvertSong()) on song 0 of `rom`, which plays a note, with `settings`: the same files in memory, and the same
// length without paths. With no tracks chosen, song 0 is silent. Song `missing`, which the game doesn't have, returns
// a report that isn't ok.
template <auto convert, auto convert_files, auto inspect, typename Info>
void CheckSongFiles(const agblib::agb::Rom& rom, const Info& info, int missing,
                    const agblib::sequence_export::agb::ConvertSettings& settings)
{
    agblib::sequence_export::agb::ConvertSettings none = settings;
    none.track_mask = 0;

    const auto written = convert(rom, info, 0, settings, nullptr);
    const auto files = convert_files(rom, info, 0, settings);
    const auto inspected = inspect(rom, info, 0, settings);
    const auto silent = convert_files(rom, info, 0, none);
    const auto absent = convert_files(rom, info, missing, settings);

    CheckFilesInMemory(written, files);
    SEQLIB_REQUIRE(inspected.ok);
    SEQLIB_CHECK(inspected.midi_path.empty() && inspected.seconds == written.seconds);
    SEQLIB_CHECK(silent.report.ok && silent.report.silent && silent.midi.empty() && silent.sf2.empty());
    SEQLIB_CHECK(!absent.report.ok && absent.midi.empty() && absent.sf2.empty());
}

} // namespace agblib::testing::agb_tests
