// SPDX-License-Identifier: MIT

// A song's conversion: the model's playback -> MIDI file + SoundFont instruments.
//
// The conversion plays the model with the settings that the game passes for the song (DriverInfo::SettingsOf()) and
// reads its channels after each frame. A step of a pattern is a row: it lasts 120 MIDI ticks, and the tempo gives it
// its length. A note starts where a channel starts a wave, at a step's note or a row of the instrument's performance
// list, and ends where the channel stops or starts another. Its key is the one nearest the channel's pitch, and a bend
// covers the rest. The level of the channel sets the note's expression on both sides: the level contains the envelope,
// the volumes of the performance list, the step, the channel and the music, and the song's volume. The driver mixes
// mono. Every note therefore plays at the centre.
//
// What MIDI and SoundFont files can't express: the mixer takes each point without interpolation, keeps 8 bits of the
// sum of the channels, and clips it. The envelopes take a step each frame, and the expression follows them in steps. A
// song whose volume and music volume play a voice above a sample's full scale converts with every level lower by one
// constant, so that the loudest voice plays at full scale. A wave whose window moves converts to a sample for each
// pitch that starts a note: the points that the mixer reads while the window moves at that pitch. A slide, a vibrato or
// a bend during the note changes how fast the window moves in the file, where the game moves it by frames. The report's
// approximations list the three.
//
// An echo that a song puts on its first channels is a feedback line of up to three taps. Those channels send CC91, at
// 8 times the sum of the levels of the taps in 16ths, held to 127: MP2K's scale of the reverb. A file with such a note
// starts with General MIDI 2's Reverb Type and Reverb Time (sequence_export::agb::EchoTimes()), the time of the echo's
// float form on an impulse (EchoSeconds()). The approximations name the echo as a reverb.

#pragma once

#include <cstdint>
#include <optional>

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/echo_line.h"
#include "agblib/sequence_export/agb/module_conversion.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/gax/soundfont.h"

namespace agblib::sequence_export::gax
{

using agblib::agb::Rom;
using agblib::gax::DriverInfo;
using agblib::sequence_export::agb::ConvertSettings;
using agblib::sequence_export::agb::SongReport;

// Works out a song's length, loop and channels the way ConvertSong() does, without writing anything.
// ConvertSettings::frame_timing has no effect: each frame falls on the MIDI tick nearest its place in its step. A
// song's number is its place in `info.songs`. The report gives the song's name and author.
SongReport InspectSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings);

// Converts one song. If `shared` is supplied, the song's instruments are added to it for a shared SoundFont; otherwise
// a SoundFont is written next to the MIDI file. The report isn't ok for a build that gax::ModelsPlayer() turns down.
SongReport ConvertSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings,
                       InstrumentSet* shared);

// A song's files in memory, and the report of their conversion.
using SongFiles = agblib::sequence_export::agb::ModuleSongFiles;

// Converts one song as ConvertSong() does with a SoundFont for the song alone, and returns the files' bytes in place of
// writing them. The report names no paths, and `settings.out_dir` and `settings.base_name` don't matter. The files are
// whole only when the report is ok and not silent.
SongFiles ConvertSongFiles(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings);

// Returns the level of the mixer at which the conversion plays a wave at a sample's full scale: the level at which the
// mixer plays it at unity gain, or the song's top level where that is higher. The top level is the level of a voice
// whose envelope, volumes of the performance list and step are all full, at the channels' level and the music volume of
// `settings` and at the song's volume. The builds before 3.0 (`build`) count the output stage's gain in the level. A
// null `build` is NewestBuild().
double FullScaleLevel(const agblib::gax::Song& song, const agblib::gax::PlayerSettings& settings,
                      const agblib::gax::Build* build = nullptr);

// Returns the CC91 of the channels that play into an echo with `settings`: 8 times the sum of the levels of the taps
// that it plays, held to 127.
int EchoSend(const agblib::gax::EchoSettings& settings);

// Returns the reverb time of an echo with `settings` at the mixer's rate `rate`: the time in which the echo's float
// form (gax::FloatEchoLine) falls by 60 dB on an impulse, or none where the run gives none.
std::optional<double> EchoSeconds(const agblib::gax::EchoSettings& settings, uint32_t rate);

} // namespace agblib::sequence_export::gax
