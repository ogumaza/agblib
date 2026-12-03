// SPDX-License-Identifier: MIT

#include "agblib/chain_of_memories/stream.h"

#include <cstdint>
#include <string>
#include <vector>

#include "agblib/agb/gba.h"
#include "agblib/agb/thumb.h"

namespace agblib::chain_of_memories
{
namespace
{

using agblib::agb::BlTarget;
using agblib::agb::CheckRoutines;
using agblib::agb::FindRelease;
using agblib::agb::Hex;
using agblib::agb::RoutineCode;
using agblib::agb::ThumbLiteral;

constexpr const char* kName = "the stream player of Kingdom Hearts: Chain of Memories";

// The first instructions of the routines, and where they load words and call the player's other routines. The start
// sets `playing` to 1, gets the stream and opens it, gets the rate and sets the FIFO up, sets the game's handler of the
// vertical blank, and starts the timer and the DMA.
constexpr const char* kStartCode =
    "B500 49xx 2001 7008 Fxxx Fxxx Fxxx Fxxx Fxxx Fxxx 0400 0C00 Fxxx Fxxx 48xx Fxxx "
    "Fxxx Fxxx Fxxx BC01 4700";
constexpr uint32_t kStartPlayingLoad = 0x02;
constexpr uint32_t kStartStreamCall = 0x08;
constexpr uint32_t kStartOpenCall = 0x0C;
constexpr uint32_t kStartRateCall = 0x10;
constexpr uint32_t kStartFifoCall = 0x18;

constexpr const char* kPollCode = "B510 4Cxx 7820 2801 D107 Fxxx Fxxx 7020 0600 2800 D101 Fxxx Fxxx BC10 BC01 4700";
constexpr uint32_t kPollPlayingLoad = 0x02;
constexpr uint32_t kPollDecodeCall = 0x0A;
constexpr uint32_t kPollStopCall = 0x16;

constexpr const char* kTickCode = "B500 48xx 7800 2801 D101 Fxxx Fxxx BC01 4700";
constexpr uint32_t kTickPlayingLoad = 0x02;

constexpr const char* kStopCode = "B500 Fxxx Fxxx Fxxx Fxxx Fxxx Fxxx Fxxx Fxxx BC01 4700";
constexpr uint32_t kStopHandlerCall = 0x02;

// The routines that those call: the stream's getter and the rate's, the reset of the game's handler, the open and the
// poll's decode, the set-up of the FIFO, and the look-up in the rate table.
constexpr const char* kGetterCode = "48xx 4770";
constexpr const char* kHandlerResetCode = "48xx 6800 49xx 6001 48xx 6001 4770";
constexpr uint32_t kHandlerResetWordLoad = 0x00;
constexpr uint32_t kHandlerResetLoad = 0x08;

constexpr const char* kOpenCode = "B570 49xx 2381 019B 18CA 4Cxx 4291 D203 2300 C108 4291 D3FC";
constexpr uint32_t kOpenDecoderCall = 0x3A;
constexpr const char* kDecodeCode = "B570 49xx 4Cxx 6822 2680 00B6 1990 6809";
constexpr uint32_t kDecodeDecoderCall = 0x30;
constexpr const char* kDecoderCode = "B530 1C15 4Bxx 4Axx 6011";

// The decoder's bytes, with the routines after it that it calls and the literals of both.
constexpr uint32_t kDecoderSize = 0x84;

constexpr const char* kFifoCode = "B5F0 B081 4Cxx 4669 1C22 Fxxx Fxxx";
constexpr uint32_t kFifoLookUpCall = 0x0A;
constexpr const char* kLookUpCode = "B5F0 4647 B480 1C07 468C 4690 2500 4Exx";
constexpr uint32_t kLookUpTableLoad = 0x0E;

// A row of the rate table: the rate, the samples a vertical blank and the timer's reload. A rate of 0 ends the table.
constexpr uint32_t kRateRow = 12;
constexpr uint32_t kMaxRates = 32;
constexpr uint32_t kTimerRange = 0x10000;

bool ReadRate(const Rom& rom, DriverInfo& info, std::string& error)
{
    bool found = false;
    for (uint32_t i = 0; i < kMaxRates; i++)
    {
        const uint32_t row = info.rate_table + i * kRateRow;
        if (!rom.Contains(row, kRateRow))
        {
            break;
        }

        const uint32_t rate = rom.U32(row);
        if (rate == 0)
        {
            info.rate_table_end = row + 4;
            break;
        }

        if (rate == info.sample_rate && !found)
        {
            info.vblank_samples = rom.U32(row + 4);
            info.timer_reload = rom.U32(row + 8) & (kTimerRange - 1);
            found = true;
        }
    }

    if (!found || info.rate_table_end == 0)
    {
        error = std::string(kName) + ": no " + std::to_string(info.sample_rate) + " Hz in the rate table at " +
                Hex(info.rate_table);
        return false;
    }

    return true;
}

// Reads the player's words from the code of its routines, each of which CheckRoutines() has passed.
bool ReadRoutines(const Rom& rom, DriverInfo& info, std::string& error)
{
    const auto target = [&rom](uint32_t routine, uint32_t offset)
    {
        return BlTarget(rom, (routine & ~1u) + offset);
    };
    const auto literal = [&rom](uint32_t routine, uint32_t offset)
    {
        return ThumbLiteral(rom, (routine & ~1u) + offset);
    };

    const GameRoutines& r = info.game.routines;
    const uint32_t stream_getter = target(r.start, kStartStreamCall);
    const uint32_t rate_getter = target(r.start, kStartRateCall);
    const uint32_t open = target(r.start, kStartOpenCall);
    const uint32_t fifo = target(r.start, kStartFifoCall);
    const uint32_t handler_reset = target(r.stop, kStopHandlerCall);
    const uint32_t decode = target(r.poll, kPollDecodeCall);
    const std::vector<RoutineCode> called = {
        {"stream", stream_getter, kGetterCode},
        {"rate", rate_getter, kGetterCode},
        {"open", open, kOpenCode},
        {"FIFO", fifo, kFifoCode},
        {"handler reset", handler_reset, kHandlerResetCode},
        {"decode", decode, kDecodeCode},
        {"rate look-up", target(fifo, kFifoLookUpCall), kLookUpCode},
        {"decoder", target(open, kOpenDecoderCall), kDecoderCode},
    };
    if (!CheckRoutines(rom, kName, called, error))
    {
        return false;
    }

    info.playing = literal(r.tick, kTickPlayingLoad);
    info.handler = literal(handler_reset, kHandlerResetLoad);
    info.handler_word = literal(handler_reset, kHandlerResetWordLoad);
    info.decoder = target(open, kOpenDecoderCall) | 1;
    info.decoder_end = (info.decoder & ~1u) + kDecoderSize;
    info.sample_rate = literal(rate_getter, 0);
    info.rate_table = literal(target(fifo, kFifoLookUpCall), kLookUpTableLoad);

    // The routines have to use the same words and the same decoder, and the poll has to call the table's stop.
    if (literal(r.poll, kPollPlayingLoad) != info.playing || literal(r.start, kStartPlayingLoad) != info.playing ||
        target(r.poll, kPollStopCall) != (r.stop & ~1u) || target(decode, kDecodeDecoderCall) != (info.decoder & ~1u))
    {
        error = std::string(kName) + ": the routines at " + Hex(r.start & ~1u) + " don't work together";
        return false;
    }

    info.stream.address = literal(stream_getter, 0);

    return true;
}

} // namespace

bool IsFrame(uint32_t word)
{
    return (word & 0xFF) == kFrameMark;
}

uint32_t FrameStep(uint32_t word)
{
    // The game's code counts the step in words: the third byte is the count's high byte, the fourth its low byte.
    return ((word >> 8) & 0xFF00) * 4 + (word >> 24) * 4;
}

uint32_t Stream::Samples() const
{
    return frames * kFrameSamples;
}

bool ReadStream(const Rom& rom, uint32_t address, Stream& stream, std::string& error)
{
    stream = Stream();
    stream.address = address;

    uint32_t at = address;
    for (;;)
    {
        if (!rom.Contains(at, 4))
        {
            error = std::string(kName) + ": the stream at " + Hex(address) + " leaves the ROM";
            return false;
        }

        const uint32_t word = rom.U32(at);
        if (!IsFrame(word))
        {
            break;
        }

        const uint32_t step = FrameStep(word);
        if (step == 0)
        {
            error = std::string(kName) + ": the frame at " + Hex(at) + " doesn't lead to another";
            return false;
        }

        at += step;
        stream.frames++;
    }

    if (stream.frames == 0)
    {
        error = std::string(kName) + ": no stream at " + Hex(address);
        return false;
    }

    stream.end = at;

    return true;
}

const std::vector<Game>& Games()
{
    static const std::vector<Game> kGames = {
        {"B8CE", 0, {0x08116E99, 0x08116ECD, 0x08116EF1, 0x08116F09}, 17891},
        {"B8CJ", 0, {0x08116F15, 0x08116F49, 0x08116F6D, 0x08116F85}, 17919},
        {"B8CP", 0, {0x081159B1, 0x081159E5, 0x08115A09, 0x08115A21}, 17893},
    };
    return kGames;
}

double DriverInfo::LengthMs() const
{
    const double rate = double(agb::kSecondCycles) / double(kTimerRange - timer_reload);

    return double(stream.Samples()) * 1000.0 / rate;
}

bool DetectDriver(const Rom& rom, DriverInfo& info, std::string& error)
{
    if (!FindRelease(rom, Games(), info))
    {
        return false;
    }

    const GameRoutines& r = info.game.routines;
    const std::vector<RoutineCode> routines = {
        {"start", r.start, kStartCode},
        {"poll", r.poll, kPollCode},
        {"tick", r.tick, kTickCode},
        {"stop", r.stop, kStopCode},
    };
    if (!CheckRoutines(rom, kName, routines, error) || !ReadRoutines(rom, info, error))
    {
        return false;
    }

    if (!ReadStream(rom, info.stream.address, info.stream, error) || !ReadRate(rom, info, error))
    {
        return false;
    }

    info.log.push_back(std::string(kName) + " (" + info.game.code + "): start at " + Hex(r.start & ~1u));
    info.log.push_back("stream at " + Hex(info.stream.address) + ": " + std::to_string(info.stream.frames) +
                       " frames, " + std::to_string(info.stream.Samples()) + " samples at " +
                       std::to_string(info.sample_rate) + " Hz");

    return true;
}

} // namespace agblib::chain_of_memories
