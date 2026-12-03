// SPDX-License-Identifier: MIT

// Tests of the detection of am3's movie player (agblib/am3/movie.h) on synthetic data: a movie's header, the routines
// that play calls, and a game that the table doesn't name.

#include <bit>
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "seqlib/testing/check.h"

#include "agblib/agb/rom.h"
#include "agblib/am3/movie.h"
#include "agblib/testing/agb_cart.h"

namespace agblib::am3
{
namespace
{

using agblib::agb::kRomBase;
using agblib::testing::agb_files::CartImage;

constexpr uint32_t kImageSize = 0x4000;
constexpr uint32_t kMovie = kRomBase + 0x1000;
constexpr uint32_t kPlay = kRomBase + 0x2000;
constexpr uint32_t kContextWord = 0x0203C7C4;

// Play's first instructions, with each load of the context's word at kPlayLiterals and each call as 0.
constexpr uint16_t kPlayHead[] = {
    0xB590, 0xB095, 0xAF05, 0x6038, 0x6079, 0x4900, 0x6808, 0x1C39, 0x3130, 0x1C3A, 0x3234, 0,      0,      0x20F0,
    0x6B39, 0x1A40, 0x1041, 0x63B9, 0x20A0, 0x6B79, 0x1A40, 0x1041, 0x63F9, 0x4900, 0x6808, 0x6BF9, 0x1C0B, 0x011A,
    0x1A52, 0x0111, 0x6BBA, 0x1889, 0x1C0A, 0x0051, 0x23C0, 0x04DB, 0x18CA, 0x1C11, 0,      0,      0x4800, 0x6801,
    0x1C08, 0,      0,      0,      0,      0x4800, 0x6801, 0x1C08, 0,      0,      0x62B8, 0x6AB8};

// Where play calls each routine, and the routine that the test puts there: the size, the drawing, the next frame, the
// start of the sound, its kind, the wait, and the loop's drawing and next frame; then the bytes, the space, the decode,
// the commit and the test of more sound, first on the mono path, then on the stereo path.
struct Call
{
    uint32_t offset;
    uint32_t routine;
};

constexpr uint32_t kRoutines = kRomBase + 0x3000;
constexpr Call kCalls[] = {
    {0x16, kRoutines + 0x00},  {0x4C, kRoutines + 0x10},  {0x56, kRoutines + 0x20},  {0x5A, kRoutines + 0x30},
    {0x64, kRoutines + 0x40},  {0x8A, kRoutines + 0xB0},  {0xB8, kRoutines + 0x10},  {0xC2, kRoutines + 0x20},
    {0xE4, kRoutines + 0x50},  {0x100, kRoutines + 0x60}, {0x122, kRoutines + 0x70}, {0x128, kRoutines + 0x80},
    {0x132, kRoutines + 0x90}, {0x14A, kRoutines + 0x50}, {0x166, kRoutines + 0x60}, {0x170, kRoutines + 0x50},
    {0x18C, kRoutines + 0x60}, {0x1AE, kRoutines + 0x70}, {0x1B4, kRoutines + 0x80}, {0x1BA, kRoutines + 0x80},
    {0x1C4, kRoutines + 0x90},
};

// A cart with play at kPlay. Its loads of the context's word all read one literal after the code.
CartImage PlayCart()
{
    CartImage image(kImageSize);
    image.PutHalfwords(kPlay, std::vector<uint16_t>(std::begin(kPlayHead), std::end(kPlayHead)));
    const uint32_t literal = kPlay + 0x1F8;
    image.Put32(literal, kContextWord);
    for (const uint32_t load : {0x0Au, 0x2Eu, 0x50u, 0x5Eu})
    {
        const uint32_t base = (kPlay + load + 4) & ~3u;
        image.Put8(kPlay + load, uint8_t((literal - base) / 4));
    }

    for (const Call& call : kCalls)
    {
        image.PutBl(kPlay + call.offset, call.routine);
    }

    return image;
}

void TestReadMovie()
{
    CartImage image(kImageSize);
    image.Put32(kMovie + kMovieWidth, kScreenWidth);
    image.Put32(kMovie + kMovieHeight, kScreenHeight);
    image.Put32(kMovie + kMovieFrameRate, std::bit_cast<uint32_t>(15.0f));
    image.Put32(kMovie + kMovieFrames, 48);
    image.Put32(kMovie + kMovieChannels, 1);
    image.Put32(kMovie + kMovieSampleRate, 13379);

    Movie movie;
    std::string error;
    SEQLIB_REQUIRE(ReadMovie(image.ToRom(), kMovie, movie, error));
    SEQLIB_CHECK_EQ(movie.address, kMovie);
    SEQLIB_CHECK_EQ(movie.frames, 48u);
    SEQLIB_CHECK_EQ(movie.channels, 1u);
    SEQLIB_CHECK_EQ(movie.sample_rate, 13379u);
    SEQLIB_CHECK(movie.LengthMs() == 3200.0);

    // A picture that isn't the screen's, three channels or a frame rate of 0 isn't a movie's header.
    for (const auto& [offset, value] :
         std::vector<std::pair<uint32_t, uint32_t>>{{kMovieWidth, 120}, {kMovieChannels, 3}, {kMovieFrameRate, 0}})
    {
        CartImage broken = image;
        broken.Put32(kMovie + offset, value);
        error.clear();
        SEQLIB_CHECK(!ReadMovie(broken.ToRom(), kMovie, movie, error));
        SEQLIB_CHECK(!error.empty());
    }
}

void TestReadPlayRoutines()
{
    PlayRoutines routines;
    std::string error;
    SEQLIB_REQUIRE(ReadPlayRoutines(PlayCart().ToRom(), kPlay | 1, routines, error));
    SEQLIB_CHECK_EQ(routines.context, kContextWord);
    SEQLIB_CHECK_EQ(routines.size, (kRoutines + 0x00) | 1);
    SEQLIB_CHECK_EQ(routines.draw, (kRoutines + 0x10) | 1);
    SEQLIB_CHECK_EQ(routines.next, (kRoutines + 0x20) | 1);
    SEQLIB_CHECK_EQ(routines.start_sound, (kRoutines + 0x30) | 1);
    SEQLIB_CHECK_EQ(routines.sound_kind, (kRoutines + 0x40) | 1);
    SEQLIB_CHECK_EQ(routines.wait, (kRoutines + 0xB0) | 1);
    SEQLIB_CHECK_EQ(routines.sound_bytes, (kRoutines + 0x50) | 1);
    SEQLIB_CHECK_EQ(routines.sound_space, (kRoutines + 0x60) | 1);
    SEQLIB_CHECK_EQ(routines.decode_sound, (kRoutines + 0x70) | 1);
    SEQLIB_CHECK_EQ(routines.commit, (kRoutines + 0x80) | 1);
    SEQLIB_CHECK_EQ(routines.more_sound, (kRoutines + 0x90) | 1);

    // A stereo path that calls another decode isn't the player's.
    CartImage other = PlayCart();
    other.PutBl(kPlay + 0x1AE, kRoutines + 0xA0);
    error.clear();
    SEQLIB_CHECK(!ReadPlayRoutines(other.ToRom(), kPlay | 1, routines, error));
    SEQLIB_CHECK(!error.empty());

    // Nor is other code.
    CartImage changed = PlayCart();
    changed.Put16(kPlay + 0x1A, 0x20F1);
    error.clear();
    SEQLIB_CHECK(!ReadPlayRoutines(changed.ToRom(), kPlay | 1, routines, error));
    SEQLIB_CHECK(!error.empty());
}

void TestUnknownGame()
{
    // A game that the table doesn't name shows no sign of the player, even with play's code.
    CartImage image = PlayCart();
    image.SetGameCode("AXXE");
    DriverInfo info;
    std::string error;
    SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
    SEQLIB_CHECK(error.empty());

    // A game that it names, without the player's code there, is an error.
    image.SetGameCode("B8CE");
    SEQLIB_CHECK(!DetectDriver(image.ToRom(), info, error));
    SEQLIB_CHECK(!error.empty());
}

int RunTests()
{
    TestReadMovie();
    TestReadPlayRoutines();
    TestUnknownGame();

    return seqlib::testing::Summary("am3");
}

} // namespace
} // namespace agblib::am3

int main()
{
    return agblib::am3::RunTests();
}
