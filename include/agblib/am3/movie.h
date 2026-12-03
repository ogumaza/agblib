// SPDX-License-Identifier: MIT

// Locating am3's movie player in a ROM: the player's routines, the game's set-up of it and the game's movies.
//
// Kingdom Hearts: Chain of Memories credits am3 with its movie compression. Its movies play on a player that decodes
// each frame's picture and sound from the cartridge. The sound goes to FIFO A, or to FIFOs A and B in stereo, from a
// ring in the work memory. Timer 0 paces the FIFOs. A DMA that the player's tick restarts at each vertical blank feeds
// them from the ring. The ring has no flow control: the decode of each frame writes the next part of it.
//
// The game's movie mode sets up two heaps and passes their allocators to the player (init), opens the movie (open),
// plays it (play) and closes it (close). Play returns only after the movie's last frame. Before each frame, it waits
// for the frame's time on a line clock: the tick adds a frame's lines to the clock at each vertical blank, and the
// game's handler of the vertical blank calls the tick. Play takes a routine that it calls after each frame, for the
// game's skip with a key. With 0, it calls none.
//
// The player is Thumb code. A table of the games gives each release's routines and movies. Detection checks the
// routines by their first instructions, takes the routines that play calls from its calls, and reads each movie's
// header.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"

namespace agblib::am3
{

using agblib::agb::Rom;

// A movie's header: the picture's width and height in pixels, its frames per second (an IEEE single), the frames, a
// word that isn't read here, the sound's channels (1 or 2), the sound's rate in hertz, a word that isn't read here,
// and the count of entries of the table of frame types that follows.
constexpr uint32_t kMovieWidth = 0x00;
constexpr uint32_t kMovieHeight = 0x04;
constexpr uint32_t kMovieFrameRate = 0x08;
constexpr uint32_t kMovieFrames = 0x0C;
constexpr uint32_t kMovieChannels = 0x14;
constexpr uint32_t kMovieSampleRate = 0x18;
constexpr uint32_t kMovieHeaderSize = 0x24;

// The size of the picture that the player draws: the GBA's screen.
constexpr uint32_t kScreenWidth = 240;
constexpr uint32_t kScreenHeight = 160;

// A movie, read from its header.
struct Movie
{
    uint32_t address = 0;
    double frame_rate = 0; // frames per second
    uint32_t frames = 0;
    uint32_t channels = 0;
    uint32_t sample_rate = 0;

    // The movie's length in milliseconds: its frames at its frame rate.
    double LengthMs() const;
};

// A heap of the game's that the player allocates from: the game's routine that sets it up (Thumb, with bit 0 set), and
// the area that the game's movie mode passes to it (r0 = the start, r1 = the size).
struct Heap
{
    uint32_t init = 0;
    uint32_t start = 0;
    uint32_t size = 0;
};

// The routines that the game calls, with bit 0 set (Thumb).
struct GameRoutines
{
    uint32_t init = 0;  // r0 to r3 = the allocators
    uint32_t open = 0;  // r0 = the movie's header; returns 0 when the movie can't be opened
    uint32_t play = 0;  // r0 = the routine to call after each frame, or 0; r1 = that routine's argument
    uint32_t close = 0; // stops the sound and frees the movie
    uint32_t tick = 0;  // the routine of the vertical blank
};

// The routines that play calls besides the routine that it calls after each frame, with bit 0 set (Thumb). Each takes
// the open movie's context, the word at `context`, in r0 unless it says otherwise.
struct PlayRoutines
{
    uint32_t context = 0;

    uint32_t size = 0;         // r1, r2 = where to store the picture's width and height
    uint32_t draw = 0;         // r1 = where in the video memory to draw the frame
    uint32_t next = 0;         // moves to the next frame; returns 0 after the last
    uint32_t start_sound = 0;  // no argument: starts timer 0
    uint32_t sound_kind = 0;   // returns 0 for a movie without sound, 1 for mono and 2 for stereo
    uint32_t wait = 0;         // returns 1 once the next frame is due on the line clock
    uint32_t sound_bytes = 0;  // returns the bytes of sound in the frame, for each channel
    uint32_t sound_space = 0;  // r0 = the channel, r1 = the bytes; r2, r3, [sp], [sp + 4] = where to store 4 words
    uint32_t decode_sound = 0; // r1 to r3, [sp] to [sp + 16] = channel 0's 4 words, then channel 1's
    uint32_t commit = 0;       // r0 = the channel: moves the channel's write position on
    uint32_t more_sound = 0;   // returns 0 after the movie's last sound
};

// A release of a game with the player: its game code and software version, the routines, the game's heaps and
// allocators (Thumb, with bit 0 set), the value of WAITCNT that the game runs with, and its movies' headers by the
// game's number of the movie, from 1.
struct Game
{
    const char* code = "";
    uint8_t version = 0;
    GameRoutines routines;
    std::array<Heap, 2> heaps; // in the order that the game sets them up
    std::array<uint32_t, 4> allocators = {};
    uint16_t waitcnt = 0;
    std::vector<uint32_t> movies;
};

// The games that detection knows.
const std::vector<Game>& Games();

struct DriverInfo
{
    Game game;
    PlayRoutines play;
    std::vector<Movie> movies; // by the game's number of the movie, from 1: movies[0] is movie 1
    std::vector<std::string> log;
};

// Reads the movie whose header is at `address`. Returns false and sets `error` when the header isn't one of a movie of
// the player's: a picture of the screen's size, a frame rate above 0, frames, one or two channels and a rate.
bool ReadMovie(const Rom& rom, uint32_t address, Movie& movie, std::string& error);

// Checks the first instructions of the player's play at `play` (with bit 0 set) and reads the routines that it calls
// from its calls. Returns false and sets `error` when the code isn't the player's play.
bool ReadPlayRoutines(const Rom& rom, uint32_t play, PlayRoutines& routines, std::string& error);

// Finds the player in `rom` by the game code. Returns false and leaves `error` empty for a game that the table doesn't
// name. Returns false and sets `error` when the game's routines don't start with the player's code or a movie can't be
// read.
bool DetectDriver(const Rom& rom, DriverInfo& info, std::string& error);

} // namespace agblib::am3
