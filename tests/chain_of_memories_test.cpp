// SPDX-License-Identifier: MIT

// Tests of the stream player of Kingdom Hearts: Chain of Memories (agblib/chain_of_memories/stream.h) on synthetic
// data: the frames of a stream, and the player's detection, with each address that detection reads from a literal or a
// call of the player's code.

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "seqlib/testing/check.h"

#include "agblib/agb/rom.h"
#include "agblib/chain_of_memories/game.h"
#include "agblib/chain_of_memories/stream.h"
#include "agblib/testing/agb_cart.h"

namespace agblib::chain_of_memories
{
namespace
{

using agblib::agb::kRomBase;
using agblib::testing::agb_files::CartImage;

constexpr uint32_t kImageSize = 0x130000;

// The player's routines in the US release, the distances of the others from the start in each release, and the routines
// that the test puts where their calls lead.
constexpr uint32_t kStart = 0x08116E98;
constexpr uint32_t kPoll = 0x08116ECC;
constexpr uint32_t kTick = 0x08116EF0;
constexpr uint32_t kStop = 0x08116F08;
constexpr uint32_t kToPoll = kPoll - kStart;
constexpr uint32_t kToTick = kTick - kStart;
constexpr uint32_t kToStop = kStop - kStart;
constexpr uint32_t kRateGetter = 0x08120000;
constexpr uint32_t kStreamGetter = 0x08120020;
constexpr uint32_t kOpen = 0x08120100;
constexpr uint32_t kDecode = 0x08120200;
constexpr uint32_t kFifo = 0x08120300;
constexpr uint32_t kLookUp = 0x08120400;
constexpr uint32_t kDecoder = 0x08120500;
constexpr uint32_t kReset = 0x08120600;

constexpr uint32_t kPlaying = 0x02036048;
constexpr uint32_t kHandlerWord = 0x03006C5C;
constexpr uint32_t kHandler = 0x03006C70;
constexpr uint32_t kTable = 0x08121000;
constexpr uint32_t kStream = 0x08122000;

// The frame's first word whose step is `low` words and `high` times 0x100 words.
uint32_t FrameWord(uint32_t high, uint32_t low)
{
    return kFrameMark | high << 16 | low << 24;
}

// The cartridge of the release `code`, with the player at `start` and a stream of three frames.
CartImage PlayerCart(const char* code = "B8CE", uint32_t start = kStart)
{
    const uint32_t poll = start + kToPoll;
    const uint32_t tick = start + kToTick;
    const uint32_t stop = start + kToStop;

    CartImage image(kImageSize);
    image.SetGameCode(code);
    image.PutHalfwords(start, {0xB500, 0x4900, 0x2001, 0x7008, 0xF000, 0xF800, 0xF000, 0xF800, 0xF000, 0xF800, 0x0400,
                               0x0C00, 0xF000, 0xF800, 0x4800, 0xF000, 0xF800, 0xF000, 0xF800, 0xBC01, 0x4700});
    image.PutHalfwords(poll, {0xB510, 0x4C00, 0x7820, 0x2801, 0xD107, 0xF000, 0xF800, 0x7020, 0x0600, 0x2800, 0xD101,
                              0xF000, 0xF800, 0xBC10, 0xBC01, 0x4700});
    image.PutHalfwords(tick, {0xB500, 0x4800, 0x7800, 0x2801, 0xD101, 0xF000, 0xF800, 0xBC01, 0x4700});
    image.PutHalfwords(stop, {0xB500, 0xF000, 0xF800, 0xF000, 0xF800, 0xF000, 0xF800, 0xF000, 0xF800, 0xBC01, 0x4700});
    image.PutHalfwords(kRateGetter, {0x4800, 0x4770});
    image.PutHalfwords(kStreamGetter, {0x4800, 0x4770});
    image.PutHalfwords(
        kOpen, {0xB570, 0x4900, 0x2381, 0x019B, 0x18CA, 0x4C00, 0x4291, 0xD203, 0x2300, 0xC108, 0x4291, 0xD3FC});
    image.PutHalfwords(kDecode, {0xB570, 0x4900, 0x4C00, 0x6822, 0x2680, 0x00B6, 0x1990, 0x6809});
    image.PutHalfwords(kDecoder, {0xB530, 0x1C15, 0x4B00, 0x4A00, 0x6011});
    image.PutHalfwords(kFifo, {0xB5F0, 0xB081, 0x4C00, 0x4669, 0x1C22, 0xF000, 0xF800});
    image.PutHalfwords(kLookUp, {0xB5F0, 0x4647, 0xB480, 0x1C07, 0x468C, 0x4690, 0x2500, 0x4E00});
    image.PutHalfwords(kReset, {0x4800, 0x6800, 0x4900, 0x6001, 0x4800, 0x6001, 0x4770});

    image.PutBl(start + 0x08, kStreamGetter);
    image.PutBl(start + 0x0C, kOpen);
    image.PutBl(start + 0x10, kRateGetter);
    image.PutBl(start + 0x18, kFifo);
    image.PutBl(poll + 0x0A, kDecode);
    image.PutBl(poll + 0x16, stop);
    image.PutBl(tick + 0x0A, kDecoder);
    image.PutBl(stop + 0x02, kReset);
    image.PutBl(kOpen + 0x3A, kDecoder);
    image.PutBl(kDecode + 0x30, kDecoder);
    image.PutBl(kFifo + 0x0A, kLookUp);

    image.PutLiteral(start + 0x02, start + 0x30, kPlaying);
    image.PutLiteral(poll + 0x02, poll + 0x20, kPlaying);
    image.PutLiteral(tick + 0x02, tick + 0x14, kPlaying);
    image.PutLiteral(kRateGetter, kRateGetter + 8, 0x5220);
    image.PutLiteral(kStreamGetter, kStreamGetter + 8, kStream);
    image.PutLiteral(kReset, kReset + 0x20, kHandlerWord);
    image.PutLiteral(kReset + 4, kReset + 0x24, 0x080004DD);
    image.PutLiteral(kReset + 8, kReset + 0x28, kHandler);
    image.PutLiteral(kLookUp + 0x0E, kLookUp + 0x40, kTable);

    // The rate table: a rate before the player's, the player's and a rate after it.
    const uint32_t rows[] = {0x46ED, 0x130, 0xFC64, 0x5220, 0x160, 0xFCE2, 0x6886, 0x1C0, 0xFD8D, 0};
    for (uint32_t i = 0; i < 10; i++)
    {
        image.Put32(kTable + 4 * i, rows[i]);
    }

    image.Put32(kStream, FrameWord(0, 2));
    image.Put32(kStream + 8, FrameWord(0, 4));
    image.Put32(kStream + 24, FrameWord(0, 3));
    image.Put32(kStream + 36, 0x00000052);

    return image;
}

void TestFrames()
{
    SEQLIB_CHECK(IsFrame(FrameWord(1, 2)));
    SEQLIB_CHECK(!IsFrame(0x00005352));
    SEQLIB_CHECK_EQ(FrameStep(FrameWord(0, 3)), 12u);
    SEQLIB_CHECK_EQ(FrameStep(FrameWord(2, 0)), 0x800u);
    SEQLIB_CHECK_EQ(FrameStep(FrameWord(2, 3)), 0x80Cu);

    CartImage image = PlayerCart();
    Stream stream;
    std::string error;
    SEQLIB_REQUIRE(ReadStream(image.ToRom(), kStream, stream, error));
    SEQLIB_CHECK_EQ(stream.address, kStream);
    SEQLIB_CHECK_EQ(stream.end, kStream + 36);
    SEQLIB_CHECK_EQ(stream.frames, 3u);
    SEQLIB_CHECK_EQ(stream.Samples(), 1536u);

    // A frame that leads out of the ROM, one that leads to itself, and a word without the mark at the start.
    const std::vector<uint32_t> words = {FrameWord(0xFF, 0xFF), FrameWord(0, 0), 0x00000012};
    for (const uint32_t word : words)
    {
        CartImage broken = image;
        broken.Put32(kStream, word);
        error.clear();
        SEQLIB_CHECK(!ReadStream(broken.ToRom(), kStream, stream, error));
        SEQLIB_CHECK(!error.empty());
    }

    // A chain whose last frame ends the ROM has no word after it.
    const uint32_t last = kRomBase + kImageSize - 4;
    image.Put32(last, FrameWord(0, 1));
    error.clear();
    SEQLIB_CHECK(!ReadStream(image.ToRom(), last, stream, error));
    SEQLIB_CHECK(!error.empty());
}

void TestDetection()
{
    DriverInfo info;
    std::string error;
    SEQLIB_REQUIRE(DetectDriver(PlayerCart().ToRom(), info, error));
    SEQLIB_CHECK_EQ(info.game.routines.start, kStart | 1);
    SEQLIB_CHECK_EQ(info.game.routines.poll, kPoll | 1);
    SEQLIB_CHECK_EQ(info.game.routines.tick, kTick | 1);
    SEQLIB_CHECK_EQ(info.game.routines.stop, kStop | 1);
    SEQLIB_CHECK_EQ(info.playing, kPlaying);
    SEQLIB_CHECK_EQ(info.handler, kHandler);
    SEQLIB_CHECK_EQ(info.handler_word, kHandlerWord);
    SEQLIB_CHECK_EQ(info.decoder, kDecoder | 1);
    SEQLIB_CHECK_EQ(info.stream.address, kStream);
    SEQLIB_CHECK_EQ(info.stream.frames, 3u);
    SEQLIB_CHECK_EQ(info.sample_rate, 0x5220u);
    SEQLIB_CHECK_EQ(info.vblank_samples, 0x160u);
    SEQLIB_CHECK_EQ(info.timer_reload, 0xFCE2u);
    SEQLIB_CHECK_EQ(info.rate_table, kTable);
    SEQLIB_CHECK_EQ(info.rate_table_end, kTable + 40);
    SEQLIB_CHECK(std::fabs(info.LengthMs() - 1536.0 * 798.0 / 16777.216) < 1e-6);
    SEQLIB_CHECK_EQ(int(info.log.size()), 2);
}

void TestOtherCode()
{
    DriverInfo info;
    std::string error;

    // A game that the table doesn't name, or another version of one that it names, is no sign of the player.
    CartImage image = PlayerCart();
    image.SetGameCode("B8CX");
    SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
    SEQLIB_CHECK(error.empty());

    image = PlayerCart();
    image.Put8(kRomBase + 0xBC, 1);
    SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
    SEQLIB_CHECK(error.empty());

    // Other code at each of the routines is an error, and so are a poll that calls another stop, a decode with another
    // decoder, and a routine with another byte for the player's state.
    for (const uint32_t routine :
         {kStart, kPoll, kTick, kStop, kRateGetter, kStreamGetter, kOpen, kDecode, kFifo, kLookUp, kDecoder, kReset})
    {
        image = PlayerCart();
        image.Put16(routine, 0xBEEF);
        error.clear();
        SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
        SEQLIB_CHECK(!error.empty());
    }

    image = PlayerCart();
    image.PutBl(kPoll + 0x16, kReset);
    error.clear();
    SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
    SEQLIB_CHECK(!error.empty());

    image = PlayerCart();
    image.PutBl(kDecode + 0x30, kOpen);
    error.clear();
    SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
    SEQLIB_CHECK(!error.empty());

    image = PlayerCart();
    image.PutLiteral(kPoll + 0x02, kPoll + 0x20, kPlaying + 4);
    error.clear();
    SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
    SEQLIB_CHECK(!error.empty());

    // So is a rate that the table doesn't have.
    image = PlayerCart();
    image.PutLiteral(kRateGetter, kRateGetter + 8, 0x1234);
    error.clear();
    SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
    SEQLIB_CHECK(!error.empty());
}

// Detection finds the player of each release at its place and gives the release's frames to the stop.
void TestReleases()
{
    struct Release
    {
        const char* code;
        uint32_t start;
        uint32_t stop_frames;
    };

    const std::vector<Release> releases = {
        {"B8CE", 0x08116E98, 17891}, {"B8CJ", 0x08116F14, 17919}, {"B8CP", 0x081159B0, 17893}};
    for (const Release& release : releases)
    {
        DriverInfo info;
        std::string error;
        SEQLIB_REQUIRE(DetectDriver(PlayerCart(release.code, release.start).ToRom(), info, error));
        SEQLIB_CHECK(std::string(info.game.code) == release.code);
        SEQLIB_CHECK_EQ(info.game.routines.start, release.start | 1);
        SEQLIB_CHECK_EQ(info.game.routines.poll, (release.start + kToPoll) | 1);
        SEQLIB_CHECK_EQ(info.game.routines.tick, (release.start + kToTick) | 1);
        SEQLIB_CHECK_EQ(info.game.routines.stop, (release.start + kToStop) | 1);
        SEQLIB_CHECK_EQ(info.game.stop_frames, release.stop_frames);
        SEQLIB_CHECK_EQ(info.stream.frames, 3u);
    }
}

void TestTable()
{
    SEQLIB_CHECK_EQ(int(Games().size()), 3);
    SEQLIB_CHECK_EQ(int(kWaitCnt), 0x45B7);
}

int RunTests()
{
    TestFrames();
    TestDetection();
    TestOtherCode();
    TestReleases();
    TestTable();

    return seqlib::testing::Summary("chain_of_memories");
}

} // namespace
} // namespace agblib::chain_of_memories

int main()
{
    return agblib::chain_of_memories::RunTests();
}
