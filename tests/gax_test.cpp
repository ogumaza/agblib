// SPDX-License-Identifier: MIT

// Unit tests for the GAX Sound Engine's detection, readers and player model. They build small synthetic cartridges
// in memory. A test reads no game's ROM.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "seqlib/testing/check.h"
#include "xsflib/testing/check.h"

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/game_driver.h"
#include "agblib/gax/known_bugs.h"
#include "agblib/gax/player.h"
#include "agblib/gax/song.h"
#include "agblib/testing/gax_cart.h"

namespace
{

using agblib::agb::GameStep;
using agblib::agb::Rom;
using agblib::gax::Build;
using agblib::gax::Channel;
using agblib::gax::DecodePattern;
using agblib::gax::DetectDriver;
using agblib::gax::DriverInfo;
using agblib::gax::FindBuild;
using agblib::gax::FindCopies;
using agblib::gax::FindPitchTable;
using agblib::gax::Instrument;
using agblib::gax::kNoPerfPitch;
using agblib::gax::kNoPoint;
using agblib::gax::Layout;
using agblib::gax::MixerRateFor;
using agblib::gax::ModelsPlayer;
using agblib::gax::Player;
using agblib::gax::PlayerSettings;
using agblib::gax::ReadInstrument;
using agblib::gax::ReadSong;
using agblib::gax::ReadVersion;
using agblib::gax::ReadWaveSettings;
using agblib::gax::RisingVolumes;
using agblib::gax::SetGameSettings;
using agblib::gax::Silence;
using agblib::gax::Song;
using agblib::gax::StartSteps;
using agblib::gax::Step;
using agblib::gax::StepWindow;
using agblib::gax::Version;
using agblib::gax::WaveSettings;
using agblib::gax::Window;
using seqlib::testing::Throws;
using namespace agblib::testing::gax_cart;

// The pitch of note 0x31, and the mixer's steps at the test songs' rate for the pitches that the tests reach: the
// rate of the pitch from the driver's table, times the whole part of 2^32 / 15769, shifted down by 32 bits.
constexpr int16_t kNotePitch = 1504;
constexpr uint32_t kNoteStep = 1026;
constexpr uint32_t kOctaveUpStep = 2052;
constexpr uint32_t kFixedStep = 271;

// A frame's move at kNoteStep, and the size of a test wave as a place.
constexpr int32_t kNoteMove = int32_t(kNoteStep * kFrame);
constexpr int32_t kWaveEnd = int32_t(kWavePoints << 11);

// The volume that the mixer plays a channel at when every volume is full: each of four factors of 0xFF takes the
// high byte of the product.
constexpr uint32_t kFullMixVolume = 251;

// An instrument that plays wave 1 as a loop over the whole wave, at full level, with a list of one row.
Instrument PlainInstrument()
{
    Instrument instrument = OneRowInstrument(1, 0xFF, true);
    instrument.waves[1] = 2;
    instrument.settings[1].loop_end = kWavePoints;

    return instrument;
}

// A song of one channel that plays the pattern `bytes` once.
TestSong OneChannel(const std::vector<uint8_t>& bytes)
{
    TestSong song;
    song.tables = {{{0, 0}}};
    song.patterns = {{0, bytes}};

    return song;
}

// Returns a player of song 0 of `cart` after `frames` frames, of the build `build` or the newest, playing the known
// bugs as `bugs` says.
Player PlayedFor(const Rom& rom, uint32_t frames, const Build* build = nullptr, xsflib::KnownBugs bugs = {})
{
    Song song;
    SEQLIB_CHECK(ReadSong(rom, Cart::SongAddress(0), song));
    Player player(rom, song, {}, build, bugs);
    for (uint32_t i = 0; i < frames; ++i)
    {
        player.Frame();
    }

    return player;
}

// Returns a cartridge whose wave 1 has every point at `point`, with PlainInstrument() as instrument 1.
Cart LevelCart(uint8_t point, const std::string& version = "3.05A (Aug 16 2004)",
               Silence silence = Silence::kByMegabyte)
{
    Cart cart(version, 4, silence);
    cart.PutPoints(1, std::vector<uint8_t>(kWavePoints, point));
    cart.PutInstrument(1, PlainInstrument());

    return cart;
}

// Returns what detection gives for the game's copy of the build with the version text `text` and the date `date`,
// with new at 0x08001000 and init at 0x08001100.
DriverInfo CopyInfo(const std::string& text, const std::string& date)
{
    Version version;
    version.text = text;
    version.date = date;
    DriverInfo info;
    info.build = FindBuild(version);
    info.copies.push_back({.routines = {.new_params = 0x08001000, .init = 0x08001100}});
    info.game_copy = 0;

    return info;
}

// Returns the value that `steps` store at `offset` in the parameters block, or -1 where they store none.
int64_t StoredParam(const std::vector<GameStep>& steps, uint32_t offset)
{
    for (const GameStep& step : steps)
    {
        if (step.size != 0 && step.address == agblib::gax::kGameParams + offset)
        {
            return int64_t(step.values.at(0));
        }
    }

    return -1;
}

void TestVersion()
{
    Version early;
    Version late;
    Version suffixed;
    Version none;

    const bool found_early = ReadVersion(Cart("v1.99d (Mar 13 2001)").ToRom(), early);
    const bool found_late = ReadVersion(Cart("3.05A (Aug 16 2004)").ToRom(), late);
    const bool found_suffixed = ReadVersion(Cart("3.03A-NJ (Mar  5 2003)").ToRom(), suffixed);
    const bool found_none = ReadVersion(agblib::testing::agb_files::CartImage(kCartSize).ToRom(), none);

    SEQLIB_CHECK(found_early && early.major == 1 && early.minor == 99 && early.text == "1.99d");
    SEQLIB_CHECK(found_late && late.major == 3 && late.minor == 5 && late.text == "3.05A" &&
                 late.date == "Aug 16 2004");
    SEQLIB_CHECK(found_suffixed && suffixed.text == "3.03A-NJ" && suffixed.date == "Mar  5 2003");
    SEQLIB_CHECK(!found_none);
}

void TestDetection()
{
    Cart cart;
    cart.PutInstrument(1, PlainInstrument());
    TestSong first = OneChannel({0, 0xB1, 1, 0xFF, 7});
    first.text = "\"Title Theme\" \xA9 A. Composer";
    TestSong second = OneChannel({1});
    second.tables = {{{0, 0}, {0, 3}}, {{0, 0}, {0, -2}}};
    second.text = "\"\" \xA9 B";
    const uint32_t first_address = cart.PutSong(0, first);
    const uint32_t second_address = cart.PutSong(1, second);
    DriverInfo info;
    std::string error;

    const bool found = DetectDriver(cart.ToRom(), info, error);

    SEQLIB_REQUIRE(found && error.empty() && info.songs.size() == 2);
    SEQLIB_CHECK(info.layout == Layout::kHeader && info.version.text == "3.05A");
    SEQLIB_CHECK(info.songs[0].address == first_address && info.songs[1].address == second_address);
    SEQLIB_CHECK(info.songs[0].title == "Title Theme" && info.songs[0].author == "A. Composer");
    SEQLIB_CHECK(info.songs[1].title.empty() && info.songs[1].author == "B");
    SEQLIB_CHECK(info.songs[0].channels == 1 && info.songs[0].steps == 8 && info.songs[0].rate == kRate);
    SEQLIB_CHECK(info.songs[1].channels == 2 && info.songs[1].length == 2 && info.songs[1].fx_channels == 2);
    SEQLIB_CHECK(!info.log.empty() && info.warnings.empty());
}

// A song's name and author are Windows-1252: 0x92 is the right single quotation mark, and bytes from 0xA0 are Latin-1.
void TestTitleText()
{
    Cart cart;
    cart.PutInstrument(1, PlainInstrument());
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    song.text = "\"Crash\x92s Theme\" \xA9 J\xE9r\xF4me";
    cart.PutSong(0, song);
    DriverInfo info;
    std::string error;

    const bool found = DetectDriver(cart.ToRom(), info, error);

    SEQLIB_REQUIRE(found && info.songs.size() == 1);
    SEQLIB_CHECK(info.songs[0].title == "Crash\xE2\x80\x99s Theme" && info.songs[0].author == "J\xC3\xA9r\xC3\xB4me");
}

void TestDetectionFailures()
{
    // No text of the library, then the text without a song, then a song whose pattern leaves the ROM.
    Cart without_song;
    Cart broken;
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    song.tables = {{{0xFFFF, 0}}};
    broken.PutSong(0, song);
    broken.Image().Put32(Cart::SongAddress(0) + agblib::gax::kHeaderPatterns, 0x0801FFFE);
    DriverInfo info;
    std::string no_text_error;
    std::string no_song_error;
    std::string broken_error;

    const bool no_text = DetectDriver(agblib::testing::agb_files::CartImage(kCartSize).ToRom(), info, no_text_error);
    const bool no_song = DetectDriver(without_song.ToRom(), info, no_song_error);
    const bool broken_song = DetectDriver(broken.ToRom(), info, broken_error);

    SEQLIB_CHECK(!no_text && no_text_error.empty());
    SEQLIB_CHECK(!no_song && !no_song_error.empty());
    SEQLIB_CHECK(!broken_song && !broken_error.empty());
}

void TestHandlerLayout()
{
    // The header has 0x20 bytes from 2.3 on and 0x1C before.
    Cart later("2.35 (Jun 17 2002)");
    Cart early("v2.01b (Jun 22 2001)");
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    song.tables = {{{0, 0}}, {{0, 5}}, {{0, 0}}};
    song.text = "\"Level 1\" \xA9 C";
    const uint32_t later_address = later.PutHandlerSong(0, song, 0x20);
    const uint32_t early_address = early.PutHandlerSong(0, song, 0x1C);
    DriverInfo later_info;
    DriverInfo early_info;
    std::string error;

    const bool later_found = DetectDriver(later.ToRom(), later_info, error);
    const bool early_found = DetectDriver(early.ToRom(), early_info, error);

    SEQLIB_REQUIRE(later_found && early_found && later_info.songs.size() == 1 && early_info.songs.size() == 1);
    SEQLIB_CHECK(later_info.layout == Layout::kHandlers && early_info.layout == Layout::kHandlers);
    SEQLIB_CHECK(later_info.songs[0].address == later_address && early_info.songs[0].address == early_address);
    SEQLIB_CHECK(later_info.songs[0].tables.size() == 3 && later_info.songs[0].title == "Level 1");
    SEQLIB_CHECK(early_info.songs[0].tables == later_info.songs[0].tables && early_info.songs[0].fx_channels == 2);
}

void TestPatternForms()
{
    // An empty step, a note with an instrument, an effect alone, a full step, a note-off, a run of 3 empty steps,
    // and a run that the pattern's end cuts.
    Cart cart;
    cart.Image().PutBytes(kFirstSong,
                          {0, 0x80, 0xB1, 2, 0xFA, 0x0F, 3, 0x31, 4, 0x0C, 0x40, 0x81, 0, 0xFF, 3, 0xFF, 9});
    cart.Image().Put8(kFirstSong + 0x100, 1);
    const Rom rom = cart.ToRom();
    std::vector<Step> steps;
    std::vector<Step> empty;

    const bool decoded = DecodePattern(rom, kFirstSong, 12, steps);
    const bool decoded_empty = DecodePattern(rom, kFirstSong + 0x100, 4, empty);
    const bool outside = DecodePattern(rom, 0x08020000, 4, empty);

    SEQLIB_REQUIRE(decoded && steps.size() == 12);
    SEQLIB_CHECK((steps[0] == Step{} && steps[1] == Step{0x31, 2, 0, 0} && steps[2] == Step{0, 0, 0xF, 3}));
    SEQLIB_CHECK((steps[3] == Step{0x31, 4, 0xC, 0x40} && steps[4] == Step{1, 0, 0, 0}));
    SEQLIB_CHECK(steps[5] == Step{} && steps[7] == Step{} && steps[11] == Step{});
    SEQLIB_CHECK(decoded_empty && !outside);
}

void TestInstrumentReader()
{
    Cart cart;
    Instrument written = PlainInstrument();
    written.vibrato_wait = 3;
    written.vibrato_depth = 0x40;
    written.vibrato_speed = 5;
    written.perf_speed = 2;
    written.envelope = {1, 0, 2, {{0, 0, 0}, {10, 6528, 0xFF}, {20, -3251, 0x80}}};
    written.perf = {{14, false, 1, {0xC, 0}, {0x80, 0}}, {26, true, 2, {0x5, 0x1}, {0, 7}}};
    written.settings[1] = {-5, true, true, 0x10, 0x20, 0x300, 0x40, 0x20, 2};
    cart.PutInstrument(3, written);
    Instrument empty_written;
    cart.PutInstrument(4, empty_written);
    const Rom rom = cart.ToRom();
    Instrument read;
    Instrument empty_read;

    const bool found = ReadInstrument(rom, kInstruments, 3, read);
    const bool found_empty = ReadInstrument(rom, kInstruments, 4, empty_read);

    SEQLIB_REQUIRE(found && found_empty && read.envelope.points.size() == 3 && read.perf.size() == 2);
    SEQLIB_CHECK(!read.empty && empty_read.empty && read.waves[1] == 2 && read.perf_speed == 2);
    SEQLIB_CHECK(read.vibrato_wait == 3 && read.vibrato_depth == 0x40 && read.vibrato_speed == 5);
    SEQLIB_CHECK(read.envelope.sustain == 1 && read.envelope.loop_start == 0 && read.envelope.loop_end == 2);
    SEQLIB_CHECK(read.envelope.points[2].frame == 20 && read.envelope.points[2].slope == -3251);
    SEQLIB_CHECK(read.perf[0].note == 14 && read.perf[0].effect[0] == 0xC && read.perf[0].operand[0] == 0x80);
    SEQLIB_CHECK(read.perf[1].fixed && read.perf[1].wave_slot == 2 && read.perf[1].effect[1] == 1 &&
                 read.perf[1].operand[1] == 7);
    SEQLIB_CHECK(read.settings[1].fine_tune == -5 && read.settings[1].modulate && read.settings[1].ping_pong);
    SEQLIB_CHECK(read.settings[1].start == 0x10 && read.settings[1].loop_end == 0x300 &&
                 read.settings[1].window == 0x40);
    SEQLIB_CHECK(read.settings[1].window_step == 0x20 && read.settings[1].window_frames == 2);
}

void TestStepsAndSpeed()
{
    // A note, an empty step, speed 3, a run of 2 empty steps, an empty step and a pattern break. The song starts at
    // 6 frames a step. The steps start at frames 0, 6, 12, 15, 18, 21 and 24, and the song starts again at frame 27.
    Cart cart;
    cart.PutInstrument(1, PlainInstrument());
    cart.PutSong(0, OneChannel({0, 0xB1, 1, 0x80, 0xFA, 0x0F, 3, 0xFF, 2, 0x80, 0xFA, 0x0D, 0, 0x80}));
    const Rom rom = cart.ToRom();

    const Player first = PlayedFor(rom, 1);
    const Player second_step = PlayedFor(rom, 7);
    const Player wrapped = PlayedFor(rom, 8);
    const Player faster = PlayedFor(rom, 13);
    const Player before_restart = PlayedFor(rom, 27);
    const Player restarted = PlayedFor(rom, 28);

    SEQLIB_REQUIRE(first.Valid() && first.Channels().size() == 1 && first.FrameSamples() == kFrame);
    const Channel& ch = first.Channels()[0];
    SEQLIB_CHECK(first.State().step_now && first.State().new_pattern && first.State().step == 0);
    SEQLIB_CHECK(ch.starts == 1 && ch.pitch == kNotePitch && ch.perf_pitch == 0 && ch.sounding);
    SEQLIB_CHECK(ch.step == kNoteStep && ch.mix_volume == kFullMixVolume && ch.position == kNoteMove);
    SEQLIB_CHECK(second_step.State().step == 1 && second_step.State().step_now && !second_step.State().new_pattern);
    SEQLIB_CHECK(wrapped.Channels()[0].position == 8 * kNoteMove - kWaveEnd && !wrapped.State().step_now);
    SEQLIB_CHECK(faster.State().step == 2 && faster.State().speed == 3 && faster.State().tick == 2);
    SEQLIB_CHECK(before_restart.State().step == 6 && before_restart.Passes() == 0);
    SEQLIB_CHECK(restarted.State().step == 0 && restarted.State().place == 0 && restarted.Passes() == 1);
    SEQLIB_CHECK(restarted.State().ended && restarted.Channels()[0].starts == 2);
}

void TestTwoSpeeds()
{
    // Effect 7 with 0x42: steps of 4 and 2 frames take turns. The steps start at frames 0, 4, 6, 10 and 12.
    Cart cart;
    cart.PutInstrument(1, PlainInstrument());
    cart.PutSong(0, OneChannel({0, 0x31, 1, 0x07, 0x42, 0xFF, 7}));
    const Rom rom = cart.ToRom();

    const Player at_4 = PlayedFor(rom, 5);
    const Player at_6 = PlayedFor(rom, 7);
    const Player at_9 = PlayedFor(rom, 10);
    const Player at_12 = PlayedFor(rom, 13);

    SEQLIB_CHECK(at_4.State().step == 1 && at_4.State().step_now && at_4.State().speed == 0x0402);
    SEQLIB_CHECK(at_6.State().step == 2 && at_6.State().step_now && at_6.State().speed == 0x0204);
    SEQLIB_CHECK(at_9.State().step == 2 && !at_9.State().step_now);
    SEQLIB_CHECK(at_12.State().step == 4 && at_12.State().step_now);
}

void TestEnvelopeAndRelease()
{
    // The envelope rises to 0xFF at frame 10, falls to 0x80 at frame 20, holds there until the release, and ends
    // at 0 at frame 40. The note-off comes with the step at frame 30. The pattern of 16 steps lasts past the
    // envelope's end.
    Cart cart;
    Instrument instrument = PlainInstrument();
    instrument.envelope = {2, kNoPoint, kNoPoint, {{0, 0, 0}, {10, 6528, 0xFF}, {20, -3251, 0x80}, {40, -1638, 0}}};
    cart.PutInstrument(1, instrument);
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 4, 0x81, 0, 0xFF, 10});
    song.steps = 16;
    cart.PutSong(0, song);
    const Rom rom = cart.ToRom();

    const Player rising = PlayedFor(rom, 6);
    const Player falling = PlayedFor(rom, 16);
    const Player held = PlayedFor(rom, 30);
    const Player released = PlayedFor(rom, 32);
    const Player last = PlayedFor(rom, 50);
    const Player ended = PlayedFor(rom, 51);

    SEQLIB_CHECK(rising.Channels()[0].envelope_level == 127 && rising.Channels()[0].mix_volume == 123);
    SEQLIB_CHECK(falling.Channels()[0].envelope_level == 191);
    SEQLIB_CHECK(held.Channels()[0].envelope_level == 0x80 && held.Channels()[0].envelope_frame == 20);
    SEQLIB_CHECK(released.Channels()[0].released && released.Channels()[0].envelope_level == 121);
    SEQLIB_CHECK(last.Channels()[0].envelope_level == 6 && last.Channels()[0].sounding);
    SEQLIB_CHECK(ended.Channels()[0].perf_pitch == kNoPerfPitch && !ended.Channels()[0].sounding);
}

void TestNoteOffWithoutSustain()
{
    // An instrument whose envelope has no sustain point stops at the note-off.
    Cart cart;
    cart.PutInstrument(1, PlainInstrument());
    cart.PutSong(0, OneChannel({0, 0xB1, 1, 0x81, 0, 0xFF, 6}));
    const Rom rom = cart.ToRom();

    const Player playing = PlayedFor(rom, 6);
    const Player stopped = PlayedFor(rom, 7);

    SEQLIB_CHECK(playing.Channels()[0].sounding && playing.Channels()[0].instrument != 0);
    SEQLIB_CHECK(!stopped.Channels()[0].sounding && stopped.Channels()[0].instrument == 0);
    SEQLIB_CHECK(stopped.Channels()[0].released && stopped.Channels()[0].perf_pitch == kNoPerfPitch);
}

void TestPerformanceList()
{
    // Rows of 2 frames. Row 0 plays an octave up at volume 0x80. Row 1 raises the volume by 4 a frame. Row 2 plays
    // wave slot 2 at a fixed pitch and sets a count of 2 jumps. Row 3 jumps back to row 2 twice, then the list ends.
    Cart cart;
    Instrument instrument = PlainInstrument();
    instrument.perf_speed = 2;
    instrument.perf = {{14, false, 1, {0xC, 0}, {0x80, 0}},
                       {0, false, 0, {0xA, 0}, {4, 0}},
                       {26, true, 2, {0x6, 0}, {2, 0}},
                       {0, false, 0, {0x5, 0}, {2, 0}}};
    cart.PutInstrument(1, instrument);
    cart.PutSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    const Rom rom = cart.ToRom();

    const Player row_0 = PlayedFor(rom, 1);
    const Player row_1 = PlayedFor(rom, 4);
    const Player row_2 = PlayedFor(rom, 5);
    const Player jumped = PlayedFor(rom, 7);
    const Player past_jumps = PlayedFor(rom, 15);
    const Player list_end = PlayedFor(rom, 17);

    SEQLIB_CHECK(row_0.Channels()[0].perf_pitch == 384 && row_0.Channels()[0].perf_volume == 0x80);
    SEQLIB_CHECK(row_0.Channels()[0].step == kOctaveUpStep && row_0.Channels()[0].mix_volume == 124);
    SEQLIB_CHECK(row_1.Channels()[0].perf_volume == 0x88 && row_1.Channels()[0].perf_row == 2);
    SEQLIB_CHECK(row_2.Channels()[0].perf_pitch == 768 && row_2.Channels()[0].fixed != 0);
    SEQLIB_CHECK(row_2.Channels()[0].wave_slot == 1 && row_2.Channels()[0].perf_volume == 0xFF);
    SEQLIB_CHECK(row_2.Channels()[0].step == kFixedStep && row_2.Channels()[0].jump_count == 3);
    SEQLIB_CHECK(jumped.Channels()[0].perf_row == 2 && jumped.Channels()[0].jump_count == 2);
    SEQLIB_CHECK(past_jumps.Channels()[0].perf_row == 4 && past_jumps.Channels()[0].jump_count == 0);
    SEQLIB_CHECK(list_end.Channels()[0].perf_speed == 0 && list_end.Channels()[0].sounding);
}

void TestSlidesAndDelay()
{
    // Step 0 slides the pitch up by 5 a frame. Step 2 slides to note 0x35 over 4 frames: 24 a frame from 1534, and
    // the pitch lands on 1632 at the frame after it passes. Step 3 sets the step volume, and step 4 lowers it by 3
    // a frame. Step 5 starts note 0x37 after 3 frames.
    Cart cart;
    cart.PutInstrument(1, PlainInstrument());
    cart.PutSong(0, OneChannel({0,    0x31, 1,    0x01, 5, 0x80, 0x35, 0,    0x03, 4,    0xFA,
                                0x0C, 0x40, 0xFA, 0x0B, 3, 0x37, 1,    0x0E, 0xD3, 0xFF, 2}));
    const Rom rom = cart.ToRom();

    const Player slide_1 = PlayedFor(rom, 1);
    const Player slide_6 = PlayedFor(rom, 6);
    const Player near_note = PlayedFor(rom, 16);
    const Player on_note = PlayedFor(rom, 17);
    const Player volume_set = PlayedFor(rom, 19);
    const Player volume_down = PlayedFor(rom, 30);
    const Player waiting = PlayedFor(rom, 33);
    const Player started = PlayedFor(rom, 34);

    SEQLIB_CHECK(slide_1.Channels()[0].pitch == kNotePitch + 5 && slide_6.Channels()[0].pitch == kNotePitch + 30);
    SEQLIB_CHECK(near_note.Channels()[0].pitch == 1630 && near_note.Channels()[0].slide_step == 24);
    SEQLIB_CHECK(on_note.Channels()[0].pitch == 1632 && on_note.Channels()[0].slide_step == 0);
    SEQLIB_CHECK(on_note.Channels()[0].starts == 1);
    SEQLIB_CHECK(volume_set.Channels()[0].step_volume == 0x40 && volume_down.Channels()[0].step_volume == 46);
    SEQLIB_CHECK(waiting.Channels()[0].starts == 1 && waiting.Channels()[0].delay == 1);
    SEQLIB_CHECK(started.Channels()[0].starts == 2 && started.Channels()[0].pitch == 1696);
    SEQLIB_CHECK(started.Channels()[0].step_volume == 0xFF);
}

void TestWaveEnd()
{
    // A wave without a loop ends the sound in the frame that passes its last point: the eighth at kNoteStep.
    Cart cart;
    Instrument instrument = PlainInstrument();
    instrument.settings[0].loop_end = 0;
    cart.PutInstrument(1, instrument);
    cart.PutSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    const Rom rom = cart.ToRom();

    const Player playing = PlayedFor(rom, 7);
    const Player ending = PlayedFor(rom, 8);
    const Player ended = PlayedFor(rom, 9);

    SEQLIB_CHECK(playing.Channels()[0].position == 7 * kNoteMove && playing.Channels()[0].sounding);
    SEQLIB_CHECK(ending.Channels()[0].perf_pitch == kNoPerfPitch && ending.Channels()[0].sounding);
    SEQLIB_CHECK(!ended.Channels()[0].sounding && ended.Channels()[0].instrument != 0);
}

void TestLoopBothWays()
{
    // A loop from point 0x100 to 0x200 that plays forwards and backwards. The 1023rd sample passes the loop's end.
    // It steps back twice the step, and the 33 samples left of the fourth frame go backwards.
    Cart cart;
    Instrument instrument = PlainInstrument();
    instrument.settings[0].loop_start = 0x100;
    instrument.settings[0].loop_end = 0x200;
    instrument.settings[0].ping_pong = true;
    cart.PutInstrument(1, instrument);
    cart.PutSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    const Rom rom = cart.ToRom();

    const Player forwards = PlayedFor(rom, 3);
    const Player backwards = PlayedFor(rom, 4);

    SEQLIB_CHECK(forwards.Channels()[0].position == 3 * kNoteMove && forwards.Channels()[0].direction == 1);
    SEQLIB_CHECK(backwards.Channels()[0].position == 1013688 && backwards.Channels()[0].direction == -1);
}

void TestWindow()
{
    // A window of 0x40 points from point 0x10 that moves 0x20 points every 2 frames. The mixer loops the window.
    Cart cart;
    Instrument instrument = PlainInstrument();
    instrument.settings[0] = {0, true, false, 0x10, 0, kWavePoints, 0x40, 0x20, 2};
    cart.PutInstrument(1, instrument);
    cart.PutSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    const Rom rom = cart.ToRom();

    const Player first = PlayedFor(rom, 1);
    const Player moved = PlayedFor(rom, 2);

    SEQLIB_CHECK(first.Channels()[0].window_on && first.Channels()[0].window_place == 0x10);
    SEQLIB_CHECK(first.Channels()[0].position == 41488 && first.Channels()[0].window_timer == 1);
    SEQLIB_CHECK(moved.Channels()[0].window_place == 0x30 && moved.Channels()[0].position == 115744);
    SEQLIB_CHECK(moved.Channels()[0].window_timer == 2 && moved.Channels()[0].window_direction == 1);
}

void TestTransposeAndSongVolume()
{
    // The pattern table plays the pattern an octave up. A song volume of 0x300 triples the level, and the driver
    // drops the volume's low 2 bits: 251 * 3 = 753 plays as 752.
    Cart cart;
    cart.PutInstrument(1, PlainInstrument());
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    song.tables = {{{0, 12}}};
    song.volume = 0x300;
    cart.PutSong(0, song);
    const Rom rom = cart.ToRom();

    const Player player = PlayedFor(rom, 1);

    SEQLIB_CHECK(player.Channels()[0].step == kOctaveUpStep && player.Channels()[0].pitch == kNotePitch);
    SEQLIB_CHECK(player.VolumeShift() == 2 && player.Channels()[0].mix_volume == 752);
}

void TestMixLevels()
{
    // Points of 0x90 at the volume 251: 0x90 * 251 >> 3 = 4518 in the mix. The output takes off 251 * 16 = 4016 and
    // keeps 502 >> 5 = 15. The channels' level 0x80 gives the volume 125: 2250 less 2000 keeps 250 >> 5 = 7. The
    // channel_volume routine holds a level of 0x100 to 0xFF, the level of init. A frame without a channel playing
    // gives bytes of 0.
    Cart cart = LevelCart(0x90);
    cart.PutSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    cart.PutSong(1, OneChannel({0}));
    const Rom rom = cart.ToRom();
    Song song;
    Song silent_song;
    SEQLIB_CHECK(ReadSong(rom, Cart::SongAddress(0), song) && ReadSong(rom, Cart::SongAddress(1), silent_song));

    const Player player = PlayedFor(rom, 1);
    Player half(rom, song, {.channel_volume = 0x80});
    Player above(rom, song, {.channel_volume = 0x100});
    Player silent(rom, silent_song);
    for (Player* p : {&half, &above, &silent})
    {
        p->Frame();
    }

    SEQLIB_CHECK(player.Output() == std::vector<int8_t>(kFrame, 15));
    SEQLIB_CHECK(half.Output() == std::vector<int8_t>(kFrame, 7) && above.Output() == player.Output());
    SEQLIB_CHECK(silent.Output() == std::vector<int8_t>(kFrame, 0));
}

void TestHeldOutput()
{
    // Two channels of points of 0xFF at the volume 251: 0xFF * 251 >> 3 = 8000 each. The output takes off 2 * 251 * 16
    // = 8032 and holds the rest, 7968, to 0xFE0, a byte of 127. Points of 0x90 give 2 * 4518 - 8032 = 1004, which the
    // output keeps: 31.
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    song.tables = {{{0, 0}}, {{0, 0}}};
    Cart loud = LevelCart(0xFF);
    loud.PutSong(0, song);
    Cart kept = LevelCart(0x90);
    kept.PutSong(0, song);

    const Player held = PlayedFor(loud.ToRom(), 2);
    const Player within = PlayedFor(kept.ToRom(), 2);

    SEQLIB_CHECK(held.Output() == std::vector<int8_t>(kFrame, 127) && held.HeldSamples() == 2 * kFrame);
    SEQLIB_CHECK(within.Output() == std::vector<int8_t>(kFrame, 31) && within.HeldSamples() == 0);
}

void TestWaveEndSilence()
{
    // A wave without a loop: sample 2045 is the first whose place passes the wave's end at kNoteStep, 2045 * 1026 >=
    // 0x400 * 2048. It's sample 197 of the eighth frame. From there on, the mixer reads the silent points that the
    // table by megabyte names, which play as 0. The build 3.01 reads them where the first wave points.
    std::vector<int8_t> expected(kFrame, 0);
    std::fill(expected.begin(), expected.begin() + 197, int8_t(15));
    for (const Silence silence : {Silence::kByMegabyte, Silence::kFirstWave})
    {
        const bool first_wave = silence == Silence::kFirstWave;
        Cart cart = LevelCart(0x90, first_wave ? "3.01 (Sep 13 2002)" : "3.05A (Aug 16 2004)", silence);
        Instrument instrument = PlainInstrument();
        instrument.settings[0].loop_end = 0;
        cart.PutInstrument(1, instrument);
        cart.PutSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
        const Rom rom = cart.ToRom();
        Version version;
        SEQLIB_CHECK(ReadVersion(rom, version));

        const Player player = PlayedFor(rom, 8, first_wave ? FindBuild(version) : nullptr);

        SEQLIB_CHECK(player.Output() == expected);
        SEQLIB_CHECK(player.Channels()[0].perf_pitch == kNoPerfPitch);
    }
}

void TestOddSampleBits()
{
    // Three channels of points of 0x77 in a song of volume 0x200: the volume 502 plays as 251 with a shift by 2, and
    // 0x77 * 251 = 29869. The even samples add 3 * (29869 >> 2) = 22401, and the output takes off 3 * 502 * 16 = 24096:
    // -1695 >> 5 = -53. The odd samples lose the product's low 3 bits: 3 * (29864 >> 2) = 22398, which plays as -54.
    // The fix plays them as the even ones.
    Cart cart = LevelCart(0x77);
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    song.tables = {{{0, 0}}, {{0, 0}}, {{0, 0}}};
    song.volume = 0x200;
    cart.PutSong(0, song);
    const Rom rom = cart.ToRom();
    std::vector<int8_t> played(kFrame, -53);
    for (size_t i = 1; i < kFrame; i += 2)
    {
        played[i] = -54;
    }

    const Player bug = PlayedFor(rom, 1);
    const Player fixed = PlayedFor(rom, 1, nullptr, xsflib::KnownBugs(xsflib::KnownBugSetting::kFix, false));

    SEQLIB_CHECK(bug.Output() == played);
    SEQLIB_CHECK(fixed.Output() == std::vector<int8_t>(kFrame, -53));
}

void TestEcho()
{
    // The build 3.01's echo of one channel, with a tap 15 samples back at half the level. The channel adds 502 above
    // the bias, and each sum then adds half of the sum 15 samples before: 502, then 502 + 251, 502 + 376 and
    // 502 + 439, which play as 15, 23, 27 and 29.
    Cart cart = LevelCart(0x90, "3.01 (Sep 13 2002)", Silence::kFirstWave);
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    SetShortEcho(song);
    cart.PutSong(0, song);
    const Rom rom = cart.ToRom();
    Version version;
    SEQLIB_CHECK(ReadVersion(rom, version));

    const Player player = PlayedFor(rom, 1, FindBuild(version));

    const std::vector<int8_t>& out = player.Output();
    SEQLIB_CHECK(out[0] == 15 && out[14] == 15 && out[15] == 23 && out[29] == 23);
    SEQLIB_CHECK(out[30] == 27 && out[44] == 27 && out[45] == 29);
    SEQLIB_CHECK(player.Unmodelled() == 0);
}

void TestEchoTooLong()
{
    // An echo buffer whose length times the rate passes the driver's signed 32-bit arithmetic, as only a garbled
    // header gives: the model plays no echo, and names the path that it doesn't follow.
    Cart cart = LevelCart(0x90, "3.01 (Sep 13 2002)", Silence::kFirstWave);
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    SetShortEcho(song);
    song.echo_length = 0x10000000;
    cart.PutSong(0, song);
    const Rom rom = cart.ToRom();
    Version version;
    SEQLIB_CHECK(ReadVersion(rom, version));

    const Player player = PlayedFor(rom, 1, FindBuild(version));

    SEQLIB_CHECK(!player.Echo());
    SEQLIB_CHECK(player.Unmodelled() == 1);
    SEQLIB_CHECK(player.Warnings().size() == 1 && player.Warnings()[0].find("echo buffer") != std::string::npos);
    SEQLIB_CHECK(player.Output()[0] == 15 && player.Output()[15] == 15);
}

void TestFindCopies()
{
    // A copy of the library: the first instructions of new, init, the interrupt routine, play and channel_volume below
    // the mixer's frame routine, a call of init, the literal of init that leads to the version's text and the interrupt
    // routine's literal of the variables. A second mixer without the routines stands for a copy that a game sends to a
    // linked GBA.
    constexpr uint32_t kNew = 0x08010000;
    constexpr uint32_t kInit = 0x08010100;
    constexpr uint32_t kInterrupt = 0x08010800;
    constexpr uint32_t kPlay = 0x08010A00;
    constexpr uint32_t kChannelVolume = 0x08010E88;
    constexpr uint32_t kMixer = 0x08011000;
    constexpr uint32_t kOtherMixer = 0x08018000;
    constexpr uint32_t kTextTable = 0x08012000;
    constexpr uint32_t kVariables = 0x03001000;
    const std::vector<uint16_t> mixer = {0xB5F0, 0xB084, 0x1C04, 0x1C0E, 0x4F11, 0x6839,
                                         0x6AC8, 0x8882, 0x7840, 0x1C15, 0x4345};
    Cart cart("3.05 (Aug 13 2003)");
    agblib::testing::agb_files::CartImage& image = cart.Image();
    image.PutHalfwords(kNew, {0xB5F0, 0x4647, 0xB480, 0xB081, 0x1C06, 0x2E00, 0xD108, 0x4802, 0x4902, 0xF001});
    image.PutHalfwords(kInit, {0xB5F0, 0x4657, 0x464E, 0x4645, 0xB4E0, 0xB081, 0x1C07, 0x2600, 0x480E, 0x6839, 0x6001,
                               0x6B79, 0x4681, 0x480D, 0x4684});
    image.PutHalfwords(kInterrupt, {0xB5F0, 0x483B, 0x6802, 0x6811, 0x483A, 0x4281, 0xD16D, 0x6D50, 0x2800, 0xD06A});
    image.PutHalfwords(
        kPlay, {0xB570, 0xB081, 0x4847, 0x6801, 0x6D48, 0x2800, 0xD100, 0xE0CB, 0x6848, 0x6B40, 0x2800, 0xD02B});
    image.PutHalfwords(kChannelVolume, {0xB530, 0x1C02, 0x1C0D, 0x2DFF, 0xD900, 0x25FF, 0x2001, 0x4240, 0x4282});
    image.PutHalfwords(kMixer, mixer);
    image.PutHalfwords(kOtherMixer, mixer);
    image.PutLiteral(kInit + 0x10, kInit + 0x4C, kTextTable);
    image.Put32(kTextTable, kText);
    image.PutLiteral(kInterrupt + 2, kInterrupt + 0xF0, kVariables);
    image.PutBl(0x08013000, kInit);
    const Rom rom = cart.ToRom();
    DriverInfo info;

    FindCopies(rom, info);

    SEQLIB_REQUIRE(info.copies.size() == 2 && info.game_copy == 0 && info.build != nullptr);
    const agblib::gax::Routines routines = info.GameRoutines();
    SEQLIB_CHECK(routines.new_params == kNew && routines.init == kInit && routines.interrupt == kInterrupt);
    SEQLIB_CHECK(routines.play == kPlay && routines.variables == kVariables && info.copies[0].calls == 1);
    SEQLIB_CHECK(routines.channel_volume == kChannelVolume);
    SEQLIB_CHECK(info.version.text == "3.05" && std::string(info.build->version) == "3.05");
    SEQLIB_CHECK(info.copies[1].routines.init == 0);
}

void TestStartSteps()
{
    // The build 3.05's set-up of a song with the game's rate, effects' rate, set of sound effects and speed offset, and
    // a level of the channels. The song's header goes to 0x34, the set to 0x30 and the speed offset to 0x14. Init
    // follows, then channel_volume for every channel with the level. The level of init needs no call.
    DriverInfo info = CopyInfo("3.05", "Aug 13 2003");
    info.copies[0].routines.interrupt = 0x08001200;
    info.copies[0].routines.play = 0x08001300;
    info.copies[0].routines.channel_volume = 0x08001400;
    const PlayerSettings settings = {.speed_offset = -1,
                                     .rate = 11000,
                                     .fx_set = 0x08100000,
                                     .fx_channels = 3,
                                     .fx_rate = 8000,
                                     .channel_volume = 0x80};
    DriverInfo without_routine = info;
    without_routine.copies[0].routines.channel_volume = 0;

    const std::vector<GameStep> steps = StartSteps(info, 0x08200000, settings);
    const std::vector<GameStep> full = StartSteps(without_routine, 0x08200000, {});

    SEQLIB_REQUIRE(info.build != nullptr && steps.size() >= 3 && !full.empty());
    SEQLIB_CHECK(steps.front().address == (0x08001000 | 1) && steps[steps.size() - 2].address == (0x08001100 | 1));
    SEQLIB_CHECK(steps.back().address == (0x08001400 | 1) && steps.back().size == 0);
    SEQLIB_CHECK(steps.back().values == std::vector<uint32_t>({0xFFFFFFFF, 0x80}));
    SEQLIB_CHECK(StoredParam(steps, 0x34) == 0x08200000 && StoredParam(steps, 0x30) == 0x08100000 &&
                 StoredParam(steps, 0x14) == 0xFF);
    SEQLIB_CHECK(StoredParam(steps, 0x08) == 11000 && StoredParam(steps, 0x0A) == 8000 &&
                 StoredParam(steps, 0x10) == 3 && StoredParam(steps, 0x3C) == 0);
    SEQLIB_CHECK(full.back().address == (0x08001100 | 1));
    SEQLIB_CHECK(Throws<std::invalid_argument>([&]() { StartSteps(without_routine, 0x08200000, settings); }));
}

// A game that raises the music's volume after init stores 0 before init, then a step more before each frame's play up
// to 0x100, which play holds to 0xFF. The model plays the same volumes. Without a rise, the volume stays.
void TestVolumeRise()
{
    Cart cart = LevelCart(0x40);
    cart.PutSong(0, OneChannel({0, 0xB1, 1, 0xFF, 15}));
    const Rom rom = cart.ToRom();
    Song song;
    SEQLIB_REQUIRE(ReadSong(rom, Cart::SongAddress(0), song));
    const PlayerSettings rising = {.volume_rise = 0x10};
    const DriverInfo info = CopyInfo("3.05", "Aug 13 2003");

    const std::vector<uint32_t> volumes = RisingVolumes(rising);
    const std::vector<GameStep> steps = StartSteps(info, 0x08200000, rising);
    Player player(rom, song, rising);
    std::vector<uint32_t> played;
    for (int frame = 0; frame < 18; ++frame)
    {
        player.Frame();
        played.push_back(player.State().volume);
    }

    SEQLIB_REQUIRE(volumes.size() == 16);
    SEQLIB_CHECK(volumes.front() == 0x10 && volumes[14] == 0xF0 && volumes.back() == 0x100);
    SEQLIB_CHECK(RisingVolumes({}).empty());
    SEQLIB_CHECK(played.front() == 0x10 && played[14] == 0xF0 && played[15] == 0xFF && played.back() == 0xFF);
    SEQLIB_CHECK(steps.size() > 3 && steps[3].address == agblib::gax::kGameParams + agblib::gax::kParamsVolume &&
                 steps[3].values == std::vector<uint32_t>({0}));
}

void TestSceneSettings()
{
    // A song that one of the game's scenes plays first takes that scene's settings. Every other song takes the game's.
    DriverInfo info;
    info.settings.rate = 21025;
    info.scenes.push_back({.songs = {0x08200000, 0x08300000}, .settings = {.rate = 18158, .fx_channels = 4}});

    const PlayerSettings level = info.SettingsOf(0x08300000);
    const PlayerSettings menu = info.SettingsOf(0x08400000);

    SEQLIB_CHECK(level.rate == 18158 && level.fx_channels == 4);
    SEQLIB_CHECK(menu.rate == 21025 && menu.fx_channels == agblib::gax::kFxChannelsOfHeader);
}

void TestGameSettings()
{
    // The profile of Jazz Jackrabbit: the menu's rate and level for its songs, and the levels' rate and channels for
    // effects for "mainmusic". A game that the table doesn't have keeps the library's defaults, and so does another
    // build under the game's code: its copy's init is elsewhere.
    DriverInfo jazz;
    jazz.copies.push_back({.routines = {.init = 0x08317CD8}});
    jazz.game_copy = 0;
    DriverInfo other;
    DriverInfo other_build = jazz;
    other_build.copies[0].routines.init = 0x08317CDC;

    const bool found = SetGameSettings("AJJE", jazz);
    const bool other_found = SetGameSettings("ZZZE", other);
    const bool other_build_found = SetGameSettings("AJJE", other_build);

    SEQLIB_REQUIRE(found && jazz.scenes.size() == 1);
    SEQLIB_CHECK(jazz.settings.rate == 21025 && jazz.settings.channel_volume == 0x8C);
    SEQLIB_CHECK(jazz.SettingsOf(0x0835F9FC).rate == 18158 && jazz.SettingsOf(0x0835F9FC).fx_channels == 4);
    SEQLIB_CHECK(!other_found && other.scenes.empty() && other.settings.rate == 0 && other.warnings.empty());
    SEQLIB_CHECK(!other_build_found && other_build.scenes.empty() && other_build.settings.rate == 0);
    SEQLIB_CHECK(other_build.warnings.size() == 1);
    SEQLIB_CHECK(jazz.settings.volume_rise == 0 && jazz.warnings.empty());
}

// The other build before 3.0 that the player models besides 2.11: 2.01D, which differs in the flag of the song's end.
constexpr char kEarliestVersion[] = "2.01D (Sep 28 2001)";

// Returns a cartridge of the build `version` before 3.0, with the table of the pitches' rates, whose wave 1 has every
// point at `point` and whose instrument 1 is `instrument`.
Cart EarlierCart(uint8_t point, const Instrument& instrument = PlainInstrument(),
                 const std::string& version = kEarlierVersion)
{
    Cart cart(version);
    cart.PutPoints(1, std::vector<uint8_t>(kWavePoints, point));
    cart.PutInstrument(1, instrument, Layout::kHandlers);
    cart.PutPitchTable();

    return cart;
}

// Returns the song that detection finds first in `rom`, a cartridge of a build before 3.0, and sets `build` to the
// build.
Song EarlierSong(const Rom& rom, const Build*& build)
{
    DriverInfo info;
    std::string error;
    const bool found = DetectDriver(rom, info, error);
    build = FindBuild(info.version);
    SEQLIB_CHECK(found && !info.songs.empty() && build != nullptr);

    return info.songs.empty() ? Song{} : info.songs[0];
}

// Returns a player of the first song of `rom`, a cartridge of a build before 3.0, after `frames` frames.
Player EarlierPlayedFor(const Rom& rom, uint32_t frames, const PlayerSettings& settings = {})
{
    const Build* build = nullptr;
    const Song song = EarlierSong(rom, build);
    Player player(rom, song, settings, build);
    for (uint32_t i = 0; i < frames; ++i)
    {
        player.Frame();
    }

    return player;
}

void TestEarlierBuilds()
{
    // The builds 2.01D and 2.11 play through the model, and the song's entry is its list of handlers: the header, its
    // handler and the channel's come first. Their mixer has no rate of 9079 Hz and none above 42049 Hz.
    Cart cart = EarlierCart(0x40);
    const uint32_t header = cart.PutHandlerSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    const Rom rom = cart.ToRom();
    Version earlier;
    Version earliest;
    Version unread;
    SEQLIB_CHECK(ReadVersion(rom, earlier) && ReadVersion(Cart(kEarliestVersion).ToRom(), earliest) &&
                 ReadVersion(Cart("2.35 (Jun 17 2002)").ToRom(), unread));
    const Build* earlier_build = FindBuild(earlier);
    const Build* earliest_build = FindBuild(earliest);

    const Build* build = nullptr;
    const Song song = EarlierSong(rom, build);

    SEQLIB_REQUIRE(earlier_build != nullptr && earliest_build != nullptr && build == earlier_build);
    SEQLIB_CHECK(ModelsPlayer(earlier) && ModelsPlayer(earliest) && !ModelsPlayer(unread));
    SEQLIB_CHECK(song.address == header && song.entry == header + 0x54);
    SEQLIB_CHECK(MixerRateFor(9079, build).rate == 10513 && MixerRateFor(9079).rate == 9079);
    SEQLIB_CHECK(MixerRateFor(60000, build).rate == 42049 && MixerRateFor(15769, build).rate == 15769);
    SEQLIB_CHECK(!earliest_build->clears_ended && earlier_build->clears_ended);
}

void TestEarlierInstrumentReader()
{
    // The earlier layout's slots of 28 bytes keep a signed word for the window's step, and a fine tune behind it.
    Cart cart(kEarlierVersion);
    Instrument written = PlainInstrument();
    written.vibrato_wait = 3;
    written.perf_speed = 2;
    written.envelope = {1, 0, 2, {{0, 0, 0}, {10, 6528, 0xFF}, {20, -3251, 0x80}}};
    written.perf = {{14, false, 1, {0xC, 0}, {0x80, 0}}, {26, true, 2, {0x5, 0x1}, {0, 7}}};
    written.settings[1] = {-5, true, true, 0x10, 0x20, 0x300, 0x40, -0x20, 2};
    cart.PutInstrument(3, written, Layout::kHandlers);
    const Rom rom = cart.ToRom();
    Instrument read;

    const bool found = ReadInstrument(rom, kInstruments, 3, read, Layout::kHandlers);
    const WaveSettings settings = ReadWaveSettings(rom, rom.U32(kInstruments + 3 * 4), 1, Layout::kHandlers);

    SEQLIB_REQUIRE(found && read.envelope.points.size() == 3 && read.perf.size() == 2);
    SEQLIB_CHECK(read.waves[1] == 2 && read.perf_speed == 2 && read.vibrato_wait == 3);
    SEQLIB_CHECK(read.envelope.sustain == 1 && read.envelope.points[2].slope == -3251);
    SEQLIB_CHECK(read.perf[1].fixed && read.perf[1].wave_slot == 2 && read.perf[1].operand[1] == 7);
    SEQLIB_CHECK(read.settings[1].fine_tune == -5 && read.settings[1].modulate && read.settings[1].ping_pong);
    SEQLIB_CHECK(read.settings[1].start == 0x10 && read.settings[1].loop_start == 0x20 &&
                 read.settings[1].loop_end == 0x300 && read.settings[1].window == 0x40);
    SEQLIB_CHECK(read.settings[1].window_step == -0x20 && read.settings[1].window_frames == 2);
    SEQLIB_CHECK(settings.window_step == -0x20 && settings.fine_tune == -5);
}

void TestEarlierMixLevels()
{
    // Signed points of 64 at the full volume add 64 to the sums. One channel plays at the gain 0x400, 64. The song's
    // volume 0x180 gives 96. Three channels of sound effects make 4 channels and the gain 12 << 6: 48. Two channels
    // give the gain 10 << 6: 128 plays as 80. Points of -112 at the song's volume 0x200 hold at -128.
    Cart cart = EarlierCart(0x40);
    cart.PutHandlerSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    Cart louder = EarlierCart(0x40);
    TestSong louder_song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    louder_song.volume = 0x180;
    louder.PutHandlerSong(0, louder_song);
    Cart two = EarlierCart(0x40);
    TestSong two_song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    two_song.tables = {{{0, 0}}, {{0, 0}}};
    two.PutHandlerSong(0, two_song);
    Cart held = EarlierCart(0x90);
    TestSong held_song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    held_song.volume = 0x200;
    held.PutHandlerSong(0, held_song);
    const Rom rom = cart.ToRom();

    const Player player = EarlierPlayedFor(rom, 1);
    const Player with_fx = EarlierPlayedFor(rom, 1, {.fx_set = 0x08100000, .fx_channels = 3});
    const Player louder_player = EarlierPlayedFor(louder.ToRom(), 1);
    const Player two_player = EarlierPlayedFor(two.ToRom(), 1);
    const Player held_player = EarlierPlayedFor(held.ToRom(), 1);

    SEQLIB_CHECK(player.Unmodelled() == 0 && player.OutputGain() == 0x400 && player.VolumeShift() == 0);
    SEQLIB_CHECK(player.Channels()[0].step == kNoteStep && player.Channels()[0].mix_volume == 0x100);
    SEQLIB_CHECK(player.Output() == std::vector<int8_t>(kFrame, 64));
    SEQLIB_CHECK(louder_player.Output() == std::vector<int8_t>(kFrame, 96));
    SEQLIB_CHECK(with_fx.OutputGain() == 768 && with_fx.Output() == std::vector<int8_t>(kFrame, 48));
    SEQLIB_CHECK(two_player.OutputGain() == 640 && two_player.Output() == std::vector<int8_t>(kFrame, 80));
    SEQLIB_CHECK(held_player.Output() == std::vector<int8_t>(kFrame, -128));
    SEQLIB_CHECK(held_player.HeldSamples() == kFrame && player.HeldSamples() == 0 && two_player.HeldSamples() == 0);
}

void TestEarlierWaveEnd()
{
    // A wave without a loop: sample 2045 is the first whose place passes the wave's end at kNoteStep, sample 197 of the
    // eighth frame. The first channel fills the rest of the frame with 0, and the sound ends.
    Instrument instrument = PlainInstrument();
    instrument.settings[0].loop_end = 0;
    Cart cart = EarlierCart(0x40, instrument);
    cart.PutHandlerSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    const Rom rom = cart.ToRom();
    std::vector<int8_t> expected(kFrame, 0);
    std::fill(expected.begin(), expected.begin() + 197, int8_t(64));

    const Player ending = EarlierPlayedFor(rom, 8);
    const Player ended = EarlierPlayedFor(rom, 9);

    SEQLIB_CHECK(ending.Output() == expected && ending.Channels()[0].perf_pitch == kNoPerfPitch);
    SEQLIB_CHECK(!ended.Channels()[0].sounding && ended.Output() == std::vector<int8_t>(kFrame, 0));
}

void TestEarlierLoopBothWays()
{
    // A loop from point 0x100 to 0x200 that plays forwards and backwards. Sample 1023 passes the loop's end: the place
    // steps back by twice the step, and the direction turns to -2. Sample 1533 passes the loop's start: the place steps
    // on by twice the step, and the direction turns back to 1. Sample 2043 passes the end again.
    Instrument instrument = PlainInstrument();
    instrument.settings[0].loop_start = 0x100;
    instrument.settings[0].loop_end = 0x200;
    instrument.settings[0].ping_pong = true;
    Cart cart = EarlierCart(0x40, instrument);
    cart.PutHandlerSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    const Rom rom = cart.ToRom();

    const Player backwards = EarlierPlayedFor(rom, 4);
    const Player forwards = EarlierPlayedFor(rom, 6);
    const Player again = EarlierPlayedFor(rom, 8);

    SEQLIB_CHECK(backwards.Channels()[0].position == 1013688 && backwards.Channels()[0].direction == -2);
    SEQLIB_CHECK(forwards.Channels()[0].position == 578664 && forwards.Channels()[0].direction == 1);
    SEQLIB_CHECK(again.Channels()[0].position == 976752 && again.Channels()[0].direction == -2);
}

void TestEarlierStartPastLoop()
{
    // A loop of 32 points from 0x10 that the wave starts 65 loops and 5 points past its end, at 0x30 + 2085. The mixer
    // stops at once, and the driver takes the place back by whole loops to 0x15 before it mixes. The frame's 264 steps
    // of kNoteStep then move the place by 270864 from 0x15 << 11 = 43008. The loop is 65536 long from 32768, so the
    // place ends at 32768 + (10240 + 270864) % 65536 = 51728.
    Instrument instrument = PlainInstrument();
    instrument.settings[0].loop_start = 0x10;
    instrument.settings[0].loop_end = 0x30;
    instrument.settings[0].start = 0x30 + 65 * 32 + 5;
    Cart cart = EarlierCart(0x40, instrument);
    cart.PutHandlerSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));

    const Player player = EarlierPlayedFor(cart.ToRom(), 1);

    SEQLIB_CHECK(player.Unmodelled() == 0 && player.Warnings().empty());
    SEQLIB_CHECK(player.Output() == std::vector<int8_t>(kFrame, 64));
    SEQLIB_CHECK_EQ(player.Channels()[0].position, 51728);
}

void TestEarlierEcho()
{
    // An echo of one channel with a tap of 1 ms, 15 samples, at the level 8: each sum adds half of the sum 15 samples
    // before. 64 plays, then 64 + 32, 64 + 48 and 64 + 56. The third tap plays without its level: three taps of 1 ms at
    // the levels 0, 0 and 0 add a sixteenth, 64 + 4.
    Cart cart = EarlierCart(0x40);
    TestSong song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    SetShortEcho(song);
    cart.PutHandlerSong(0, song);
    Cart third = EarlierCart(0x40);
    TestSong third_song = OneChannel({0, 0xB1, 1, 0xFF, 7});
    third_song.echo_channels = 1;
    third_song.echo_delays = {1, 1, 1};
    third.PutHandlerSong(0, third_song);

    const Player player = EarlierPlayedFor(cart.ToRom(), 1);
    const Player third_player = EarlierPlayedFor(third.ToRom(), 1);

    const std::vector<int8_t>& out = player.Output();
    SEQLIB_CHECK(player.EchoChannels() == 1 && player.Unmodelled() == 0);
    SEQLIB_CHECK(out[0] == 64 && out[14] == 64 && out[15] == 96 && out[29] == 96);
    SEQLIB_CHECK(out[30] == 112 && out[44] == 112 && out[45] == 120);
    SEQLIB_CHECK(third_player.Output()[14] == 64 && third_player.Output()[15] == 68);
}

void TestEarlierPitchTable()
{
    // The builds before 3.0 hold the pitch as an unsigned number up to 0xEF3, and read its rate from the image's table.
    // Note 2 a semitone down is the pitch -32, which plays at the top of the table, a rate of twice the table's top
    // plus 1. An image without the table is a case that the model doesn't play.
    Cart cart = EarlierCart(0x40);
    TestSong song = OneChannel({0, 0x82, 1, 0xFF, 7});
    song.tables = {{{0, -1}}};
    cart.PutHandlerSong(0, song);
    Cart without = cart;
    without.Image().Put32(kPitchTable + 0xC00 * 4, 0);
    const Rom rom = cart.ToRom();
    const uint32_t top_rate = (agblib::gax::PitchRate(int(agblib::gax::kTopUnsignedPitch) - 0xD80) << 1) + 1;
    const uint32_t top_step = uint32_t((uint64_t(top_rate) * ((uint64_t(1) << 32) / kRate)) >> 32);

    const Player player = EarlierPlayedFor(rom, 1);
    const Player without_table = EarlierPlayedFor(without.ToRom(), 1);

    SEQLIB_CHECK(FindPitchTable(rom) == kPitchTable && FindPitchTable(without.ToRom()) == 0);
    SEQLIB_CHECK(player.Channels()[0].pitch == 0 && player.Channels()[0].step == top_step);
    SEQLIB_CHECK(without_table.Unmodelled() != 0);
}

void TestEarlierCountdowns()
{
    // The builds before 3.0 count a step's frames, the vibrato's wait and the window's frames as unsigned bytes. A
    // speed of 0x90 waits 0x90 frames there, where the later builds take a step each frame. A note-off without a
    // sustain point ends the sound and keeps the instrument. 2.11 clears the flag of the song's end on the next frame
    // that counts, and 2.01D keeps it.
    Cart cart = EarlierCart(0x40);
    cart.PutHandlerSong(0, OneChannel({0, 0xFA, 0x0F, 0x90, 0xFF, 6}));
    Cart later = LevelCart(0x40);
    later.PutSong(0, OneChannel({0, 0xFA, 0x0F, 0x90, 0xFF, 6}));
    Cart released = EarlierCart(0x40);
    released.PutHandlerSong(0, OneChannel({0, 0xB1, 1, 0x81, 0, 0xFF, 6}));
    Cart ending = EarlierCart(0x40, PlainInstrument(), kEarliestVersion);
    ending.PutHandlerSong(0, OneChannel({0, 0xFF, 7}));
    Cart clearing = EarlierCart(0x40);
    clearing.PutHandlerSong(0, OneChannel({0, 0xFF, 7}));
    const WaveSettings settings = {.loop_end = 0x100, .window = 0x40, .window_step = 0x20, .window_frames = 0};
    Window signed_window;
    Window unsigned_window;

    const Player slow = EarlierPlayedFor(cart.ToRom(), 3);
    const Player fast = PlayedFor(later.ToRom(), 3);
    const Player stopped = EarlierPlayedFor(released.ToRom(), 7);
    const Player kept_end = EarlierPlayedFor(ending.ToRom(), 50);
    const Player cleared_end = EarlierPlayedFor(clearing.ToRom(), 50);
    const bool signed_moved = StepWindow(settings, signed_window);
    const bool unsigned_moved = StepWindow(settings, unsigned_window, true);

    SEQLIB_CHECK(slow.State().step == 0 && fast.State().step == 2);
    SEQLIB_CHECK(!stopped.Channels()[0].sounding && stopped.Channels()[0].instrument != 0);
    SEQLIB_CHECK(stopped.Channels()[0].released && stopped.Channels()[0].perf_pitch == kNoPerfPitch);
    SEQLIB_CHECK(kept_end.Passes() == 1 && kept_end.State().ended);
    SEQLIB_CHECK(cleared_end.Passes() == 1 && !cleared_end.State().ended);
    SEQLIB_CHECK(signed_moved && signed_window.place == 0x20);
    SEQLIB_CHECK(!unsigned_moved && unsigned_window.place == 0 && unsigned_window.timer == 0xFF);
}

void TestEarlierFindCopies()
{
    // A copy of the library of a build before 3.0, laid out as TestFindCopies() lays out a later one.
    constexpr uint32_t kNew = 0x08010000;
    constexpr uint32_t kInit = 0x08010100;
    constexpr uint32_t kInterrupt = 0x08010800;
    constexpr uint32_t kPlay = 0x08010A00;
    constexpr uint32_t kChannelVolume = 0x08010E88;
    constexpr uint32_t kMixer = 0x08011000;
    constexpr uint32_t kTextTable = 0x08012000;
    constexpr uint32_t kVariables = 0x03001000;
    Cart cart(kEarlierVersion);
    agblib::testing::agb_files::CartImage& image = cart.Image();
    image.PutHalfwords(kNew, {0xB510, 0x1C04, 0x2C00, 0xD109, 0x4802, 0x4903, 0xF001, 0xF800, 0xE013});
    image.PutHalfwords(kInit, {0xB5F0, 0x4657, 0x464E, 0x4645, 0xB4E0, 0xB083, 0x1C07, 0x2000, 0x4680, 0x6838, 0x9000,
                               0x6878, 0x9001, 0x4800, 0x4280, 0xD800});
    image.PutHalfwords(kInterrupt, {0xB510, 0x4C20, 0x6823, 0x6819, 0x4820, 0x4281, 0xD140, 0x6B18, 0x2800, 0xD000,
                                    0x6B18, 0x2801, 0xD110});
    image.PutHalfwords(kPlay, {0xB570, 0x4E4C, 0x6831, 0x6B08, 0x2800, 0xD100, 0xE08E, 0x6848, 0x6B40, 0x2800, 0xD002,
                               0x2140, 0xF7FF, 0xFF00, 0x6830, 0x6841});
    image.PutHalfwords(kChannelVolume,
                       {0xB510, 0x1C02, 0x1C0C, 0x2CFF, 0xD900, 0x24FF, 0x2001, 0x4240, 0x4282, 0xD125});
    image.PutHalfwords(
        kMixer, {0xB570, 0xB085, 0x1C04, 0x1C0E, 0x6820, 0x68C1, 0x6960, 0x1808, 0x2801, 0xD002, 0x3008, 0x0183});
    image.PutLiteral(kInit + 0x1A, kInit + 0x4C, kTextTable);
    image.Put32(kTextTable, kText);
    image.PutLiteral(kInterrupt + 2, kInterrupt + 0x88, kVariables);
    image.PutBl(0x08013000, kInit);
    const Rom rom = cart.ToRom();
    DriverInfo info;

    FindCopies(rom, info);

    SEQLIB_REQUIRE(info.copies.size() == 1 && info.game_copy == 0 && info.build != nullptr);
    const agblib::gax::Routines routines = info.GameRoutines();
    SEQLIB_CHECK(routines.new_params == kNew && routines.init == kInit && routines.interrupt == kInterrupt);
    SEQLIB_CHECK(routines.play == kPlay && routines.channel_volume == kChannelVolume);
    SEQLIB_CHECK(routines.variables == kVariables && info.copies[0].calls == 1);
    SEQLIB_CHECK(info.version.text == "2.11" && std::string(info.build->version) == "2.11");
}

void TestEarlierStartSteps()
{
    // The build 2.11 keeps the music's volume at 0x10, the channels of the sound effects at 0x0E, the set at 0x2C and
    // the song's entry at 0x30, and has no rate of sound effects.
    const DriverInfo info = CopyInfo("2.11", "Jan  4 2002");
    const PlayerSettings settings = {.volume = 0x80, .fx_set = 0x08100000, .fx_channels = 4};

    const std::vector<GameStep> steps = StartSteps(info, 0x08200000, settings);

    SEQLIB_REQUIRE(info.build != nullptr);
    SEQLIB_CHECK(StoredParam(steps, 0x10) == 0x80 && StoredParam(steps, 0x0E) == 4 &&
                 StoredParam(steps, 0x2C) == 0x08100000);
    SEQLIB_CHECK(StoredParam(steps, 0x30) == 0x08200000 && StoredParam(steps, 0x38) == 0 &&
                 StoredParam(steps, 0x12) == -1);
    SEQLIB_CHECK(steps.back().address == (0x08001100 | 1));
    SEQLIB_CHECK(Throws<std::invalid_argument>([&]() { StartSteps(info, 0x08200000, {.fx_rate = 8000}); }));
}

void TestEarlierGameSettings()
{
    // A game that raises the music's volume only after a first frame at 0 plays one frame of silence, then the rise by
    // 8. Points of 64 at the volume 8 add 2 to the sums. With four channels of sound effects, the gain 13 << 6 plays
    // them as 1.
    DriverInfo first;
    first.copies.push_back({.routines = {.init = 0x08038080}});
    first.game_copy = 0;
    DriverInfo second;
    second.copies.push_back({.routines = {.init = 0x08010F58}});
    second.game_copy = 0;
    const bool first_found = SetGameSettings("ACQE", first);
    const bool second_found = SetGameSettings("AIAE", second);
    Cart cart = EarlierCart(0x40);
    cart.PutHandlerSong(0, OneChannel({0, 0xB1, 1, 0xFF, 7}));
    const Rom rom = cart.ToRom();

    const std::vector<uint32_t> volumes = RisingVolumes(second.settings);
    const Player silent = EarlierPlayedFor(rom, 1, second.settings);
    const Player rising = EarlierPlayedFor(rom, 2, second.settings);

    SEQLIB_REQUIRE(first_found && second_found && volumes.size() == 33);
    SEQLIB_CHECK(first.settings.channel_volume == 0xC0 && first.settings.fx_channels == 3);
    SEQLIB_CHECK(second.settings.rate == 15769 && second.settings.fx_channels == 4);
    SEQLIB_CHECK(volumes.front() == 0 && volumes[1] == 8 && volumes[31] == 0xF8 && volumes.back() == 0x100);
    SEQLIB_CHECK(silent.State().volume == 0 && silent.Output() == std::vector<int8_t>(kFrame, 0));
    SEQLIB_CHECK(rising.State().volume == 8 && rising.Output() == std::vector<int8_t>(kFrame, 1));
}

void RunTests()
{
    TestVersion();
    TestDetection();
    TestTitleText();
    TestDetectionFailures();
    TestHandlerLayout();
    TestPatternForms();
    TestInstrumentReader();
    TestStepsAndSpeed();
    TestTwoSpeeds();
    TestEnvelopeAndRelease();
    TestNoteOffWithoutSustain();
    TestPerformanceList();
    TestSlidesAndDelay();
    TestWaveEnd();
    TestLoopBothWays();
    TestWindow();
    TestTransposeAndSongVolume();
    TestMixLevels();
    TestHeldOutput();
    TestWaveEndSilence();
    TestOddSampleBits();
    TestEcho();
    TestEchoTooLong();
    TestFindCopies();
    TestStartSteps();
    TestVolumeRise();
    TestSceneSettings();
    TestGameSettings();
    TestEarlierBuilds();
    TestEarlierInstrumentReader();
    TestEarlierMixLevels();
    TestEarlierWaveEnd();
    TestEarlierLoopBothWays();
    TestEarlierStartPastLoop();
    TestEarlierEcho();
    TestEarlierPitchTable();
    TestEarlierCountdowns();
    TestEarlierFindCopies();
    TestEarlierStartSteps();
    TestEarlierGameSettings();
}

} // namespace

int main()
{
    return xsflib::testing::RunTest("gax", RunTests);
}
