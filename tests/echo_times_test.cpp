// SPDX-License-Identifier: MIT

// Tests of the reverb times of the GBA drivers' echoes: the time of each echo's float form on an impulse, at the
// parameters of the games that the conversions meet, and the General MIDI 2 messages and approximations of a file.
// The values follow the arithmetic of each driver's enhanced mode. Each driver's echo is a feedback line whose repeats
// fall by a fixed step, and the expected times follow from that step where the line has one repeat a pass.

#include "agblib/sequence_export/agb/echo_times.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "seqlib/midi/encoder.h"
#include "seqlib/midi/reader.h"
#include "seqlib/midi/reverb.h"
#include "seqlib/testing/check.h"

#include "agblib/agb/gba.h"
#include "agblib/gax/echo_line.h"
#include "agblib/konami/echo_line.h"
#include "agblib/rd1/echo.h"
#include "agblib/sequence_export/gax/convert.h"
#include "agblib/sequence_export/konami/convert.h"
#include "agblib/sequence_export/mp2k/convert.h"
#include "agblib/sequence_export/rd1/convert.h"
#include "mp2k_test_util.h"

namespace agblib::sequence_export
{
namespace
{

using ntdlib::sequence_export::steps::ReverbSends;
using seqlib::midi::ReverbTimeValue;

// The value of a time, or -1 without one.
int ValueOf(const std::optional<double>& seconds)
{
    return seconds ? int(ReverbTimeValue(*seconds)) : -1;
}

// The SDK's reverb repeats each part of the buffer a pass later. The buffer contains 1584 / points frames: 7 at 224
// points (13,379 Hz), 6 at 264, 5 at 304, 3 at 528 and 9 at 176. The mono mixer adds its one side at twice the scale,
// and gives the same time. Values of the reference games: BPEE, AXVE and AFEJ (reverb 50 at 7 frames), B24E (30 at 5,
// under MIDI's 0.37 s), AZLE (60 at 9) and B8CE (40 at 6).
void TestMp2kReverbFollowsTheBuffer()
{
    mp2k::DriverInfo info;
    info.samples_per_frame = 224;
    mp2k::DriverInfo mono = info;
    mono.mono = true;
    mp2k::DriverInfo five = info;
    five.samples_per_frame = 304;
    mp2k::DriverInfo nine = info;
    nine.samples_per_frame = 176;
    mp2k::DriverInfo six = info;
    six.samples_per_frame = 264;

    const std::optional<double> bpee = mp2k::ReverbSeconds(info, 50);
    const std::optional<double> b24e = mp2k::ReverbSeconds(five, 30);

    SEQLIB_CHECK(agblib::mp2k::DmaPeriod(info) == 7 && agblib::mp2k::DmaPeriod(five) == 5);
    SEQLIB_CHECK(ValueOf(bpee) == 29);
    SEQLIB_CHECK(bpee && mp2k::ReverbSeconds(mono, 50) && std::fabs(*bpee - *mp2k::ReverbSeconds(mono, 50)) < 1e-6);
    SEQLIB_CHECK(b24e && *b24e < 0.37 && ValueOf(b24e) == 0);
    SEQLIB_CHECK(ValueOf(mp2k::ReverbSeconds(nine, 60)) == 47);
    SEQLIB_CHECK(ValueOf(mp2k::ReverbSeconds(six, 40)) == 14);
    SEQLIB_CHECK(!mp2k::ReverbSeconds(info, 0));
}

// Camelot's echo keeps 53/128 of each side from 3 frames before, less 8/128 of the other side, and a quarter of the
// right side from a frame before (Golden Sun: The Lost Age, AGFE). Its time doesn't depend on the song's reverb.
void TestCamelotEcho()
{
    mp2k::DriverInfo info;
    info.samples_per_frame = 528;
    info.camelot_mixer = true;

    SEQLIB_CHECK(ValueOf(mp2k::ReverbSeconds(info, 0)) == 38);
    SEQLIB_CHECK(mp2k::ReverbSeconds(info, 0) == mp2k::ReverbSeconds(info, 90));
}

// Konami's echo line repeats every delay at feedback / 256: 20 log10(127 / 256) = -6.09 dB every 254 blocks of 16
// points at 21,024 Hz (193.3 ms), an RT60 of 1.904 s. A delay of no blocks reads the line's 256 blocks. B4GJ's songs 0
// and 1 keep the init's first delay of 32 blocks: 0.24 s, under MIDI's range.
void TestKonamiEchoLine()
{
    konami::DriverInfo info;
    info.mix_rate = 21024;
    const double delay = 254.0 * 16.0 / 21024.0;
    const double expected = 60.0 / -(20.0 * std::log10(127.0 / 256.0)) * delay;

    const std::optional<double> full = konami::EchoSeconds(info, 127, 254);

    SEQLIB_CHECK(agblib::konami::BlockCycles(info) == 16 * 798);
    SEQLIB_CHECK(full && std::fabs(*full / expected - 1.0) < 0.01);
    SEQLIB_CHECK(ValueOf(full) == 66);
    SEQLIB_CHECK(ValueOf(konami::EchoSeconds(info, 100, 200)) == 45);
    SEQLIB_CHECK(ValueOf(konami::EchoSeconds(info, 127, 32)) == 0);
    SEQLIB_CHECK(agblib::konami::EnhancedEchoDelay(0, 798 * 16) == agblib::konami::EnhancedEchoDelay(256, 798 * 16));
    SEQLIB_CHECK(!konami::EchoSeconds(info, 0, 254));
}

// R&D1's echo with the settings that the init of WarioWare, Inc. and Rhythm Tengoku leaves the mixer: level 35, shifts
// 4 and 2, rings of 1,568 bytes at a period of 1,253 cycles, FIFO B 8 bytes ahead. The output leaves the impulse out.
void TestRd1Echo()
{
    agblib::rd1::MixSettings settings;
    settings.echo_level = 35;
    settings.echo_shift = 4;
    settings.echo_shift_2 = 2;
    settings.ring_bytes = 1568;
    settings.echo_offset = 8;

    const std::vector<std::vector<double>> response = agblib::rd1::EchoResponse(settings, 1253, 10.0, 127.0f);
    const std::optional<double> seconds = seqlib::midi::MeasureReverbTime(response, agblib::agb::kEnhancedRate);

    SEQLIB_CHECK(response.size() == 2 && response[0].size() == response[1].size());
    SEQLIB_CHECK(response[0][0] == 0.0 && response[1][0] == 0.0);
    SEQLIB_CHECK(ValueOf(seconds) == 13);
}

// The settings of a GAX echo with one tap of `delay` samples at `level` 16ths, a buffer as long as the delay.
agblib::gax::EchoSettings GaxEcho(uint32_t delay, int32_t level)
{
    agblib::gax::EchoSettings settings;
    settings.channels = 4;
    settings.size = delay;
    settings.delays[0] = delay;
    settings.levels[0] = level;

    return settings;
}

// A GAX echo with one tap repeats every delay at level / 16. An echo of Ice Age (AIAE) taps 125 ms back at 7/16 at
// 15,769 Hz: 20 log10(7 / 16) = -7.18 dB every 1,971 samples, an RT60 of 1.04 s. Another taps 106 ms at 6/16. Song 10
// of Crash Bandicoot 2: N-Tranced (AC8E) taps 23 ms at 8/16 at 21,025 Hz: 0.23 s, under MIDI's range. The send is 8
// times the levels of the taps that play, at most 127.
void TestGaxEcho()
{
    const agblib::gax::EchoSettings aiae = GaxEcho(1971, 7);
    const double delay = 1971.0 / 15769.0;
    const double expected = 60.0 / -(20.0 * std::log10(7.0 / 16.0)) * delay;
    const std::optional<double> seconds = gax::EchoSeconds(aiae, 15769);

    SEQLIB_CHECK(seconds && std::fabs(*seconds / expected - 1.0) < 0.01);
    SEQLIB_CHECK(ValueOf(seconds) == int(ReverbTimeValue(expected)));
    SEQLIB_CHECK(ValueOf(gax::EchoSeconds(GaxEcho(1671, 6), 15769)) < ValueOf(seconds));
    SEQLIB_CHECK(ValueOf(gax::EchoSeconds(GaxEcho(483, 8), 21025)) == 0);
    SEQLIB_CHECK(!gax::EchoSeconds(GaxEcho(0, 8), 21025));
    SEQLIB_CHECK(!gax::EchoSeconds(aiae, 0));

    agblib::gax::EchoSettings three = aiae;
    three.delays = {1971, 900, 400};
    three.levels = {15, 15, 15};
    SEQLIB_CHECK(gax::EchoSend(aiae) == 56 && gax::EchoSend(GaxEcho(483, 8)) == 64);
    SEQLIB_CHECK(agblib::gax::TapLevels(three) == 31 && gax::EchoSend(three) == 127);
}

// The float form of a GAX echo follows the driver's 16-bit line within 1 % over the top 20 dB of the tail: the
// rounding of the taps doesn't move the reverb time. An impulse at a quarter of the 16-bit range.
void TestGaxEchoFollowsTheDriver()
{
    for (const agblib::gax::EchoSettings& settings : {GaxEcho(1971, 7), GaxEcho(1671, 6), GaxEcho(483, 8)})
    {
        agblib::gax::EchoLine line(settings);
        agblib::gax::FloatEchoLine float_line(settings);
        constexpr int32_t kImpulse = 0x2000;
        int compared = 0;
        bool close = true;
        for (size_t i = 0; i < 20 * size_t(settings.size); i++)
        {
            bool outside = false;
            const int32_t taps = line.NextTaps(outside);
            const double float_taps = float_line.NextTaps(outside);
            line.Store(uint16_t((i == 0 ? kImpulse : 0) + taps));
            float_line.Store((i == 0 ? kImpulse : 0) + float_taps);
            if (float_taps >= kImpulse / 10.0)
            {
                compared++;
                close = close && std::fabs(taps / float_taps - 1.0) < 0.01;
            }
        }

        SEQLIB_CHECK(close && compared >= 2);
    }
}

// A file that sends gets the time, an approximation that names the kind of echo, and one that names the console's cut
// of the tail. A time under MIDI's range is named too. A file without a send gets no time and no approximation.
void TestEchoTimesNameTheApproximations()
{
    const ReverbSends sends = {.sum = 500, .notes = 10};
    agb::SongReport report;
    agb::SongReport quiet;

    const std::vector<agb::ReverbTime> times = agb::EchoTimes("the echo", sends, {{.seconds = 0.24}}, 100, report);
    const std::vector<agb::ReverbTime> none = agb::EchoTimes("the echo", {}, {{.seconds = 1.0}}, 100, quiet);

    SEQLIB_CHECK(times.size() == 1 && times[0].tick == 0);
    SEQLIB_CHECK(report.approximations.count("the echo as CC91, the synth's reverb, with the decay of the repeats") ==
                 1);
    SEQLIB_CHECK(report.approximations.count(
                     "reverb time of the echo without the console's 8-bit rounding, which ends its tail") == 1);
    SEQLIB_CHECK(report.approximations.count("reverb time of 0.24 s (MIDI stores 0.37 s to 8.8 s)") == 1);
    SEQLIB_CHECK(none.empty() && quiet.approximations.empty());
}

// The bytes of a song's conductor track whose status is a system exclusive message.
std::vector<std::vector<uint8_t>> ConductorSysEx(const std::vector<uint8_t>& midi)
{
    std::vector<std::vector<uint8_t>> out;
    const seqlib::midi::File file = seqlib::midi::Read(midi);
    for (const seqlib::midi::Event& e : file.tracks.at(0).events)
    {
        if (e.bytes.at(0) == 0xF0)
        {
            out.push_back(e.bytes);
        }
    }

    return out;
}

// An MP2K song with reverb 50 whose saw plays on a DirectSound channel gets Reverb Type and Reverb Time at tick 0. A
// song whose notes play on the PSG alone sends nothing: the PSG doesn't pass through the reverb.
void TestMp2kFileGetsTheTime()
{
    const mp2k::TwoTracks songs = mp2k::TwoTrackSongs(0x80 | 50);
    const agb::ConvertSettings settings = agblib::testing::agb_files::TempSettings("echo_times");
    const std::optional<double> seconds = mp2k::ReverbSeconds(songs.info, 50);

    const mp2k::SongFiles both = mp2k::ConvertSongFiles(songs.rom, songs.info, 0, settings);
    const mp2k::SongFiles psg = mp2k::ConvertSongFiles(songs.rom, songs.info, 1, settings);

    SEQLIB_CHECK(seconds.has_value());
    SEQLIB_CHECK(ConductorSysEx(both.midi) ==
                 std::vector<std::vector<uint8_t>>(
                     {seqlib::midi::SysExEvent(seqlib::midi::ReverbTypeMessage(seqlib::midi::kLargeHall)),
                      seqlib::midi::SysExEvent(seqlib::midi::ReverbTimeMessage(*seconds))}));
    SEQLIB_CHECK(!both.report.approximations.empty());
    SEQLIB_CHECK(ConductorSysEx(psg.midi).empty() && psg.report.approximations.empty());
}

int RunTests()
{
    TestMp2kReverbFollowsTheBuffer();
    TestCamelotEcho();
    TestKonamiEchoLine();
    TestRd1Echo();
    TestGaxEcho();
    TestGaxEchoFollowsTheDriver();
    TestEchoTimesNameTheApproximations();
    TestMp2kFileGetsTheTime();

    return seqlib::testing::Summary("echo_times");
}

} // namespace
} // namespace agblib::sequence_export

int main()
{
    return agblib::sequence_export::RunTests();
}
