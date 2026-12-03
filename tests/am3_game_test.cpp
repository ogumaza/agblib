// SPDX-License-Identifier: MIT

// Tests of am3::PlayMovie() (agblib/am3/game_driver.h): the calls that it makes for a movie with mono sound, with
// stereo sound whose last sound comes before its last frame, and without sound. The player's routines here are short
// ARM programs that log each call. The wait says that a frame is due at every second call: each frame takes a tick.

#include <cstdint>
#include <functional>
#include <vector>

#include "ntdlib/arm/assembler.h"
#include "seqlib/testing/check.h"

#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/am3/game_driver.h"
#include "agblib/am3/movie.h"
#include "agblib/testing/agb_cart.h"

namespace agblib::am3
{
namespace
{

using agblib::agb::kEwramBase;
using agblib::agb::kRomBase;
using agblib::testing::agb_files::CartImage;
using ntdlib::arm::ArmAssembler;
using ntdlib::arm::Condition;

constexpr uint32_t kImageSize = 0x2000;

// The log: a word after the last record, then the records. A record is the routine's number, r0 to r3 and the first
// five words of the stack.
constexpr uint32_t kLogEnd = kEwramBase + 0x0FFC;
constexpr uint32_t kLog = kEwramBase + 0x1000;
constexpr uint32_t kRecordWords = 10;

// The movie's context, the word that holds it, and the words that set what the routines return.
constexpr uint32_t kContext = kEwramBase + 0x1234;
constexpr uint32_t kContextWord = kEwramBase + 0x0F00;
constexpr uint32_t kSoundKind = kEwramBase + 0x0F04;
constexpr uint32_t kMoreSound = kEwramBase + 0x0F08;
constexpr uint32_t kNextCalls = kEwramBase + 0x0F0C;
constexpr uint32_t kWaitCalls = kEwramBase + 0x0F10;

// The movie's frames, and the picture's size: 200 by 100 pixels, 20 from the left and 30 from the top.
constexpr uint32_t kFrames = 4;
constexpr uint32_t kFrameAddress = 0x06000000 + (30 * 240 + 20) * 2;
constexpr uint32_t kSoundBytes = 100;

enum Routine : uint32_t
{
    kSize = 1,
    kDraw,
    kNext,
    kStartSound,
    kKind,
    kWait,
    kTick,
    kBytes,
    kSpace,
    kDecode,
    kCommit,
    kMore,
};

constexpr uint16_t Bit(int r)
{
    return uint16_t(1u << r);
}

// A routine at `address` that logs its call as `routine`, then runs `body` and returns.
std::vector<uint8_t> LoggingRoutine(uint32_t address, Routine routine, const std::function<void(ArmAssembler&)>& body)
{
    ArmAssembler a(address);
    a.Push(Bit(4) | Bit(5));
    a.LoadConstant(4, kLogEnd);
    a.Ldr(5, 4);
    a.LoadConstant(12, routine);
    a.StrPost(12, 5, 4);
    for (int r = 0; r < 4; r++)
    {
        a.StrPost(r, 5, 4);
    }

    for (int i = 0; i < 5; i++)
    {
        a.Ldr(12, ntdlib::arm::kSp, 8 + 4 * i);
        a.StrPost(12, 5, 4);
    }

    a.Str(5, 4);
    a.Pop(Bit(4) | Bit(5));
    body(a);
    a.Bx(ntdlib::arm::kLr);
    return a.Finish();
}

// r0 = the word at `word`.
std::function<void(ArmAssembler&)> ReturnWord(uint32_t word)
{
    return [word](ArmAssembler& a)
    {
        a.LoadConstant(12, word);
        a.Ldr(0, 12);
    };
}

struct Run
{
    std::vector<std::vector<uint32_t>> calls; // the records of the log
    uint32_t frames = 0;
};

// Plays the test's movie with the routines' returns set by `sound_kind` and `more_sound`.
Run Play(uint32_t sound_kind, uint32_t more_sound)
{
    CartImage image(kImageSize);
    PlayRoutines routines;
    routines.context = kContextWord;
    uint32_t address = kRomBase + 0x200;
    const auto put = [&image, &address](Routine routine, const std::function<void(ArmAssembler&)>& body)
    {
        image.PutBytes(address, LoggingRoutine(address, routine, body));
        const uint32_t placed = address;
        address += 0x100;
        return placed;
    };
    const auto none = [](ArmAssembler&) {};

    routines.size = put(kSize,
                        [](ArmAssembler& a)
                        {
                            a.Mov(3, 200);
                            a.Str(3, 1);
                            a.Mov(3, 100);
                            a.Str(3, 2);
                        });
    routines.draw = put(kDraw, none);
    routines.next = put(kNext,
                        [](ArmAssembler& a)
                        {
                            const int done = a.NewLabel();
                            a.LoadConstant(12, kNextCalls);
                            a.Ldr(0, 12);
                            a.Add(0, 0, 1);
                            a.Str(0, 12);
                            a.Cmp(0, kFrames);
                            a.Mov(0, 1);
                            a.B(done, Condition::kCc);
                            a.Mov(0, 0);
                            a.Bind(done);
                        });
    routines.start_sound = put(kStartSound, none);
    routines.sound_kind = put(kKind, ReturnWord(kSoundKind));
    // Returns the low bit of its count of calls, which starts at 1: 0, then 1.
    routines.wait = put(kWait,
                        [](ArmAssembler& a)
                        {
                            a.LoadConstant(12, kWaitCalls);
                            a.Ldr(0, 12);
                            a.Add(0, 0, 1);
                            a.Str(0, 12);
                            a.And(0, 0, 1);
                        });
    const uint32_t tick = put(kTick, none);
    routines.sound_bytes = put(kBytes, [](ArmAssembler& a) { a.Mov(0, kSoundBytes); });
    // Stores the channel plus 0x100, 0x200, 0x300 and 0x400 through r2, r3, [sp] and [sp + 4].
    routines.sound_space = put(kSpace,
                               [](ArmAssembler& a)
                               {
                                   a.Add(12, 0, 0x100);
                                   a.Str(12, 2);
                                   a.Add(12, 0, 0x200);
                                   a.Str(12, 3);
                                   a.Ldr(1, ntdlib::arm::kSp);
                                   a.Add(12, 0, 0x300);
                                   a.Str(12, 1);
                                   a.Ldr(1, ntdlib::arm::kSp, 4);
                                   a.Add(12, 0, 0x400);
                                   a.Str(12, 1);
                               });
    routines.decode_sound = put(kDecode, none);
    routines.commit = put(kCommit, none);
    routines.more_sound = put(kMore, ReturnWord(kMoreSound));

    const agblib::agb::Rom rom = image.ToRom();
    agblib::agb::System gba(rom);
    gba.Store(kLogEnd, 4, kLog);
    gba.Store(kContextWord, 4, kContext);
    gba.Store(kSoundKind, 4, sound_kind);
    gba.Store(kMoreSound, 4, more_sound);
    gba.Store(kWaitCalls, 4, 1);

    Run run;
    run.frames = PlayMovie(gba, routines, tick);
    for (uint32_t record = kLog; record < gba.Load(kLogEnd, 4); record += 4 * kRecordWords)
    {
        std::vector<uint32_t> words;
        for (uint32_t i = 0; i < kRecordWords; i++)
        {
            words.push_back(gba.Load(record + 4 * i, 4));
        }

        run.calls.push_back(words);
    }

    return run;
}

std::vector<uint32_t> Routines(const Run& run)
{
    std::vector<uint32_t> routines;
    for (const std::vector<uint32_t>& call : run.calls)
    {
        routines.push_back(call[0]);
    }

    return routines;
}

void TestMono()
{
    const Run run = Play(1, 1);
    const std::vector<uint32_t> sound = {kBytes, kSpace, kDecode, kCommit, kMore};
    std::vector<uint32_t> expected = {kSize, kDraw, kNext, kStartSound, kKind};
    for (uint32_t frame = 1; frame < kFrames; frame++)
    {
        expected.insert(expected.end(), {kWait, kTick, kWait, kDraw, kNext});
        if (frame + 1 < kFrames)
        {
            expected.insert(expected.end(), sound.begin(), sound.end());
        }
    }

    SEQLIB_CHECK_EQ(run.frames, kFrames);
    SEQLIB_REQUIRE(Routines(run) == expected);

    // The size goes to the scratch, each frame to the middle of the screen, and the context to each routine that
    // takes it.
    SEQLIB_CHECK_EQ(run.calls[0][1], kContext);
    SEQLIB_CHECK_EQ(run.calls[0][2], kPlayScratch);
    SEQLIB_CHECK_EQ(run.calls[0][3], kPlayScratch + 4);
    SEQLIB_CHECK_EQ(run.calls[1][1], kContext);
    SEQLIB_CHECK_EQ(run.calls[1][2], kFrameAddress);
    SEQLIB_CHECK_EQ(run.calls[8][2], kFrameAddress);

    // Channel 0's space for the frame's bytes, its four words to the decode, and channel 1's words as 0.
    const std::vector<uint32_t>& space = run.calls[11];
    SEQLIB_CHECK_EQ(space[1], 0u);
    SEQLIB_CHECK_EQ(space[2], kSoundBytes);
    const std::vector<uint32_t>& decode = run.calls[12];
    const std::vector<uint32_t> decode_args(decode.begin() + 1, decode.end());
    SEQLIB_CHECK(decode_args == std::vector<uint32_t>({kContext, 0x100, 0x200, 0x300, 0x400, 0, 0, 0, 0}));
    SEQLIB_CHECK_EQ(run.calls[13][1], 0u);
}

void TestStereoSoundEndsFirst()
{
    // The decode of the first frame after the first is the last: more_sound returns 0.
    const Run run = Play(2, 0);
    const std::vector<uint32_t> expected = {kSize,   kDraw,   kNext,   kStartSound, kKind,  kWait,  kTick,
                                            kWait,   kDraw,   kNext,   kBytes,      kSpace, kBytes, kSpace,
                                            kDecode, kCommit, kCommit, kMore,       kWait,  kTick,  kWait,
                                            kDraw,   kNext,   kWait,   kTick,       kWait,  kDraw,  kNext};
    SEQLIB_CHECK_EQ(run.frames, kFrames);
    SEQLIB_REQUIRE(Routines(run) == expected);

    SEQLIB_CHECK_EQ(run.calls[11][1], 0u);
    SEQLIB_CHECK_EQ(run.calls[13][1], 1u);
    SEQLIB_CHECK_EQ(run.calls[13][2], kSoundBytes);
    const std::vector<uint32_t>& decode = run.calls[14];
    const std::vector<uint32_t> decode_args(decode.begin() + 1, decode.end());
    SEQLIB_CHECK(decode_args ==
                 std::vector<uint32_t>({kContext, 0x100, 0x200, 0x300, 0x400, 0x101, 0x201, 0x301, 0x401}));
    SEQLIB_CHECK_EQ(run.calls[15][1], 0u);
    SEQLIB_CHECK_EQ(run.calls[16][1], 1u);
}

void TestNoSound()
{
    const Run run = Play(0, 1);
    std::vector<uint32_t> expected = {kSize, kDraw, kNext, kStartSound, kKind};
    for (uint32_t frame = 1; frame < kFrames; frame++)
    {
        expected.insert(expected.end(), {kWait, kTick, kWait, kDraw, kNext});
    }

    SEQLIB_CHECK_EQ(run.frames, kFrames);
    SEQLIB_CHECK(Routines(run) == expected);
}

int RunTests()
{
    TestMono();
    TestStereoSoundEndsFirst();
    TestNoSound();

    return seqlib::testing::Summary("am3_game");
}

} // namespace
} // namespace agblib::am3

int main()
{
    return agblib::am3::RunTests();
}
