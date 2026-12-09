// SPDX-License-Identifier: MIT

// Unit tests for Engine Software's driver: the bank's reader, the builds, the timing and the model of the driver and
// its mixer on synthetic data. A test reads no game's ROM.

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "seqlib/testing/check.h"
#include "xsflib/known_bugs.h"

#include "agblib/agb/rom.h"
#include "agblib/engine_software/driver.h"
#include "agblib/engine_software/known_bugs.h"
#include "agblib/engine_software/player.h"
#include "agblib/testing/agb_cart.h"
#include "agblib/testing/engine_software_cart.h"
#include "detection_test_util.h"
#include "module_test_util.h"

namespace agblib::engine_software
{
namespace
{

namespace cart = agblib::testing::engine_software_cart;

using agblib::agb::kRomBase;
using agblib::testing::agb_files::CartImage;
using agblib::testing::module_tests::OutputHash;

// Where a test writes a call of the bank's load: code that the cartridge's tables leave free.
constexpr uint32_t kCallAddress = kRomBase + 0x30000;

// The byte of the frame that the start of the cart's third song mixes, from the game's code on the crafted bank
// (agblib_check_engine_software_game_driver --crafted).
constexpr int8_t kFrameInStartByte = -64;

// The build that the model follows.
const Build& SupportedBuild()
{
    return Builds().front();
}

Rom MakeRom()
{
    Rom rom;
    rom.Assign(cart::Image(SupportedBuild()));
    return rom;
}

CartImage MakeCart()
{
    const std::vector<uint8_t> bytes = cart::Image(SupportedBuild());
    CartImage image(bytes.size());
    image.PutBytes(kRomBase, bytes);
    return image;
}

void TestReadBank()
{
    const Rom rom = MakeRom();

    Bank bank;
    std::vector<Song> songs;
    std::string error;
    const bool read = ReadBank(rom, cart::kBankAddress, bank, songs, error);

    SEQLIB_CHECK(read);
    SEQLIB_CHECK_EQ(bank.kind, cart::kKind);
    SEQLIB_CHECK_EQ(bank.instruments.size(), 4u);
    SEQLIB_CHECK_EQ(bank.instruments[0], cart::kBankAddress + kBankSongTable + 4 * 3);
    SEQLIB_CHECK_EQ(bank.instruments[1], InstrumentEnd(rom, bank.instruments[0]));
    SEQLIB_CHECK_EQ(songs.size(), 3u);
    SEQLIB_CHECK_EQ(songs[0].channels, 4u);
    SEQLIB_CHECK_EQ(songs[0].orders, 4u);
    SEQLIB_CHECK_EQ(songs[0].restart, 1u);
    SEQLIB_CHECK_EQ(songs[0].patterns.size(), 3u);
    SEQLIB_CHECK_EQ(songs[0].tempo, 140u);
    SEQLIB_CHECK_EQ(songs[1].channels, 2u);
    SEQLIB_CHECK_EQ(songs[2].speed, 2u);
    SEQLIB_CHECK(!ReadBank(rom, kRomBase, bank, songs, error));
    SEQLIB_CHECK(!error.empty());
}

// A GSF set's trim zeroes the bank's kind and version, which the driver doesn't read. The bank still reads.
void TestReadTrimmedBank()
{
    CartImage image = MakeCart();
    image.Put8(cart::kBankAddress + kBankKind, 0);
    image.Put8(cart::kBankAddress + kBankVersion, 0);

    Bank bank;
    std::vector<Song> songs;
    std::string error;
    const bool read = ReadBank(image.ToRom(), cart::kBankAddress, bank, songs, error);

    SEQLIB_CHECK(read);
    SEQLIB_CHECK_EQ(bank.instruments.size(), 4u);
    SEQLIB_CHECK_EQ(songs.size(), 3u);
}

void TestNoDriver()
{
    const Rom rom = MakeRom();

    agblib::testing::detection_tests::CheckNoDriver<DriverInfo>(rom, DetectDriver);
}

// The builds: B33E's is followed, BDBE's and BTYE's are known and refused.
void TestBuilds()
{
    const std::vector<Build>& builds = Builds();

    SEQLIB_CHECK_EQ(builds.size(), 3u);
    SEQLIB_CHECK(std::string(builds[0].code) == "B33E");
    SEQLIB_CHECK(builds[0].supported);
    SEQLIB_CHECK(!builds[1].supported);
    SEQLIB_CHECK(!builds[2].supported);
    SEQLIB_CHECK_EQ(builds[0].starts.size(), 12u);
    SEQLIB_CHECK(builds[0].starts[5].jingle);
    SEQLIB_CHECK_EQ(builds[0].starts[6].frames, 1u);
}

// The bank's address: the literal that the game's call of the bank's load passes, or the build's bank where no call
// names one, as in a GSF set whose trim zeroed the game's call.
void TestBankAddress()
{
    const Build& build = SupportedBuild();
    const CartImage trimmed = MakeCart();
    CartImage called = trimmed;
    called.PutHalfwords(kCallAddress, {0x4801}); // ldr r0, [pc, #4]: the word at kCallAddress + 8
    called.PutBl(kCallAddress + 2, build.routines.bank_load);
    called.Put32(kCallAddress + 8, cart::kBankAddress);

    const uint32_t from_table = BankAddress(trimmed.ToRom(), build);
    const uint32_t from_call = BankAddress(called.ToRom(), build);

    SEQLIB_CHECK(build.bank != 0);
    SEQLIB_CHECK_EQ(from_table, build.bank);
    SEQLIB_CHECK_EQ(from_call, cart::kBankAddress);
}

// The timing: 224 samples a frame at 13,378 Hz, and the samples a tick at a tempo's 2/5 of a tick a second.
void TestTiming()
{
    const uint32_t frame = FrameSamplesAt(13378);
    const uint32_t tick = TickSamples(13378, 135);
    const uint32_t slow = TickSamples(13378, 1);

    SEQLIB_CHECK_EQ(frame, 224u);
    SEQLIB_CHECK_EQ(StepFactorAt(13378), 0x4E6u);
    SEQLIB_CHECK_EQ(FrameSamplesAt(10512), 176u);
    SEQLIB_CHECK_EQ(FrameSamplesAt(5734), 96u);
    SEQLIB_CHECK_EQ(FrameSamplesAt(12000), 0u);
    SEQLIB_CHECK_EQ(StoredRate(20000), 13378u);
    SEQLIB_CHECK_EQ(tick, 252u);
    SEQLIB_CHECK_EQ(slow, 0u);
}

// The game's steps: the set-up ends with the driver's calls, and every start begins with the store of the clip table's
// centre for the song's channels, then the later start's store of 0 at that centre. A song then starts with the
// manager's start and its ramp, and a jingle with the music volume, then the manager's jingle.
void TestGameSteps()
{
    const Rom rom = MakeRom();
    const DriverInfo info = cart::TestInfo(rom, SupportedBuild());
    const Build& b = info.build;

    const std::vector<GameStep> set_up = SetUpSteps(info);
    const std::vector<GameStep> song = StartSteps(info, 0);
    const std::vector<GameStep> jingle = StartSteps(info, 1);

    SEQLIB_CHECK_EQ(set_up.size(), size_t(b.manager.block_size / 4 + 8));
    SEQLIB_CHECK_EQ(set_up.front().address, b.manager.object + kManagerBlock);
    SEQLIB_CHECK_EQ(set_up.front().size, 4);
    SEQLIB_CHECK_EQ(set_up.back().address, b.routines.effect_set | 1);
    SEQLIB_CHECK(set_up.back().values == (std::vector<uint32_t>{b.effect_channels, b.effect_table}));
    SEQLIB_CHECK_EQ(song.size(), 3u);
    SEQLIB_CHECK_EQ(song[0].address, b.mixer_state + kMixerClipCentre);
    SEQLIB_CHECK_EQ(song[0].size, 4);
    SEQLIB_CHECK(song[0].values == (std::vector<uint32_t>{b.clip_table + 0x200}));
    SEQLIB_CHECK(!song[0].later_start);
    SEQLIB_CHECK_EQ(song[1].address, b.clip_table + 0x200);
    SEQLIB_CHECK_EQ(song[1].size, 1);
    SEQLIB_CHECK(song[1].values == (std::vector<uint32_t>{0}));
    SEQLIB_CHECK(song[1].later_start);
    SEQLIB_CHECK_EQ(song[2].address, b.manager.start | 1);
    SEQLIB_CHECK(song[2].values == (std::vector<uint32_t>{b.manager.object, 0, 0x40, 0xD2}));
    SEQLIB_CHECK(!song[2].later_start);
    SEQLIB_CHECK_EQ(jingle.size(), 4u);
    SEQLIB_CHECK(jingle[0].values == (std::vector<uint32_t>{b.clip_table + 0x100}));
    SEQLIB_CHECK_EQ(jingle[1].address, b.clip_table + 0x100);
    SEQLIB_CHECK(jingle[1].later_start);
    SEQLIB_CHECK_EQ(jingle[2].address, b.routines.music_volume | 1);
    SEQLIB_CHECK(jingle[2].values == (std::vector<uint32_t>{0xD2}));
    SEQLIB_CHECK_EQ(jingle[3].address, b.manager.jingle | 1);
    SEQLIB_CHECK(jingle[3].values == (std::vector<uint32_t>{b.manager.object, 1}));
}

// The clip table: 256 entries a music channel, 512 at least.
void TestSongValues()
{
    // The song's values: the clip table's centre, the song's number and the frames of the ramp. The set-up has none.
    const Rom rom = MakeRom();
    const DriverInfo info = cart::TestInfo(rom, SupportedBuild());

    const std::vector<GameStep> set_up = SetUpSteps(info);
    const std::vector<GameStep> song = StartSteps(info, 0);
    const std::vector<GameStep> jingle = StartSteps(info, 1);

    SEQLIB_CHECK(std::ranges::all_of(set_up, [](const GameStep& step) { return step.song_values == 0; }));
    SEQLIB_CHECK_EQ(song[0].song_values, 0b1);
    SEQLIB_CHECK_EQ(song[1].song_values, 0);
    SEQLIB_CHECK_EQ(song[2].song_values, 0b110);
    SEQLIB_CHECK_EQ(jingle[0].song_values, 0b1);
    SEQLIB_CHECK_EQ(jingle[1].song_values, 0);
    SEQLIB_CHECK_EQ(jingle[2].song_values, 0);
    SEQLIB_CHECK_EQ(jingle[3].song_values, 0b10);
}

void TestClipTableSize()
{
    SEQLIB_CHECK_EQ(ClipTableSize(0), 512u);
    SEQLIB_CHECK_EQ(ClipTableSize(2), 512u);
    SEQLIB_CHECK_EQ(ClipTableSize(3), 0x300u);
    SEQLIB_CHECK_EQ(ClipTableSize(6), 0x600u);
}

// A song's start ramps the music volume up from 0 in steps of 4 a frame toward the manager's 0xD2. A ramp of 1 frame
// reaches it at once. The third song's start runs here without its frame of the old clip table (TestFrameInStart()).
void TestRamp()
{
    const Rom rom = MakeRom();
    DriverInfo info = cart::TestInfo(rom, SupportedBuild());
    info.songs[2].start.frame_in_start = false;
    Player ramped(rom, info);
    Player direct(rom, info);
    ramped.Start(0);
    direct.Start(2);

    const uint16_t before = ramped.MusicVolume();
    ramped.Frame();
    const uint16_t first = ramped.MusicVolume();
    ramped.Frame();
    direct.Frame();

    SEQLIB_CHECK_EQ(before, 0u);
    SEQLIB_CHECK_EQ(first, 4u);
    SEQLIB_CHECK_EQ(ramped.MusicVolume(), 8u);
    SEQLIB_CHECK_EQ(direct.MusicVolume(), 0xD2u);
}

// A start whose play the game's vertical count interrupts takes the ramp's first step before the song's first frame:
// the song's first mix plays at 8 (the title's start of song 10 in the game). Its steps end with the manager's step of
// the ramp.
void TestStepInStart()
{
    const Rom rom = MakeRom();
    DriverInfo info = cart::TestInfo(rom, SupportedBuild());
    info.songs[0].start.step_in_start = true;
    Player player(rom, info);
    player.Start(0);
    const std::vector<GameStep> steps = StartSteps(info, 0);

    const uint16_t before = player.MusicVolume();
    player.Frame();

    SEQLIB_CHECK_EQ(before, 4u);
    SEQLIB_CHECK_EQ(player.MusicVolume(), 8u);
    SEQLIB_CHECK_EQ(steps.size(), 4u);
    SEQLIB_CHECK_EQ(steps[3].address, info.build.manager.music_ramp | 1);
    SEQLIB_CHECK(steps[3].values == (std::vector<uint32_t>{info.build.manager.object}));
}

// A start whose play builds a larger clip table over the set-up's mixes a frame from the old table's entry at the new
// centre (B33E's title, the first music after the boot). Its steps run the manager's routine of the vertical count
// after the stores at the centre, before the manager's start. The model's first frame contains that entry in every
// byte, with no step of the ramp and no sample of the song. The third song of the cart has 3 channels: the entry of the
// table for 4 channels at 0x180, a byte that the game's code on the crafted bank gives.
void TestFrameInStart()
{
    const Rom rom = MakeRom();
    const DriverInfo info = cart::TestInfo(rom, SupportedBuild());
    const Manager& m = info.build.manager;
    Player player(rom, info);
    player.Start(2);
    const std::vector<GameStep> steps = StartSteps(info, 2);

    player.Frame();
    const std::vector<int8_t> first = player.Output();
    const uint16_t volume = player.MusicVolume();
    const uint64_t elapsed = player.Elapsed();
    player.Frame();

    SEQLIB_CHECK_EQ(steps.size(), 4u);
    SEQLIB_CHECK(steps[0].values == (std::vector<uint32_t>{info.build.clip_table + 0x180}));
    SEQLIB_CHECK_EQ(steps[1].address, info.build.clip_table + 0x180);
    SEQLIB_CHECK(steps[1].later_start);
    SEQLIB_CHECK_EQ(steps[2].address, m.vcount | 1);
    SEQLIB_CHECK(steps[2].values == (std::vector<uint32_t>{m.object}));
    SEQLIB_CHECK_EQ(steps[3].address, m.start | 1);
    SEQLIB_CHECK(first == std::vector<int8_t>(info.FrameSamples(), kFrameInStartByte));
    SEQLIB_CHECK_EQ(volume, 0u);
    SEQLIB_CHECK_EQ(elapsed, 0u);
    SEQLIB_CHECK_EQ(player.MusicVolume(), 0xD2u);
    SEQLIB_CHECK(player.Elapsed() > 0);
    SEQLIB_CHECK_EQ(player.Unmodelled(), 0);
}

// kPowerOnClick: a later start, and a start with the known bugs fixed, find a built table and play the start's frame as
// 0, with the song's timing kept. Every frame after it is the same as at the first music. A start without
// `frame_in_start` plays the same at a later start. The default plays the click, and so does kPlay in any mode.
void TestPowerOnClick()
{
    const Rom rom = MakeRom();
    const DriverInfo info = cart::TestInfo(rom, SupportedBuild());
    const xsflib::KnownBugs kFixed(xsflib::KnownBugSetting::kFix, false);
    const auto frames = [&](int song, bool first_music, xsflib::KnownBugs bugs)
    {
        Player player(rom, info, bugs);
        player.Start(song, first_music);
        std::vector<std::vector<int8_t>> output;
        for (int frame = 0; frame < 300; frame++)
        {
            player.Frame();
            output.push_back(player.Output());
        }

        return output;
    };

    const std::vector<std::vector<int8_t>> first = frames(2, true, {});
    const std::vector<std::vector<int8_t>> later = frames(2, false, {});
    const std::vector<std::vector<int8_t>> fixed = frames(2, true, kFixed);
    const std::vector<std::vector<int8_t>> played =
        frames(2, true, xsflib::KnownBugs(xsflib::KnownBugSetting::kPlay, true));
    const std::vector<std::vector<int8_t>> other_first = frames(0, true, {});
    const std::vector<std::vector<int8_t>> other_later = frames(0, false, kFixed);

    SEQLIB_CHECK(xsflib::KnownBugs().Plays(kPowerOnClick) && !kFixed.Plays(kPowerOnClick));
    SEQLIB_CHECK(first[0] == std::vector<int8_t>(info.FrameSamples(), kFrameInStartByte));
    SEQLIB_CHECK(later[0] == std::vector<int8_t>(info.FrameSamples(), 0));
    SEQLIB_CHECK(std::equal(first.begin() + 1, first.end(), later.begin() + 1));
    SEQLIB_CHECK(fixed == later);
    SEQLIB_CHECK(played == first);
    SEQLIB_CHECK(other_later == other_first);
}

// A jingle plays once at the manager's volume, then stops.
void TestJingleEnds()
{
    const Rom rom = MakeRom();
    const DriverInfo info = cart::TestInfo(rom, SupportedBuild());
    Player player(rom, info);
    player.Start(1);

    const uint16_t volume = player.MusicVolume();
    int frames = 0;
    while (player.Playing() && frames < 1000)
    {
        player.Frame();
        frames++;
    }

    SEQLIB_CHECK_EQ(volume, 0xD2u);
    SEQLIB_CHECK(!player.Playing());
    SEQLIB_CHECK(frames < 1000);
    SEQLIB_CHECK_EQ(player.Unmodelled(), 0);
}

// The model's bytes for FIFO A in the songs of the test cartridge, against the hashes of the game's code: the driver of
// The Santa Clause 3 running the same bank (agblib_check_engine_software_game_driver --crafted).
void TestOutputHashes()
{
    const Rom rom = MakeRom();
    const DriverInfo info = cart::TestInfo(rom, SupportedBuild());
    const uint64_t expected[] = {0x9339434D815EC761ull, 0x71E5597838FDB218ull, 0xA69AD3C7072F9011ull};

    for (int song = 0; song < 3; song++)
    {
        Player player(rom, info);
        player.Start(song);
        const uint64_t hash = OutputHash(player, 1500);

        SEQLIB_CHECK_EQ(hash, expected[song]);
        SEQLIB_CHECK_EQ(player.Unmodelled(), 0);
    }
}

int RunTests()
{
    TestReadBank();
    TestReadTrimmedBank();
    TestNoDriver();
    TestBuilds();
    TestBankAddress();
    TestTiming();
    TestGameSteps();
    TestSongValues();
    TestClipTableSize();
    TestRamp();
    TestStepInStart();
    TestFrameInStart();
    TestPowerOnClick();
    TestJingleEnds();
    TestOutputHashes();

    return seqlib::testing::Summary("engine_software");
}

} // namespace
} // namespace agblib::engine_software

int main()
{
    return agblib::engine_software::RunTests();
}
