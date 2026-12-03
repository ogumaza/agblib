// SPDX-License-Identifier: MIT

// Locating the stream player of Kingdom Hearts: Chain of Memories in a ROM: the player's routines and the stream of the
// ending song.
//
// The game's music plays on MP2K, and the sound of its movies on am3's movie player. During the staff roll, the stream
// player plays a song from the cartridge instead: one stream of mono samples. The game's code decodes it. The stream is
// a chain of frames. Each starts with a word whose low byte is kFrameMark. The rest of the word gives the way to the
// next frame, and the frame's data follow. A frame decodes to kFrameSamples samples. A word without the mark ends the
// stream.
//
// The start decodes the first frames into a ring of 2,048 samples, sets the FIFO and the timer up, and starts DMA 1.
// The game's main loop calls the poll in each pass. The poll decodes the next frame once there is room for it in the
// ring. The game's handler of the vertical blank calls the tick. The tick moves a vertical blank's samples from the
// ring into one of two buffers and swaps them. The scene's code calls the stop. The stop resets the game's handler of
// the vertical blank, stops the DMA, and runs MP2K's init and m4aSoundVSyncOn. It leaves the byte that gates the tick
// at 1. The poll calls the stop too, at the end of the stream, with that byte at 0. The scene's code stops the song
// before that.
//
// The player is Thumb code. A table of the games gives the routines of each release. Detection checks the routines by
// their first instructions and takes the rest from the code: the stream, the rate, the row of the rate table and the
// words in the work memory.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"

namespace agblib::chain_of_memories
{

using agblib::agb::Rom;

// A frame's mark: the low byte of its first word.
constexpr uint32_t kFrameMark = 0x53;

// The samples of a frame.
constexpr uint32_t kFrameSamples = 512;

// Whether `word` is a frame's first word.
bool IsFrame(uint32_t word);

// The bytes from the start of the frame whose first word is `word` to the next frame.
uint32_t FrameStep(uint32_t word);

// A stream: the chain of frames from `address` to `end`, the address of the first word without the mark.
struct Stream
{
    uint32_t address = 0;
    uint32_t end = 0;
    uint32_t frames = 0;

    // The samples that the frames decode to.
    uint32_t Samples() const;
};

// Follows the chain from `address`. Returns false and sets `error` for a chain without a frame, a frame that gives no
// way to the next one and a chain that leaves the ROM.
bool ReadStream(const Rom& rom, uint32_t address, Stream& stream, std::string& error);

// The routines that the stub calls, with bit 0 set (Thumb).
struct GameRoutines
{
    uint32_t start = 0; // no argument: decodes the stream's first frames and starts the sound
    uint32_t poll = 0;  // each pass of the main loop: decodes more, and calls the stop at the end of the stream
    uint32_t tick = 0;  // the routine of the vertical blank: does nothing unless the byte `playing` is 1
    uint32_t stop = 0;  // stops the sound and hands it to MP2K again
};

// A release of the game: its game code and software version, its routines, and the frames from the game's call of the
// start to its call of the stop, as the game's scene makes them, measured in mGBA.
struct Game
{
    const char* code = "";
    uint8_t version = 0;
    GameRoutines routines;
    uint32_t stop_frames = 0;
};

// The releases that detection finds.
const std::vector<Game>& Games();

struct DriverInfo
{
    Game game;
    Stream stream;

    // The rate in hertz that the game passes to the player, then the samples a vertical blank and the reload of timer 0
    // that the rate table gives it.
    uint32_t sample_rate = 0;
    uint32_t vblank_samples = 0;
    uint32_t timer_reload = 0;
    uint32_t rate_table = 0;
    uint32_t rate_table_end = 0;

    // The work memory: the byte that is 1 while the player plays, the word with the address of the game's handler of
    // the vertical blank, and the word with the address of the word that the game's handler is stored through.
    uint32_t playing = 0;
    uint32_t handler = 0;
    uint32_t handler_word = 0;

    // The frame decoder's address and its end.
    uint32_t decoder = 0;
    uint32_t decoder_end = 0;

    std::vector<std::string> log;

    // The stream's length in milliseconds.
    double LengthMs() const;
};

// Finds the player in `rom` by the game code. Returns false and leaves `error` empty for a game that the table doesn't
// name. Returns false and sets `error` when the game's routines don't start with the player's code, or when the stream
// or the rate can't be read.
bool DetectDriver(const Rom& rom, DriverInfo& info, std::string& error);

} // namespace agblib::chain_of_memories
