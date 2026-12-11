// SPDX-License-Identifier: MIT

// Unit tests for the conversion of the GAX Sound Engine's songs to MIDI files and SoundFonts. They build small
// synthetic cartridges in memory. A test reads no game's ROM.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "ntdlib/held_notes.h"
#include "seqlib/midi/encoder.h"
#include "seqlib/midi/reader.h"
#include "seqlib/sf2/soundfont.h"
#include "xsflib/testing/check.h"
#include "xsflib/testing/near.h"

#include "agb_conversion_test_util.h"
#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/player.h"
#include "agblib/gax/song.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/agb/sf2.h"
#include "agblib/sequence_export/gax/convert.h"
#include "agblib/sequence_export/gax/soundfont.h"
#include "agblib/testing/agb_files.h"
#include "agblib/testing/gax_cart.h"
#include "module_conversion_test_util.h"

namespace
{

using agblib::agb::Rom;
using agblib::gax::DetectDriver;
using agblib::gax::DriverInfo;
using agblib::gax::Instrument;
using agblib::gax::kNoPoint;
using agblib::gax::kPerfJump;
using agblib::gax::kPerfVolume;
using agblib::gax::Layout;
using agblib::gax::PlayerSettings;
using agblib::gax::Song;
using agblib::gax::Version;
using agblib::gax::WaveSettings;
using agblib::sequence_export::agb::ConvertSettings;
using agblib::sequence_export::agb::Looped;
using agblib::sequence_export::agb::Sf2File;
using agblib::sequence_export::agb::SongReport;
using agblib::sequence_export::gax::ConvertSong;
using agblib::sequence_export::gax::ConvertSongFiles;
using agblib::sequence_export::gax::FullScaleLevel;
using agblib::sequence_export::gax::InspectSong;
using agblib::sequence_export::gax::InstrumentSet;
using agblib::sequence_export::gax::PlayedSample;
using agblib::sequence_export::gax::SampleRate;
using agblib::sequence_export::gax::SongFiles;
using agblib::sequence_export::gax::UnrolledWindow;
using agblib::sequence_export::gax::UnrollWindow;
using agblib::testing::agb_files::MidiEvents;
using agblib::testing::agb_files::ReadMidi;
using agblib::testing::agb_files::TempSettings;
using agblib::testing::agb_tests::CheckSongFiles;
using agblib::testing::module_conversion_tests::CountGenerators;
using agblib::testing::module_conversion_tests::SetsLevel;
using namespace agblib::testing::gax_cart;

// The MIDI ticks of a step of a pattern, and of a quarter note at 4 steps a beat.
constexpr uint32_t kRowTicks = 120;
constexpr uint32_t kQuarter = 480;

// The samples of a step of 6 frames.
constexpr uint32_t kRow = 6 * kFrame;

// The keys of the notes 0x31 and 0x3D: note 0x32 plays a wave at the rate of its SoundFont sample, on key 60.
constexpr int kNoteKey = 59;
constexpr int kOctaveUpKey = 71;

DriverInfo Detect(const Rom& rom)
{
    DriverInfo info;
    std::string error;
    SEQLIB_CHECK(DetectDriver(rom, info, error));

    return info;
}

// A cartridge whose instrument 1 loops wave 1 at the full level, with `song` as its song 0.
Rom OneInstrumentRom(const TestSong& song)
{
    Cart cart;
    cart.PutInstrument(1, OneRowInstrument(1, 0xFF, true));
    cart.PutSong(0, song);

    return cart.ToRom();
}

bool Near(double a, double b)
{
    return xsflib::testing::Near(a, b, 0.001);
}

// Returns the seconds from a song's start to the end of a sound whose last change comes in frame `frame`, from 0: the
// hold of ntdlib::kHoldSeconds in whole frames.
double HoldSeconds(uint32_t frame)
{
    const double hold = std::round(ntdlib::kHoldSeconds * kRate / kFrame);
    return (frame + hold) * kFrame / kRate;
}

// Returns true if `events` set controller `controller` to `value`.
bool SetsController(const std::vector<seqlib::midi::Event>& events, uint8_t controller, uint8_t value)
{
    const auto sets = [&](const seqlib::midi::Event& e)
    {
        return e.bytes[1] == controller && e.bytes[2] == value;
    };

    return std::any_of(events.begin(), events.end(), sets);
}

// Returns true if `events` set controller 11 to `value`.
bool SetsExpression(const std::vector<seqlib::midi::Event>& events, uint8_t value)
{
    return SetsController(events, 11, value);
}

// A song converts to a MIDI file with a track for each channel that plays notes. A step lasts 120 MIDI ticks, and 4
// steps of 6 frames make a quarter note. A note lasts from the frame that starts its wave to the frame after the
// wave's last. Controller 11 sets the mixer's volume, where 0x100 is full scale. The loop from the first step is
// marked, and the file plays it twice.
void TestConversion()
{
    // Channel 1: a looped wave at steps 0 and 4, an octave apart. Channel 2: a wave that plays once, at step 2. Its
    // 1024 points end in the wave's 8th frame: frame 19 of the song, and the 2nd of step 3.
    Cart cart;
    cart.PutInstrument(1, OneRowInstrument(1, 0xFF, true));
    cart.PutInstrument(2, OneRowInstrument(2, 0x80, false));
    cart.PutSong(0, PatternSong({{0, 0xB1, 1, 0xFF, 3, 0xBD, 1, 0xFF, 11}, {0, 0xFF, 2, 0xB1, 2, 0xFF, 13}}));
    const Rom rom = cart.ToRom();
    const DriverInfo info = Detect(rom);

    const SongReport report = ConvertSong(rom, info, 0, TempSettings("gax_conversion"), nullptr);
    const MidiEvents midi = ReadMidi(report.midi_path);
    const std::vector<seqlib::midi::Note> notes = seqlib::midi::Notes(midi);
    const std::vector<seqlib::midi::Text> markers = seqlib::midi::Markers(midi);
    const std::vector<seqlib::midi::Tempo> tempos = seqlib::midi::Tempos(midi);

    SEQLIB_REQUIRE(report.ok && !report.silent && report.tracks == 2);
    SEQLIB_REQUIRE(midi.tracks.size() == 3 && notes.size() == 6);
    SEQLIB_CHECK_EQ(midi.division, kQuarter);
    SEQLIB_CHECK(notes[0].track == 1 && notes[0].channel == 0 && notes[0].key == kNoteKey && notes[0].velocity == 127);
    SEQLIB_CHECK(notes[0].on == 0 && notes[0].off == 4 * kRowTicks);
    SEQLIB_CHECK(notes[1].key == kOctaveUpKey && notes[1].on == 4 * kRowTicks && notes[1].off == 16 * kRowTicks);
    SEQLIB_CHECK(notes[2].key == kNoteKey && notes[2].on == 16 * kRowTicks && notes[3].off == 32 * kRowTicks);
    SEQLIB_CHECK(notes[4].track == 2 && notes[4].channel == 1 && notes[4].key == kNoteKey);
    SEQLIB_CHECK(notes[4].on == 2 * kRowTicks && notes[4].off == 3 * kRowTicks + 40);
    SEQLIB_CHECK(notes[5].on == 18 * kRowTicks && notes[5].off == 19 * kRowTicks + 40);
    SEQLIB_REQUIRE(markers.size() == 2);
    SEQLIB_CHECK(markers[0].text == "loopStart" && markers[0].tick == 0);
    SEQLIB_CHECK(markers[1].text == "loopEnd" && markers[1].tick == 16 * kRowTicks);
    SEQLIB_CHECK_EQ(midi.tracks[0].end_tick, uint64_t(32 * kRowTicks));

    // A quarter note lasts 4 steps of 1584 samples at 15769 Hz.
    SEQLIB_REQUIRE(tempos.size() == 1);
    SEQLIB_CHECK_EQ(tempos[0].micros_per_quarter, 401801u);

    // The mixer's volumes 251 and 124 of 256: controller 11 at the value whose gain is nearest each share in decibels.
    SEQLIB_CHECK(SetsExpression(midi.Find(0xB0), 126) && SetsExpression(midi.Find(0xB1), 89));
    SEQLIB_CHECK(midi.Find(0xE0).empty() && midi.Find(0xE1).empty());
    SEQLIB_CHECK(Near(report.seconds, double(32 * kRow) / kRate));
    SEQLIB_CHECK(report.loop_start == 0 && Near(report.loop_end, double(16 * kRow) / kRate));
    SEQLIB_CHECK_EQ(report.address, Cart::SongAddress(0));
}

// The fine tune of a wave is part of the rate of its SoundFont sample. Its notes therefore have no bend. A slide
// bends its note at each frame.
void TestTuningAndSlide()
{
    Cart cart;
    Instrument tuned = OneRowInstrument(1, 0xFF, true);
    tuned.settings[0].fine_tune = 16;
    cart.PutInstrument(1, tuned);
    cart.PutInstrument(2, OneRowInstrument(2, 0xFF, true));
    cart.PutSong(0, PatternSong({{0, 0xB1, 1, 0xFF, 15}, {0, 0x31, 2, 1, 8, 0xFF, 15}}));
    const Rom rom = cart.ToRom();

    const SongReport report = ConvertSong(rom, Detect(rom), 0, TempSettings("gax_tuning"), nullptr);
    const MidiEvents midi = ReadMidi(report.midi_path);
    const std::vector<seqlib::midi::Note> notes = seqlib::midi::Notes(midi);
    const std::vector<seqlib::midi::Bend> bends = seqlib::midi::Bends(midi);

    SEQLIB_REQUIRE(report.ok && notes.size() == 4);
    SEQLIB_CHECK(notes[0].key == kNoteKey && notes[2].key == kNoteKey);
    SEQLIB_CHECK(midi.Find(0xE0).empty());
    SEQLIB_REQUIRE(bends.size() >= 6);
    SEQLIB_CHECK(bends[0].channel == 1 && bends[1].value > 8192 && bends[2].value > bends[1].value);
    SEQLIB_CHECK_EQ(SampleRate(0), 8372u);
    SEQLIB_CHECK_EQ(SampleRate(16), 8617u);
}

// A song whose last place is its restart plays its first place once. The loop is the restart's pattern.
void TestRestart()
{
    TestSong song = PatternSong({{0, 0xB1, 1, 0xFF, 15}});
    song.tables[0].push_back({0x100, 0});
    song.patterns.push_back({0x100, {0, 0xBD, 1, 0xFF, 15}});
    song.restart = 1;
    const Rom rom = OneInstrumentRom(song);

    const SongReport report = ConvertSong(rom, Detect(rom), 0, TempSettings("gax_restart"), nullptr);
    const MidiEvents midi = ReadMidi(report.midi_path);
    const std::vector<seqlib::midi::Note> notes = seqlib::midi::Notes(midi);
    const std::vector<seqlib::midi::Text> markers = seqlib::midi::Markers(midi);

    SEQLIB_REQUIRE(report.ok && notes.size() == 3 && markers.size() == 2);
    SEQLIB_CHECK(notes[0].key == kNoteKey && notes[0].on == 0 && notes[0].off == 16 * kRowTicks);
    SEQLIB_CHECK(notes[1].key == kOctaveUpKey && notes[1].on == 16 * kRowTicks && notes[1].off == 32 * kRowTicks);
    SEQLIB_CHECK(notes[2].key == kOctaveUpKey && notes[2].on == 32 * kRowTicks && notes[2].off == 48 * kRowTicks);
    SEQLIB_CHECK(markers[0].tick == 16 * kRowTicks && markers[1].tick == 32 * kRowTicks);
    SEQLIB_CHECK(Near(report.loop_start, double(16 * kRow) / kRate) && Near(report.seconds, double(48 * kRow) / kRate));
}

// A speed that a pattern sets at its last step is in force when the song starts again. The song comes back to that
// step at the same speed one pass later, and the marked loop starts there.
void TestSpeedIntoLoop()
{
    // 15 steps of 6 frames, then a step that sets 3 frames a step.
    const Rom rom = OneInstrumentRom(PatternSong({{0, 0xB1, 1, 0xFF, 14, 0xFA, 0x0F, 3}}));

    const SongReport report = ConvertSong(rom, Detect(rom), 0, TempSettings("gax_speed"), nullptr);
    const MidiEvents midi = ReadMidi(report.midi_path);
    const std::vector<seqlib::midi::Text> markers = seqlib::midi::Markers(midi);
    const std::vector<seqlib::midi::Tempo> tempos = seqlib::midi::Tempos(midi);

    SEQLIB_REQUIRE(report.ok && markers.size() == 2 && tempos.size() == 2);
    SEQLIB_CHECK(markers[0].tick == 15 * kRowTicks && markers[1].tick == 31 * kRowTicks);
    SEQLIB_CHECK_EQ(midi.tracks[0].end_tick, uint64_t(47 * kRowTicks));
    SEQLIB_CHECK(tempos[0].tick == 0 && tempos[1].tick == 15 * kRowTicks);
    SEQLIB_CHECK(tempos[0].micros_per_quarter == 2 * tempos[1].micros_per_quarter ||
                 tempos[0].micros_per_quarter == 2 * tempos[1].micros_per_quarter - 1);
    SEQLIB_CHECK(Near(report.seconds, double((15 * 6 + 32 * 3) * kFrame) / kRate));
    SEQLIB_CHECK(Near(report.loop_start, double(15 * 6 * kFrame) / kRate));
}

// A speed of 0 stops a song's steps. The song has no loop and ends with the frame after its last sound.
void TestStoppedSong()
{
    // A wave that plays once from step 0, and the speed 0 at step 1. The wave ends in its 8th frame.
    Cart cart;
    cart.PutInstrument(1, OneRowInstrument(1, 0xFF, false));
    cart.PutSong(0, PatternSong({{0, 0xB1, 1, 0xFA, 0x0F, 0, 0xFF, 14}}));
    const Rom rom = cart.ToRom();

    const SongReport report = ConvertSong(rom, Detect(rom), 0, TempSettings("gax_stopped"), nullptr);
    const MidiEvents midi = ReadMidi(report.midi_path);
    const std::vector<seqlib::midi::Note> notes = seqlib::midi::Notes(midi);

    SEQLIB_REQUIRE(report.ok && notes.size() == 1);
    SEQLIB_CHECK(seqlib::midi::Markers(midi).empty() && report.loop_start < 0);
    SEQLIB_CHECK(notes[0].on == 0 && notes[0].off == 2 * kRowTicks);
    SEQLIB_CHECK(Near(report.seconds, double(8 * kFrame) / kRate));
}

// A sound that holds after the speed 0 stops the steps ends ntdlib::kHoldSeconds after its last change: here the frame
// in which the envelope reaches its sustain point, at 0x80 from 0xFF over 200 frames. The slope's rounding reaches the
// level a frame or two early.
void TestHeldSound()
{
    Cart cart;
    Instrument instrument = OneRowInstrument(1, 0xFF, true);
    instrument.envelope = {1, kNoPoint, kNoPoint, {{0, 0, 0xFF}, {200, -163, 0x80}}};
    cart.PutInstrument(1, instrument);
    cart.PutSong(0, PatternSong({{0, 0xB1, 1, 0xFA, 0x0F, 0, 0xFF, 14}}));
    const Rom rom = cart.ToRom();

    const SongReport report = InspectSong(rom, Detect(rom), 0, {});

    SEQLIB_REQUIRE(report.ok);
    SEQLIB_CHECK(report.loop_start < 0);
    SEQLIB_CHECK(xsflib::testing::Near(report.seconds, HoldSeconds(200), 3.0 * kFrame / kRate));
}

// A sound that keeps moving after the speed 0 stops the steps still ends ntdlib::kHoldSeconds after the last change
// that its notes make: a vibrato, the loop of an envelope and the loop of a performance list repeat without end, and
// they don't count. Here the note at step 0 is the last change.
void TestHeldMovingSound()
{
    const std::vector<uint8_t> pattern = {0, 0xB1, 1, 0xFA, 0x0F, 0, 0xFF, 14};
    Instrument vibrato = OneRowInstrument(1, 0xFF, true);
    vibrato.vibrato_depth = 0x40;
    vibrato.vibrato_speed = 4;
    Instrument envelope = OneRowInstrument(1, 0xFF, true);
    envelope.envelope = {kNoPoint, 0, 2, {{0, 0, 0xFF}, {8, -4064, 0x80}, {16, 4064, 0xFF}}};
    Instrument list = OneRowInstrument(1, 0xFF, true);
    list.perf = {{2, false, 1, {kPerfVolume, 0}, {0xFF, 0}}, {0, false, 0, {kPerfVolume, kPerfJump}, {0x80, 0}}};

    for (const Instrument& instrument : {vibrato, envelope, list})
    {
        Cart cart;
        cart.PutInstrument(1, instrument);
        cart.PutSong(0, PatternSong({pattern}));
        const Rom rom = cart.ToRom();

        const SongReport report = InspectSong(rom, Detect(rom), 0, {});

        SEQLIB_REQUIRE(report.ok);
        SEQLIB_CHECK(report.loop_start < 0);
        SEQLIB_CHECK(xsflib::testing::Near(report.seconds, HoldSeconds(0), 3.0 * kFrame / kRate));
    }
}

// A step too slow for a tempo event gets more MIDI ticks, and the file lasts as long as the song. Here the song's last
// row lasts one frame, and a quarter note spans many rows.
void TestSlowSteps()
{
    // A looped wave from step 0, 105 frames a step from step 1 and the speed 0 at step 2. The wave then sounds until
    // the song ends, 10 seconds after its start, the last change.
    const Rom rom = OneInstrumentRom(PatternSong({{0, 0xB1, 1, 0xFA, 0x0F, 105, 0xFA, 0x0F, 0, 0xFF, 13}}));

    const SongReport report = ConvertSong(rom, Detect(rom), 0, TempSettings("gax_slow"), nullptr);
    const MidiEvents midi = ReadMidi(report.midi_path);
    const std::vector<seqlib::midi::Tempo> tempos = seqlib::midi::Tempos(midi);

    SEQLIB_REQUIRE(report.ok && !tempos.empty() && tempos.front().tick == 0);
    SEQLIB_CHECK(Near(report.seconds, HoldSeconds(0)));
    double seconds = 0;
    for (size_t i = 0; i < tempos.size(); i++)
    {
        SEQLIB_CHECK(tempos[i].micros_per_quarter < seqlib::midi::meta::kMaxMicrosPerQuarter);
        const uint64_t end = i + 1 < tempos.size() ? tempos[i + 1].tick : midi.tracks[0].end_tick;
        seconds += double(end - tempos[i].tick) / midi.division * tempos[i].micros_per_quarter / 1e6;
    }

    SEQLIB_CHECK(xsflib::testing::Near(seconds, report.seconds, 0.001));
}

// The SoundFont has a sample for each wave with its loop and its fine tune. A loop that plays forwards and backwards
// is written out both ways, without a second copy of either end point. A note's start point is its zone's start
// offset.
void TestSoundfont()
{
    Cart cart;
    cart.Image().Put8(Cart::WavePoints(2) + 0x100, 0xA0);
    cart.Image().Put8(Cart::WavePoints(2) + 0x101, 0x90);
    cart.Image().Put8(Cart::WavePoints(2) + 0x1FE, 0xC0);
    cart.Image().Put8(Cart::WavePoints(2) + 0x1FF, 0xFF);
    const Rom rom = cart.ToRom();
    const PlayedSample once = {.points = Cart::WavePoints(1), .size = kWavePoints, .rate = SampleRate(0)};
    const PlayedSample both_ways = {.points = Cart::WavePoints(2),
                                    .size = kWavePoints,
                                    .loop_start = 0x100,
                                    .loop_end = 0x200,
                                    .ping_pong = true,
                                    .fine_tune = 16,
                                    .rate = SampleRate(16),
                                    .offset = 0x40};
    PlayedSample later = both_ways;
    later.offset = 0x80;
    InstrumentSet set;

    const int first = set.Program(once, 1);
    const int second = set.Program(both_ways, 2);
    const int third = set.Program(later, 2);
    const int again = set.Program(once, 1);
    const Sf2File file = set.Build(rom);

    SEQLIB_CHECK(first == 0 && second == 1 && third == 2 && again == 0);
    SEQLIB_REQUIRE(file.samples.size() == 2 && file.presets.size() == 3 && file.instruments.size() == 3);
    const seqlib::sf2::Sample& plain = file.samples[0];
    const seqlib::sf2::Sample& looped = file.samples[1];
    SEQLIB_CHECK(plain.data.size() == kWavePoints && !Looped(plain) && plain.sample_rate == 8372);
    SEQLIB_CHECK(plain.data[0] == -32768 && plain.original_key == 60);
    SEQLIB_CHECK(looped.sample_rate == 8617 && looped.loop_start == 0x100 && looped.loop_end == 0x2FE);
    SEQLIB_REQUIRE(looped.data.size() == 0x2FE + seqlib::sf2::kLoopPadding);
    SEQLIB_CHECK(looped.data[0x100] == 0x2000 && looped.data[0x1FF] == 0x7F00);
    SEQLIB_CHECK(looped.data[0x200] == 0x4000 && looped.data[0x2FD] == 0x1000 && looped.data[0x2FE] == 0x2000);
}

// A wave's size comes from the ROM. A sample stops at the ROM's end, however large the size, and a loop past the end
// doesn't loop.
void TestWaveAtRomEnd()
{
    const Rom rom = Cart().ToRom();
    const PlayedSample huge = {.points = rom.End() - 16, .size = 0xFFFFFFF0, .rate = SampleRate(0)};
    PlayedSample looped_past = huge;
    looped_past.loop_start = 8;
    looped_past.loop_end = 0x1000;
    InstrumentSet set;

    set.Program(huge, 1);
    set.Program(looped_past, 2);
    const Sf2File file = set.Build(rom);

    SEQLIB_REQUIRE(file.samples.size() == 2);
    SEQLIB_CHECK(file.samples[0].data.size() == 16 && !Looped(file.samples[0]));
    SEQLIB_CHECK(file.samples[1].data.size() == 16 && !Looped(file.samples[1]));
}

// A window of 4 points that moves 2 points a frame in a loop of 16 points goes to the loop's end and back in 12
// frames, and comes back to its first frame's place and way after them. At one point a sample and 4 samples a frame,
// each frame plays the 4 points of its window. A note shorter than the cycle gets its points without a loop, and a
// longer one loops over the cycle.
void TestWindowUnroll()
{
    WaveSettings settings;
    settings.modulate = true;
    settings.loop_end = 16;
    settings.window = 4;
    settings.window_step = 2;
    settings.window_frames = 1;
    const uint32_t step = 1u << agblib::gax::kPlaceShift;
    const std::vector<uint32_t> firsts = {2, 4, 6, 8, 10, 12, 10, 8, 6, 4, 2, 0};

    const UnrolledWindow short_note = UnrollWindow(settings, step, 4, 20);
    const UnrolledWindow long_note = UnrollWindow(settings, step, 4, 100);
    WaveSettings still = settings;
    still.window_frames = 0;
    const UnrolledWindow none = UnrollWindow(still, step, 4, 100);

    SEQLIB_REQUIRE(short_note.places.size() == 20 && !short_note.loops);
    SEQLIB_CHECK(short_note.places[0] == 2 && short_note.places[3] == 5 && short_note.places[4] == 4);
    SEQLIB_CHECK(short_note.places[19] == 13);
    SEQLIB_REQUIRE(long_note.places.size() == 48 && long_note.loops && long_note.loop_start == 0);
    for (size_t frame = 0; frame < firsts.size(); frame++)
    {
        for (uint32_t point = 0; point < 4; point++)
        {
            SEQLIB_CHECK_EQ(long_note.places[frame * 4 + point], firsts[frame] + point);
        }
    }

    SEQLIB_CHECK(none.places.empty());
}

// A wave whose window moves converts to a sample for each pitch that starts a note, and the report lists the notes
// among its approximations.
void TestWindowSong()
{
    // Channel 1 plays the window's instrument at two pitches, an octave apart, and again at the first.
    Cart cart;
    std::vector<uint8_t> points(kWavePoints);
    for (uint32_t i = 0; i < kWavePoints; i++)
    {
        points[i] = uint8_t(i);
    }

    cart.PutPoints(1, points);
    Instrument moving = OneRowInstrument(1, 0xFF, true);
    moving.settings[0].modulate = true;
    moving.settings[0].window = 0x40;
    moving.settings[0].window_step = 0x10;
    moving.settings[0].window_frames = 2;
    cart.PutInstrument(1, moving);
    cart.PutSong(0, PatternSong({{0, 0xB1, 1, 0xFF, 3, 0xBD, 1, 0xFF, 3, 0xB1, 1, 0xFF, 6}}));
    const Rom rom = cart.ToRom();

    InstrumentSet set;

    const SongReport report = ConvertSong(rom, Detect(rom), 0, TempSettings("gax_window"), &set);
    const std::vector<seqlib::midi::Note> notes = seqlib::midi::Notes(ReadMidi(report.midi_path));
    const Sf2File file = set.Build(rom);

    SEQLIB_REQUIRE(report.ok && notes.size() >= 3);
    SEQLIB_CHECK(notes[0].key == kNoteKey && notes[1].key == kOctaveUpKey && notes[2].key == kNoteKey);
    SEQLIB_CHECK_EQ(file.samples.size(), size_t(2));
    SEQLIB_REQUIRE(report.approximations.size() == 1);
    SEQLIB_CHECK(report.approximations.begin()->first.find("moving window") != std::string::npos);
}

// A looped wave that starts past its loop's end plays a few points from there, then its loop: the mixer goes back by
// the loop's length after each point that it reads past the end. The note's zone starts inside the loop.
void TestStartPastLoop()
{
    Cart cart;
    Instrument late = OneRowInstrument(1, 0xFF, true);
    late.settings[0].loop_start = 0x100;
    late.settings[0].loop_end = 0x110;
    late.settings[0].start = 0x200;
    cart.PutInstrument(1, late);
    cart.PutSong(0, PatternSong({{0, 0xB1, 1, 0xFF, 15}}));
    const Rom rom = cart.ToRom();
    InstrumentSet set;

    const SongReport report = ConvertSong(rom, Detect(rom), 0, TempSettings("gax_past_loop"), &set);
    const Sf2File file = set.Build(rom);

    SEQLIB_REQUIRE(report.ok && file.samples.size() == 1);
    SEQLIB_CHECK_EQ(file.samples[0].loop_start, 0x100u);
    std::vector<uint32_t> starts;
    for (const auto& instrument : file.instruments)
    {
        for (const auto& zone : instrument.zones)
        {
            for (const auto& g : zone.generators)
            {
                if (g.oper == seqlib::sf2::kStartAddrsOffset)
                {
                    starts.push_back(g.amount);
                }
            }
        }
    }

    SEQLIB_REQUIRE(starts.size() == 1);
    SEQLIB_CHECK(starts[0] >= 0x100 && starts[0] < 0x110);
}

// A song of the build 2.11. Its mixer reads signed points, and the SoundFont's sample takes them as they are. The
// output stage's gain sets the levels: two channels play at 640 of 1024. A looped wave that starts past its loop's end
// starts inside the loop: the mixer takes the place back by whole loops before it reads a point, from 0x205 to 0x105 in
// a loop of 16 points from 0x100.
void TestEarlierSong()
{
    Cart cart(kEarlierVersion);
    cart.PutPitchTable();
    cart.Image().Put8(Cart::WavePoints(1) + 0x100, 0x40);
    cart.Image().Put8(Cart::WavePoints(1) + 0x101, 0xC0);
    Instrument late = OneRowInstrument(1, 0xFF, true);
    late.settings[0].loop_start = 0x100;
    late.settings[0].loop_end = 0x110;
    late.settings[0].start = 0x205;
    cart.PutInstrument(1, late, Layout::kHandlers);
    TestSong song = PatternSong({{0, 0xB1, 1, 0xFF, 15}, {0, 0xB1, 1, 0xFF, 15}});
    cart.PutHandlerSong(0, song);
    const Rom rom = cart.ToRom();
    const DriverInfo info = Detect(rom);
    InstrumentSet set;

    const SongReport report = ConvertSong(rom, info, 0, TempSettings("gax_earlier"), &set);
    const MidiEvents midi = ReadMidi(report.midi_path);
    const Sf2File file = set.Build(rom);

    SEQLIB_REQUIRE(report.ok && !report.silent && report.tracks == 2 && file.samples.size() == 1);
    SEQLIB_CHECK(report.approximations.empty() && report.warnings.empty());
    const seqlib::sf2::Sample& sample = file.samples[0];
    SEQLIB_REQUIRE(sample.data.size() > 0x101);
    SEQLIB_CHECK(sample.data[0x100] == 0x4000 && sample.data[0x101] == -0x4000 && sample.data[0] == 0);
    SEQLIB_CHECK_EQ(CountGenerators(file, seqlib::sf2::kStartAddrsOffset, 0x105), 1);
    SEQLIB_CHECK(SetsLevel(midi, 0, 80) && SetsLevel(midi, 1, 80));
    SEQLIB_CHECK(seqlib::midi::Notes(midi).at(0).key == kNoteKey);
}

// The top level of a song of a build before 3.0 counts the output stage's gain. The envelope at full plays as 0x100,
// and the factors at full count as 1. One channel plays at the gain 1024 of 1024, two at 640, and one with three
// channels of sound effects at 768.
void TestEarlierLevels()
{
    Version version;
    version.text = "2.11";
    version.date = "Jan  4 2002";
    const agblib::gax::Build* build = agblib::gax::FindBuild(version);
    Song one;
    one.channels = 1;
    one.volume = 0x200;
    Song two = one;
    two.channels = 2;
    const PlayerSettings with_fx = {.fx_set = 0x08100000, .fx_channels = 3};
    const PlayerSettings quieter = {.channel_volume = 0xC0};

    const double one_level = FullScaleLevel(one, {}, build);
    const double two_level = FullScaleLevel(two, {}, build);
    const double fx_level = FullScaleLevel(one, with_fx, build);
    const double quieter_level = FullScaleLevel(one, quieter, build);

    SEQLIB_REQUIRE(build != nullptr);
    SEQLIB_CHECK(Near(one_level, 512) && Near(two_level, 320) && Near(fx_level, 384) && Near(quieter_level, 384));
    SEQLIB_CHECK(Near(FullScaleLevel(one, {}), 502));
}

// A loud song of the build 2.11: signed points of -112 at the song's volume 0x200 sum to -224, which the output stage
// holds to -128. The report names the song's volume and the output stage's gain for the level constant, 6.02 dB, and
// lists the held samples. Every sample from the note's first frame is held.
void TestEarlierLoudSong()
{
    Cart cart(kEarlierVersion);
    cart.PutPitchTable();
    cart.PutPoints(1, std::vector<uint8_t>(kWavePoints, 0x90));
    cart.PutInstrument(1, OneRowInstrument(1, 0xFF, true), Layout::kHandlers);
    TestSong song = PatternSong({{0, 0xB1, 1, 0xFF, 15}});
    song.volume = 0x200;
    cart.PutHandlerSong(0, song);
    const Rom rom = cart.ToRom();

    const SongReport report = ConvertSong(rom, Detect(rom), 0, TempSettings("gax_earlier_loud"), nullptr);

    SEQLIB_REQUIRE(report.ok && report.approximations.size() == 2);
    const auto level = report.approximations.begin();
    const auto held = std::next(level);
    SEQLIB_CHECK(
        level->first.starts_with("every level 6.02 dB below the game's: the song's volume and the output "
                                 "stage's gain play"));
    SEQLIB_CHECK(held->first.starts_with("the game's output stage holds ") &&
                 held->first.ends_with("to a byte: the files play them unclipped"));
    SEQLIB_CHECK(level->second == 2 && held->second == 2);
}

// A song whose first channel plays into the echo of the build 3.01: one tap of 1 ms at 8/16. The first channel sends
// 8 * 8 = 64 to CC91, and the second channel, which plays after the echo, sends 0. The file starts with Reverb Type and
// Reverb Time: the echo falls by 60 dB in 10 repeats of 1 ms, under MIDI's 0.37 s, which the message's value 0 stands
// for. The report names the echo as a reverb and the short time, each with the first channel's 2 notes. The echo's
// buffer keeps 16-bit sums, and the report names no cut of the tail. The test's waves have points of 0, the lowest of
// an unsigned point. The output stage takes the bias of the two channels and the echo off the sums, holds them, and the
// report lists the held samples too.
void TestEchoSong()
{
    Cart cart("3.01 (Sep 13 2002)", 4, agblib::gax::Silence::kFirstWave);
    cart.PutInstrument(1, OneRowInstrument(1, 0xFF, true));
    TestSong song = PatternSong({{0, 0xB1, 1, 0xFF, 15}, {0, 0xB1, 1, 0xFF, 15}});
    SetShortEcho(song);
    cart.PutSong(0, song);
    const Rom rom = cart.ToRom();
    const DriverInfo info = Detect(rom);
    const agblib::gax::Player player(rom, info.songs[0], {}, &info.PlayerBuild());
    const std::optional<agblib::gax::EchoSettings> echo = player.Echo();

    const SongFiles files = ConvertSongFiles(rom, info, 0, TempSettings("gax_echo"));

    SEQLIB_REQUIRE(echo && echo->channels == 1 && echo->delays[0] != 0);
    const std::optional<double> seconds = agblib::sequence_export::gax::EchoSeconds(*echo, player.Rate().rate);
    const SongReport& report = files.report;
    SEQLIB_REQUIRE(report.ok && report.approximations.size() == 3);
    const seqlib::midi::File midi = seqlib::midi::Read(files.midi);
    SEQLIB_CHECK(agblib::sequence_export::gax::EchoSend(*echo) == 64);
    SEQLIB_CHECK(SetsController(midi.Find(0xB0), 91, 64) && SetsController(midi.Find(0xB1), 91, 0));
    SEQLIB_CHECK(seconds && *seconds < 0.37);
    SEQLIB_CHECK(midi.Find(0xF0).size() == 2);
    SEQLIB_CHECK(report.approximations.count(
                     "the echo of channel 1 as CC91, the synth's reverb, with the decay of the repeats") == 1);
    for (const auto& [what, notes] : report.approximations)
    {
        SEQLIB_CHECK(what.starts_with("the game's output stage holds") || notes == 2);
        SEQLIB_CHECK(what.find("8-bit rounding") == std::string::npos);
    }
}

// A song whose volume plays a voice above unity gain converts with every level lower by one constant: the voice at its
// loudest plays at full scale. The report gives the constant among its approximations, and the song's name and author.
// The wave's points of 0 at the volume 502 sum to 0, less the bias of 502 * 16 = 8032, which the output stage holds to
// -0xFE1: the report lists the held samples too.
void TestLoudSong()
{
    TestSong song = PatternSong({{0, 0xB1, 1, 0xFF, 15}});
    song.volume = 0x200;
    const Rom rom = OneInstrumentRom(song);
    const DriverInfo info = Detect(rom);
    Song unity = info.songs[0];
    unity.volume = 0x100;
    Song louder = info.songs[0];
    louder.volume = 0x400;
    PlayerSettings half;
    half.volume = 0x80;
    const PlayerSettings half_channels = {.channel_volume = 0x80};

    const SongReport report = ConvertSong(rom, info, 0, TempSettings("gax_loud"), nullptr);
    const MidiEvents midi = ReadMidi(report.midi_path);

    // The driver's levels: 255 for each of the envelope, the volumes of the list, the step and the channel, and the
    // music volume, then the song's 512, each product's high bits. At the song's volume 0x400, the channels' level 0x80
    // halves the top level: 126 after the channel, then 125 and 500.
    SEQLIB_CHECK(Near(FullScaleLevel(info.songs[0], {}), 502) && Near(FullScaleLevel(unity, {}), 256));
    SEQLIB_CHECK(Near(FullScaleLevel(info.songs[0], half), 256));
    SEQLIB_CHECK(Near(FullScaleLevel(louder, {}), 1004) && Near(FullScaleLevel(louder, half_channels), 500));
    SEQLIB_REQUIRE(report.ok && report.approximations.size() == 2);
    SEQLIB_CHECK(report.approximations.begin()->first.find("5.85 dB") != std::string::npos);
    SEQLIB_CHECK_EQ(report.approximations.begin()->second, 2u);
    SEQLIB_CHECK(std::next(report.approximations.begin())->first.starts_with("the game's output stage holds"));
    SEQLIB_CHECK(SetsExpression(midi.Find(0xB0), 127));
    SEQLIB_CHECK(report.title == "Test" && report.author == "Nobody");
}

// A game's rise of the music's volume after init plays in the notes' expression: a step a frame after the note's start,
// from 0x10 of the level up to the level of a song without a rise.
void TestVolumeRise()
{
    const Rom rom = OneInstrumentRom(PatternSong({{0, 0xB1, 1, 0xFF, 15}}));
    DriverInfo info = Detect(rom);
    DriverInfo rising = info;
    rising.settings.volume_rise = 0x10;

    const SongReport report = ConvertSong(rom, info, 0, TempSettings("gax_steady"), nullptr);
    const std::vector<seqlib::midi::Event> steady = ReadMidi(report.midi_path).Find(0xB0);
    const SongReport rising_report = ConvertSong(rom, rising, 0, TempSettings("gax_rising"), nullptr);
    const std::vector<seqlib::midi::Event> rise = ReadMidi(rising_report.midi_path).Find(0xB0);

    const auto expressions = [](const std::vector<seqlib::midi::Event>& events)
    {
        std::vector<uint8_t> values;
        for (const seqlib::midi::Event& e : events)
        {
            if (e.bytes[1] == 11)
            {
                values.push_back(e.bytes[2]);
            }
        }

        return values;
    };
    const std::vector<uint8_t> steady_values = expressions(steady);
    const std::vector<uint8_t> rise_values = expressions(rise);

    SEQLIB_REQUIRE(report.ok && rising_report.ok && steady_values.size() == 2 && rise_values.size() >= 17);
    SEQLIB_CHECK(rise_values[1] < steady_values[1] / 2 && rise_values[15] < steady_values[1]);
    SEQLIB_CHECK(std::is_sorted(rise_values.begin(), rise_values.end()) && rise_values[16] == steady_values[1]);
}

// The loop of a song with a rise of the music's volume starts at the first step after the rise. The first pass plays
// the rise, and the loop from there plays as the later passes do. Here the rise lasts 16 frames, and the loop starts
// at step 3, the first that starts after them.
void TestRiseLoop()
{
    const Rom rom = OneInstrumentRom(PatternSong({{0, 0xB1, 1, 0xFF, 15}}));
    DriverInfo rising = Detect(rom);
    rising.settings.volume_rise = 0x10;

    const SongReport report = ConvertSong(rom, rising, 0, TempSettings("gax_rise_loop"), nullptr);
    const std::vector<seqlib::midi::Text> markers = seqlib::midi::Markers(ReadMidi(report.midi_path));

    SEQLIB_REQUIRE(report.ok && markers.size() == 2);
    SEQLIB_CHECK(markers[0].tick == 3 * kRowTicks && markers[1].tick == 19 * kRowTicks);
    SEQLIB_CHECK(Near(report.loop_start, double(3 * kRow) / kRate));
    SEQLIB_CHECK(Near(report.seconds, double((3 + 2 * 16) * kRow) / kRate));
}

// ConvertSongFiles() returns the bytes of the files that ConvertSong() writes. A song whose chosen tracks play no note
// is silent, a song that the game doesn't have returns a report that isn't ok, and so does a song of a build whose
// player has no model.
void TestSongFiles()
{
    const Rom rom = OneInstrumentRom(PatternSong({{0, 0xB1, 1, 0xFF, 15}}));
    const DriverInfo info = Detect(rom);
    DriverInfo early = info;
    early.version.minor = 0;
    early.version.text = "3.0";
    const ConvertSettings opt = TempSettings("gax_song_files");

    const SongFiles unmodelled = ConvertSongFiles(rom, early, 0, opt);

    CheckSongFiles<&ConvertSong, &ConvertSongFiles, &InspectSong>(rom, info, 1, opt);
    SEQLIB_CHECK(!unmodelled.report.ok && unmodelled.report.warnings.size() == 1 && unmodelled.midi.empty());
}

void RunTests()
{
    TestConversion();
    TestTuningAndSlide();
    TestRestart();
    TestSpeedIntoLoop();
    TestStoppedSong();
    TestHeldSound();
    TestHeldMovingSound();
    TestSlowSteps();
    TestSoundfont();
    TestWaveAtRomEnd();
    TestWindowUnroll();
    TestWindowSong();
    TestStartPastLoop();
    TestEarlierSong();
    TestEarlierLevels();
    TestEarlierLoudSong();
    TestEchoSong();
    TestLoudSong();
    TestVolumeRise();
    TestRiseLoop();
    TestSongFiles();
}

} // namespace

int main()
{
    return xsflib::testing::RunTest("gax_conversion", RunTests);
}
