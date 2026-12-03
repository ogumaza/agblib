// SPDX-License-Identifier: MIT

// The NES programs of the Classic NES Series: which games are known, what a song of each is, and a run of the NES
// program that plays one song.
//
// A NES program plays a song when its code stores a request, a value, in a variable of its sound driver. The driver
// runs once a frame, a tick, in the handler of the NMI. A ripper's set keeps the whole game, and writes a small player
// over places of the NES program in the work memory (player_patch.h): a store of the request and a wait in place of the
// game, and in the NMI's handler, the call of the sound driver alone.
//
// The program of most of the games is a NES cartridge's. Zelda II of the Famicom Mini series is the game of the Famicom
// Disk System. Its emulator keeps copies of the disk and of the Disk System's BIOS in the work memory, and has no disk
// drive. The music is in several files of the disk that take one another's place. The player loads the files of its
// song with the BIOS first. The emulator plays recorded clips from the cartridge for the Disk System's sound channel.
//
// ProgramRun runs such a patched program on ntdlib's 6502, with the cartridge's mapper or the Disk System, and the log
// of its writes to the APU (the NES's sound unit). Its PPU and its controllers are only what a reset code waits for. A
// read of the PPU's status clears the flag of the vertical blank, and the next vertical blank comes before the read
// after the next one. No button is held. Each tick is one NMI. On the GBA, a tick is one frame of 280,896 cycles. The
// emulator loses a frame now and then, where the run has none.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "agblib/agb/gba.h"
#include "agblib/agb/rom.h"

namespace agblib::classic_nes
{

using agblib::agb::Rom;

namespace internal
{

class Machine;

} // namespace internal

// A request: the value that plays a song or an effect, and the NES address of the variable that takes it. A song is a
// request that the driver plays as a list of notes: each note has a pitch of the driver's note table, and a length or a
// time in the data. Every other request is an effect: a sample, noise, a sweep, or values that code or a table writes
// tick by tick.
struct Request
{
    friend bool operator==(const Request&, const Request&) = default;

    uint16_t address = 0;
    uint8_t value = 0;
    bool song = false;

    // The state of the game in which the driver takes the request: for a game with a state, the value of
    // Game::state_variable, and for a Disk System game, the index in DiskSystem::states.
    uint8_t state = 0;

    // The routine of the sound driver that takes the request, where it isn't Game::driver.
    std::optional<uint16_t> driver = std::nullopt;
};

// A variable of a sound driver that takes requests: one bit a request, for the bits that a request can have, then the
// other values that a request can have. The driver of a game can have a bit that the game never sets alone, such as one
// that selects a level, and loop without end or play other data for it.
struct RequestVariable
{
    uint16_t address = 0;
    uint8_t bits = 0xFF;
    std::vector<uint8_t> values = {};

    // The bits whose requests are songs, and whether the requests of `values` are. A variable comes twice where the
    // requests of its values differ.
    uint8_t song_bits = 0xFF;
    bool song_values = true;

    // The state and the routine of each request (Request::state and Request::driver).
    uint8_t state = 0;
    std::optional<uint16_t> driver = std::nullopt;
};

// The value of the NES's RAM at power-on in the second generation of the emulator.
constexpr uint8_t kPowerOnRam = 0xDA;

// A range of bytes of the cartridge: the offset of its first byte, and that of one past the last byte.
struct ContentSpan
{
    friend bool operator==(const ContentSpan&, const ContentSpan&) = default;

    uint32_t start = 0;
    uint32_t end = 0;
};

// The files that a Disk System game has in the memory in one of its states.
struct DiskState
{
    // The NES address of the game's list of the files' IDs, which $FF ends, and the side of the disk.
    uint16_t files = 0;
    uint8_t side = 0;

    // Game::frames_before_first_tick of the songs of this state.
    uint32_t frames_before_first_tick = 0;
};

// A Disk System game. Its NES program (Game::prg) starts with the emulator's copy of the disk (disk.h), and the
// emulator's copy of the BIOS is in it too.
struct DiskSystem
{
    // The size of the copy of the disk, and the offset in the NES program of the BIOS, which has 8 KiB at $E000.
    uint32_t disk_size = 0;
    uint32_t bios = 0;

    // The file with the program that the emulator loads at the start: the offset in the NES program of its data, and
    // the NES address that the data goes to.
    uint32_t program_file = 0;
    uint16_t program_address = 0;

    // The NES address of the disk's ID that the game passes to the BIOS, and the address of the instruction that calls
    // the driver in the handler of the NMI's first vector in the RAM ($DFF6). The handler calls the driver alone. Both
    // are in the program's file.
    uint16_t disk_id = 0;
    uint16_t driver_call = 0;

    std::vector<DiskState> states;

    // The bank of clips in the cartridge, with the lists that the emulator looks a clip up in. It must also be one of
    // Game::content.
    ContentSpan clips;
};

// A game whose NES program is known: the game code and the software version of the cartridge, and the program, by the
// SHA-1 of the bytes that the loader leaves in the work memory. The hash ties the addresses in the NES program to the
// image.
struct Game
{
    std::string code;
    uint8_t version = 0;
    std::string prg_sha1; // 40 lowercase hex digits

    // Where the NES program is in the work memory, and its size. Without `disk`, the program has the mapper MMC1, with
    // 16 KiB banks. The last bank is always at $C000.
    uint32_t prg = 0;
    uint32_t prg_size = 0;

    // Where the emulator keeps the NES's RAM in the work memory, and the value of its bytes at power-on.
    uint32_t ram = 0;
    uint8_t power_on_ram = kPowerOnRam;

    // The game's content in the cartridge, after the header, in order. Everything else is filler or copies of the
    // content.
    std::vector<ContentSpan> content;

    // The frames from the cartridge's entry code to the first tick of the sound driver in a set, measured in mGBA. A
    // Disk System game has them in its states (FramesBeforeFirstTick()).
    uint32_t frames_before_first_tick = 0;

    // The place in the last bank where the reset code ends, and the handler of the NMI there. The NMI is still off
    // there, or no NMI comes before the player has stored the request.
    //
    // In a Disk System game, `reset_end` is the NES address of the start of the game's reset code in the program's
    // file, where the player goes, and `nmi_handler` the handler of the NMI's first vector in the RAM, which stays.
    uint16_t reset_end = 0;
    uint16_t nmi_handler = 0;

    // The routine in the last bank that switches the bank at $8000 to A, the sound driver's bank and its routine.
    uint16_t switch_bank = 0;
    uint8_t driver_bank = 0;
    uint16_t driver = 0;

    // The Disk System's facts, for a game of the Disk System. Its driver is in no bank.
    std::optional<DiskSystem> disk;

    // The variable of the game's state, for a driver whose music depends on it. The player stores the state of the
    // request there (Request::state).
    std::optional<uint16_t> state_variable;

    // The variables that take the requests, in the order of the requests' numbers. A request's number is its index in
    // RequestsOf(requests). The list grows only at its end. A variable comes once for each state. The list has each way
    // that the game plays a request once. It leaves out a request that plays the same in another state of the list, and
    // one that plays the data of a listed request another way and that the game never makes.
    std::vector<RequestVariable> requests;
};

// The known games.
const std::vector<Game>& Games();

// Finds the game of `rom` in `games` by the game code and the version. Returns null for another game.
const Game* FindGame(const Rom& rom, std::span<const Game> games = Games());

// The NES program in the work memory `ewram` (BootedMemory::ewram), whose first byte is at agb::kEwramBase. Throws
// std::runtime_error when it isn't the program of `game`.
std::vector<uint8_t> ProgramOf(const Game& game, std::span<const uint8_t> ewram);

// The bank of clips of `game` in its cartridge `rom`, as a view of the image: DiskSystem::clips, or nothing for a game
// without one. Throws std::runtime_error when the bank isn't in the image.
std::span<const uint8_t> ClipsOf(const Game& game, const Rom& rom);

// The frames from the cartridge's entry code to the first tick of the sound driver in a set that plays `request`.
uint32_t FramesBeforeFirstTick(const Game& game, const Request& request);

// The requests that `variables` take, by variable: one for each bit from the lowest up, then one for each value.
std::vector<Request> RequestsOf(std::span<const RequestVariable> variables);

// A write to a register of the APU ($4000 to $4013, $4015 and $4017) or of the Disk System's sound channel ($4040 to
// $4089), at a tick counted from 0. The writes of the reset code have none.
struct ApuWrite
{
    friend bool operator==(const ApuWrite&, const ApuWrite&) = default;

    std::optional<uint32_t> tick;
    uint16_t address = 0;
    uint8_t value = 0;
};

// The size of the NES's RAM.
constexpr size_t kNesRamSize = 0x800;

// A run of the NES program of a song.
class ProgramRun
{
public:
    // A run of `prg`, a whole number of 16 KiB banks with the player's patch applied, on RAM whose bytes are all
    // `power_on_ram` (Game::power_on_ram). Throws std::invalid_argument for a size that the mapper doesn't have.
    explicit ProgramRun(std::span<const uint8_t> prg, uint8_t power_on_ram = kPowerOnRam);

    // A run of `prg`, the NES program of `game` with the player's patch applied. `clips` is the bank of clips
    // (ClipsOf()), which the run keeps a view of. Throws as the other constructor does, std::invalid_argument for clips
    // that aren't the game's, and for a disk that can't be read, std::runtime_error.
    ProgramRun(const Game& game, std::span<const uint8_t> prg, std::span<const uint8_t> clips = {});

    ProgramRun(const ProgramRun&) = delete;
    ProgramRun& operator=(const ProgramRun&) = delete;
    ~ProgramRun();

    // Runs the reset code to its wait, an instruction that jumps to itself. Throws std::runtime_error when the code
    // doesn't reach one, or has an undocumented opcode.
    void Start();

    // Runs one NMI, to the next wait. Throws as Start() does, when the program has the NMI off, and when the lookup of
    // a clip goes past its bank.
    void Tick();

    // The ticks that have run.
    uint32_t Ticks() const;

    // The NES's RAM, as the games' emulator keeps it: bit 5 of the P that an NMI pushes is clear. The 6502 sets it.
    std::span<const uint8_t, kNesRamSize> Ram() const;

    // What the next ticks depend on: the RAM, the CPU's registers, what the APU's status depends on, once the program
    // has read it, and for a cartridge, the mapper's registers and the cartridge RAM up to its last written byte, or
    // for a disk, the bytes that the program has written to the program RAM ($6000 to $DFFF).
    std::vector<uint8_t> State() const;

    // Whether a channel of the APU sounds in the tick that ran last, or a clip of the Disk System's channel.
    bool Sounds() const;

    // The writes to the APU so far, in order.
    const std::vector<ApuWrite>& Writes() const;

private:
    std::unique_ptr<internal::Machine> machine_;
};

// How a song plays: the ticks to its end, or the start and the length of its loop.
struct SongTicks
{
    // Whether no channel of the APU ever sounds.
    bool silent = false;

    // For a song that ends: the ticks up to the end of the last one that sounds.
    std::optional<uint32_t> end;

    // For a song that loops: the ticks before the loop, and the loop's ticks. A program that goes on with one sound
    // without a change has a loop of 1 tick.
    std::optional<uint32_t> loop_start;
    std::optional<uint32_t> loop_ticks;

    // ProgramRun::Ram() after the first tick. The emulator's copy of the RAM (Game::ram) has the same bytes after the
    // first tick of a set that plays the song.
    std::vector<uint8_t> first_ram;
};

// The ticks after which a run without a loop or an end stops: 20 minutes of the GBA's frames.
constexpr auto kMaxTicks = static_cast<uint32_t>(20 * 60 * agb::kSecondCycles / agb::kFrameCycles);

// Runs the song of `request` on `prg`, the NES program of `game` (ProgramOf()), with the bank of clips `clips`. A loop
// is the first exact repeat of ProgramRun::State() after a tick. Where no tick of the repeated ones sounds, the song
// ends. A song with neither in `max_ticks` has neither `end` nor `loop_start`. Throws as ProgramRun and
// ApplyPlayerPatch() do.
SongTicks InspectSong(const Game& game, std::span<const uint8_t> prg, const Request& request,
                      std::span<const uint8_t> clips = {}, uint32_t max_ticks = kMaxTicks);

} // namespace agblib::classic_nes
