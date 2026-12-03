// SPDX-License-Identifier: MIT

#include "agblib/am3/movie.h"

#include <bit>
#include <cstdint>
#include <string>
#include <vector>

#include "agblib/agb/thumb.h"

namespace agblib::am3
{
namespace
{

using agblib::agb::BlTarget;
using agblib::agb::Hex;
using agblib::agb::MatchesThumb;
using agblib::agb::ThumbLiteral;

constexpr const char* kName = "am3's movie player";

// The first instructions of play, to its first wait: the size of the picture, the address in the video memory that
// centres it, the first frame, the start of the sound and the kind of the sound.
constexpr const char* kPlayCode =
    "B590 B095 AF05 6038 6079 49xx 6808 1C39 3130 1C3A 3234 Fxxx Fxxx 20F0 6B39 1A40 1041 63B9 20A0 6B79 1A40 1041 "
    "63F9 49xx 6808 6BF9 1C0B 011A 1A52 0111 6BBA 1889 1C0A 0051 23C0 04DB 18CA 1C11 Fxxx Fxxx 48xx 6801 1C08 Fxxx "
    "Fxxx Fxxx Fxxx 48xx 6801 1C08 Fxxx Fxxx 62B8 6AB8";

// Where play loads the address of the context's word, and where it calls each routine. The loop calls the wait, then
// the drawing and the next frame again, and the stereo path calls the routines of the sound again.
constexpr uint32_t kContextLoad = 0x0A;
constexpr uint32_t kSizeCall = 0x16;
constexpr uint32_t kDrawCall = 0x4C;
constexpr uint32_t kNextCall = 0x56;
constexpr uint32_t kStartSoundCall = 0x5A;
constexpr uint32_t kSoundKindCall = 0x64;
constexpr uint32_t kWaitCall = 0x8A;
constexpr uint32_t kLoopDrawCall = 0xB8;
constexpr uint32_t kLoopNextCall = 0xC2;
constexpr uint32_t kSoundBytesCall = 0xE4;
constexpr uint32_t kSoundSpaceCall = 0x100;
constexpr uint32_t kDecodeSoundCall = 0x122;
constexpr uint32_t kCommitCall = 0x128;
constexpr uint32_t kMoreSoundCall = 0x132;
constexpr uint32_t kStereoSoundBytesCalls[] = {0x14A, 0x170};
constexpr uint32_t kStereoSoundSpaceCalls[] = {0x166, 0x18C};
constexpr uint32_t kStereoDecodeSoundCall = 0x1AE;
constexpr uint32_t kStereoCommitCalls[] = {0x1B4, 0x1BA};
constexpr uint32_t kStereoMoreSoundCall = 0x1C4;

// The first instructions of the other routines that the game calls. Open stores the context, and close reads it.
constexpr const char* kInitCode = "B580 B084 466F 6038 6079 60BA 60FB 6879 68BA 68FB 6838 Fxxx Fxxx";
constexpr const char* kOpenCode = "B590 B090 AF05 6038 6838 Fxxx Fxxx 49xx 6008";
constexpr const char* kCloseCode = "B580 466F 48xx 6801 1C08 Fxxx Fxxx";
constexpr const char* kTickCode = "B580 466F Fxxx Fxxx Fxxx Fxxx BC80 BC01 4700";
constexpr uint32_t kOpenContextLoad = 0x0E;
constexpr uint32_t kCloseContextLoad = 0x04;

// The game's heap set-up: it names the heap, then makes it from r0 and r1. Each allocator loads its heap and calls the
// heap's routine.
constexpr const char* kHeapCode = "B530 1C04 1C0D 48xx Fxxx Fxxx 4Axx 1C20 1C29 Fxxx Fxxx";
constexpr const char* kAllocatorCode = "B500 49xx Fxxx Fxxx";

// Kingdom Hearts: Chain of Memories. Its three releases have the same player at three places. The movie mode sets up
// the heaps with these values, and hands init the allocators of the heap in IWRAM, then those of the heap in EWRAM.
constexpr Heap Iwram(uint32_t init)
{
    return {init, 0x03000400, 0x6800};
}

constexpr Heap Ewram(uint32_t init)
{
    return {init, 0x02000000, 0x34000};
}

constexpr uint16_t kChainOfMemoriesWaitcnt = 0x45B7;

} // namespace

double Movie::LengthMs() const
{
    return frame_rate > 0 ? double(frames) * 1000.0 / frame_rate : 0;
}

const std::vector<Game>& Games()
{
    static const std::vector<Game> kGames = {
        {"B8CE",
         0,
         {0x081181BD, 0x081181ED, 0x08118345, 0x08118539, 0x08118565},
         {Iwram(0x08000885), Ewram(0x08000861)},
         {0x08000929, 0x08000919, 0x080009D5, 0x080009C5},
         kChainOfMemoriesWaitcnt,
         {0x0815C3EC, 0x084E0F34, 0x084F4660, 0x0855CCB4, 0x086FBA14}},
        {"B8CP",
         0,
         {0x08116CDD, 0x08116D0D, 0x08116E65, 0x08117059, 0x08117085},
         {Iwram(0x080008C9), Ewram(0x080008A5)},
         {0x0800096D, 0x0800095D, 0x08000A19, 0x08000A09},
         kChainOfMemoriesWaitcnt,
         {0x0812FB24, 0x084B466C, 0x084C7D98, 0x085303EC, 0x086CF14C}},
        {"B8CJ",
         0,
         {0x08118239, 0x08118269, 0x081183C1, 0x081185B5, 0x081185E1},
         {Iwram(0x08000885), Ewram(0x08000861)},
         {0x08000929, 0x08000919, 0x080009D5, 0x080009C5},
         kChainOfMemoriesWaitcnt,
         {0x0814FC78, 0x084D47D8, 0x084E7F04, 0x08550558, 0x086EF2B8}},
    };
    return kGames;
}

bool ReadMovie(const Rom& rom, uint32_t address, Movie& movie, std::string& error)
{
    movie = Movie();
    movie.address = address;
    if (!rom.Contains(address, kMovieHeaderSize))
    {
        error = std::string(kName) + ": the movie at " + Hex(address) + " is outside the ROM";
        return false;
    }

    movie.frame_rate = double(std::bit_cast<float>(rom.U32(address + kMovieFrameRate)));
    movie.frames = rom.U32(address + kMovieFrames);
    movie.channels = rom.U32(address + kMovieChannels);
    movie.sample_rate = rom.U32(address + kMovieSampleRate);
    const bool screen =
        rom.U32(address + kMovieWidth) == kScreenWidth && rom.U32(address + kMovieHeight) == kScreenHeight;
    if (!screen || !(movie.frame_rate > 0) || movie.frames == 0 || movie.channels < 1 || movie.channels > 2 ||
        movie.sample_rate == 0)
    {
        error = std::string(kName) + ": no movie's header at " + Hex(address);
        return false;
    }

    return true;
}

bool ReadPlayRoutines(const Rom& rom, uint32_t play, PlayRoutines& routines, std::string& error)
{
    routines = PlayRoutines();
    const uint32_t at = play & ~1u;
    if (!MatchesThumb(rom, at, kPlayCode))
    {
        error = std::string(kName) + ": no play routine at " + Hex(at);
        return false;
    }

    const auto call = [&rom, at](uint32_t offset)
    {
        const uint32_t target = BlTarget(rom, at + offset);
        return target != 0 ? target | 1 : 0;
    };

    routines.context = ThumbLiteral(rom, at + kContextLoad);
    routines.size = call(kSizeCall);
    routines.draw = call(kDrawCall);
    routines.next = call(kNextCall);
    routines.start_sound = call(kStartSoundCall);
    routines.sound_kind = call(kSoundKindCall);
    routines.wait = call(kWaitCall);
    routines.sound_bytes = call(kSoundBytesCall);
    routines.sound_space = call(kSoundSpaceCall);
    routines.decode_sound = call(kDecodeSoundCall);
    routines.commit = call(kCommitCall);
    routines.more_sound = call(kMoreSoundCall);

    // The loop and the stereo path have to call the same routines.
    bool same = call(kLoopDrawCall) == routines.draw && call(kLoopNextCall) == routines.next &&
                call(kStereoDecodeSoundCall) == routines.decode_sound &&
                call(kStereoMoreSoundCall) == routines.more_sound;
    for (int i = 0; i < 2; i++)
    {
        same = same && call(kStereoSoundBytesCalls[i]) == routines.sound_bytes &&
               call(kStereoSoundSpaceCalls[i]) == routines.sound_space &&
               call(kStereoCommitCalls[i]) == routines.commit;
    }

    const uint32_t found[] = {routines.size,         routines.draw,   routines.next,        routines.start_sound,
                              routines.sound_kind,   routines.wait,   routines.sound_bytes, routines.sound_space,
                              routines.decode_sound, routines.commit, routines.more_sound};
    for (const uint32_t routine : found)
    {
        same = same && routine != 0 && rom.Contains(routine & ~1u, 2);
    }

    if (!same)
    {
        error = std::string(kName) + ": the play routine at " + Hex(at) + " doesn't call the player's routines";
        return false;
    }

    return true;
}

bool DetectDriver(const Rom& rom, DriverInfo& info, std::string& error)
{
    info = DriverInfo();
    const std::string code = rom.GameCode();
    const Game* game = nullptr;
    for (const Game& g : Games())
    {
        if (code == g.code && rom.Version() == g.version)
        {
            game = &g;
        }
    }

    if (game == nullptr)
    {
        return false;
    }

    info.game = *game;
    const GameRoutines& r = game->routines;
    if (!ReadPlayRoutines(rom, r.play, info.play, error))
    {
        return false;
    }

    struct Check
    {
        const char* name;
        uint32_t routine;
        const char* code;
    };
    std::vector<Check> checks = {
        {"init", r.init, kInitCode},
        {"open", r.open, kOpenCode},
        {"close", r.close, kCloseCode},
        {"tick", r.tick, kTickCode},
    };
    for (const Heap& heap : game->heaps)
    {
        checks.push_back({"heap", heap.init, kHeapCode});
    }

    for (const uint32_t allocator : game->allocators)
    {
        checks.push_back({"allocator", allocator, kAllocatorCode});
    }

    for (const Check& check : checks)
    {
        if (!MatchesThumb(rom, check.routine & ~1u, check.code))
        {
            error = std::string(kName) + ": no " + check.name + " routine at " + Hex(check.routine & ~1u);
            return false;
        }
    }

    if (ThumbLiteral(rom, (r.open & ~1u) + kOpenContextLoad) != info.play.context ||
        ThumbLiteral(rom, (r.close & ~1u) + kCloseContextLoad) != info.play.context)
    {
        error = std::string(kName) + ": open and close don't use play's context at " + Hex(info.play.context);
        return false;
    }

    for (const uint32_t address : game->movies)
    {
        Movie movie;
        if (!ReadMovie(rom, address, movie, error))
        {
            return false;
        }

        info.movies.push_back(movie);
    }

    info.log.push_back(std::string(kName) + " (" + code + "): play at " + Hex(r.play & ~1u) + ", " +
                       std::to_string(info.movies.size()) + " movies");
    for (size_t i = 0; i < info.movies.size(); i++)
    {
        const Movie& m = info.movies[i];
        info.log.push_back("movie " + std::to_string(i + 1) + " at " + Hex(m.address) + ": " +
                           std::to_string(m.frames) + " frames, " + std::to_string(m.channels) + " channel(s) at " +
                           std::to_string(m.sample_rate) + " Hz");
    }

    return true;
}

} // namespace agblib::am3
