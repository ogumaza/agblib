// SPDX-License-Identifier: MIT

#include "agblib/classic_nes/program.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "xsflib/sha1.h"

#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/classic_nes/player_patch.h"
#include "classic_nes/cartridge.h"
#include "classic_nes/disk_system.h"
#include "classic_nes/machine.h"

namespace agblib::classic_nes
{
namespace
{

// The size of the cartridge's header.
constexpr uint32_t kHeaderSize = 0xC0;

// The ticks for which a song whose state repeats runs on before its repeated ticks are judged: a sound that the driver
// no longer changes can fade for that long. The longest sample of the DMC takes 470 ticks.
constexpr uint32_t kSettleTicks = 512;

// Zelda II: The Adventure of Link (USA). The reset code's last part, in bank 5, turns the NMI on at $A6D5, and the code
// at $C010 waits for the game to start.
//
// Bank 6 has two drivers, with variables of their own. The title screen and the menus call the one at $8000, from the
// handler at $A610 of bank 5, through $C032. It takes the music in $EA, and the effects in $EB. The game calls the one
// at $9000 from $C1C1, through the NMI's handler at $C07B. It takes the music in $EB, the DMC's effects in $E9 and the
// other effects in $EC to $EF. The music that it plays depends on $0707: 0 outside the towns and the palaces, 1 and 2
// for the towns, 3 and 4 for the palaces, 5 for the Great Palace and 6 for the ending. The states 1 and 2, and 3 and 4,
// play the same songs.
//
// The music has the requests that the game's code makes in each state, without those that play the same as another:
// $10 of $EB, the fanfare of an item, plays the same in the states 0, 3 and 5. What the list leaves out: the requests
// that play nothing ($80 of $EB, which stops the music, $01 of $EF, which stops the effects, and the bits without
// code), the parts of the title song, which follow one another ($02 to $10 of $EA), the bits that play the notes of
// another bit with another envelope in a state where the game never sets them ($08 of $EB in state 0 and $04 in state
// 3), and $40 of $EB in state 6, where the song of state 5 ends instead of looping. The effects have every bit that has
// code. The game's code sets each of them but $20 of $EC. The driver compares $EC with $60 and $C0 before it looks at
// the bits.
//
// Four requests of $EC are songs: $08 ($9A20), $10 ($9A48), $20 ($9A70) and $C0 ($97E0). Each steps through a table of
// times and a table of notes, and plays the notes through the note routine $9042. The other requests outside the music
// are samples, noise, sweeps and pitches for each tick. $08 of $EE ($94ED) and $01 of $EB on the title screen ($819C)
// play three notes of the note table, but the notes and their times are in the code.
Game ZeldaII()
{
    constexpr uint16_t kTitleDriver = 0x8000;
    constexpr uint16_t kMusic = 0x00EB;

    return {.code = "FLBE",
            .version = 0,
            .prg_sha1 = "71781bc25d0207df341cc870459752814888d08b",
            .prg = agb::kEwramBase,
            .prg_size = 0x20000,
            .ram = 0x03007200,
            .content = {{kHeaderSize, 0x9DCC0}},
            .frames_before_first_tick = 21,
            .reset_end = 0xC010,
            .nmi_handler = 0xC07B,
            .switch_bank = 0xFFCC,
            .driver_bank = 6,
            .driver = 0x9000,
            .state_variable = 0x0707,
            .requests = {{.address = 0x00EA, .bits = 0x01, .driver = kTitleDriver},
                         {.address = kMusic, .bits = 0x17},
                         {.address = kMusic, .bits = 0x1F, .state = 1},
                         {.address = kMusic, .bits = 0x4B, .state = 3},
                         {.address = kMusic, .bits = 0x63, .state = 5},
                         {.address = kMusic, .bits = 0x0C, .state = 6},
                         {.address = kMusic, .bits = 0x0F, .song_bits = 0, .driver = kTitleDriver},
                         {.address = 0x00E9, .bits = 0x03, .song_bits = 0},
                         {.address = 0x00EC, .values = {0x60}, .song_bits = 0x38, .song_values = false},
                         {.address = 0x00EC, .bits = 0, .values = {0xC0}},
                         {.address = 0x00ED, .bits = 0xF6, .song_bits = 0},
                         {.address = 0x00EE, .bits = 0x3F, .song_bits = 0},
                         {.address = 0x00EF, .bits = 0x7E, .song_bits = 0}}};
}

// Zelda II of the Famicom Mini series, the Disk System game (Japan). The program's file ($03 of side A) has two sound
// drivers and the title music. The music of the game proper is in four program files that take one another's place at
// $C000: $28, and $29 over a part of it, on side A, and $20, $21 and $22 on side B. The game loads the files of a state
// through the routine $84EB, from the lists of IDs at $84C2. The states here are the title, whose list is the empty one
// at $84E7, $20 (outside the towns and the palaces), $21 (the towns), $22 (the palaces), and $28 with $29 (the Great
// Palace and the ending).
//
// The title screen and the menus call the driver at $C15C, from the handler of the NMI at $C9D0. It takes the music in
// $EA and the effects in $EB. The game calls the one at $6340, from the handler at $6CD8 and the main loop. It takes
// the music in $EB, the effects of the Disk System's channel in $EC and the other effects in $ED to $EF. $EA pauses it.
//
// The music has the bits of $EB that play in a state, but for five. $10 plays the same in $28 and $22 as in $20. $40
// plays the same in $21 as in $22, and the game stores it in $22 alone of the two ($DC09). $08 in $20 and $04 in $22
// play the notes of $04 and $02 with another envelope, and the game never requests them there. The title song's $01
// goes on to its other parts ($02 to $10 of $EA), which the game never requests. What the effects leave out: the bits
// without code, $01 of $EF, which stops the effects, and $02 of $EE in the states of $21, $22 and $28. There it plays
// for 80 ticks. Then $04 of $EB plays, as the state has it, with a loop of 448, 5,376 or 320 ticks. The game stores $02
// of $EE only at $8C7F, on the map.
//
// $EC compares the request with $C0 and $60 before it looks at the bits ($6983). Each request has a record at $6912: a
// list of volumes, a wavetable, a list of the modulator's settings and a list of notes, each with its tick, for the
// note table at $6500 through $63B5. $01, $02, $04, $08, $40, $80 and $C0 have lists of 2 to 12 notes: they are songs.
// $10, $20 and $60 have one note, which the modulator's list sweeps. $60 takes it from a table by the game's random
// byte $07DC, which is 0 here. The lists of $20, $40, $80 and $60 are in the program files, from $C2B2 on: those of $20
// in all four, those of $40 in $28 alone, those of $80 in $28 and $22 (the same), and those of $60 in $21 alone.
// The emulator plays one clip for each of the ten requests, whole and once. The title music uses the channel too: each
// of its notes there has a clip.
//
// $02 of $EE ($66BE) is a song too: it plays seven chords of three voices from tables of the note table's pitches, at
// the counts of the table at $663B. At its end it requests $04 of $EB, as on the map of the game in state $20. The
// other requests outside the music are noise, sweeps and pitches that code writes. $01 and $04 of $EE ($6657, $6679),
// $02 of $EF ($6400) and $01 of $EB on the title screen ($C1B9) play two or three notes of the note table, but the
// notes and their times are in the code.
Game DiskZeldaII()
{
    constexpr ContentSpan kClips = {0x2B0000, 0x3F7AEC};
    constexpr uint16_t kTitleDriver = 0xC15C;
    constexpr uint16_t kMusic = 0x00EB;
    constexpr uint16_t kExtra = 0x00EC;
    constexpr uint8_t kOutside = 1;
    constexpr uint8_t kTowns = 2;
    constexpr uint8_t kPalaces = 3;
    constexpr uint8_t kGreatPalace = 4;

    return {
        .code = "FLBJ",
        .version = 0,
        .prg_sha1 = "902f845279b0fc780b79726738d06e27d8a6b8ef",
        .prg = agb::kEwramBase,
        .prg_size = agb::kEwramSize,
        .ram = 0x03007200,
        .power_on_ram = 0x00,
        .content = {{kHeaderSize, 0x1F894}, kClips},
        .reset_end = 0x6C97,
        .nmi_handler = 0x6CD8,
        .driver = 0x6340,
        .disk =
            DiskSystem{.disk_size = 0x1B724,
                       .bios = 0x3E000,
                       .program_file = 0xFE,
                       .program_address = 0x6340,
                       .disk_id = 0x8471,
                       .driver_call = 0x6CDE,
                       .states = {{0x84E7, 0, 28}, {0x84CA, 1, 27}, {0x84D8, 1, 27}, {0x84DF, 1, 27}, {0x84C6, 0, 27}},
                       .clips = kClips},
        .requests = {{.address = 0x00EA, .bits = 0x01, .driver = kTitleDriver},
                     {.address = kMusic, .bits = 0x17, .state = kOutside},
                     {.address = kMusic, .bits = 0x1F, .state = kTowns},
                     {.address = kMusic, .bits = 0x4B, .state = kPalaces},
                     {.address = kMusic, .bits = 0x6F, .state = kGreatPalace},
                     {.address = kMusic, .bits = 0x0F, .song_bits = 0, .driver = kTitleDriver},
                     {.address = kExtra, .bits = 0x3F, .values = {0xC0}, .song_bits = 0x0F, .state = kOutside},
                     {.address = kExtra, .bits = 0, .values = {0x60}, .song_values = false, .state = kTowns},
                     {.address = kExtra, .bits = 0xC0, .state = kGreatPalace},
                     {.address = 0x00ED, .bits = 0xF6, .song_bits = 0, .state = kOutside},
                     {.address = 0x00EE, .bits = 0x37, .song_bits = 0x02, .state = kOutside},
                     {.address = 0x00EF, .bits = 0x7E, .song_bits = 0, .state = kOutside}}};
}

} // namespace

const std::vector<Game>& Games()
{
    // The variables of The Legend of Zelda's driver. The two releases have builds of the driver that differ in how they
    // handle bit 7 of $0601, and the same songs.
    //
    // $0600 is the music. Its value 6 is a song of its own: the driver compares the request with 6 before it looks at
    // the bits, and the game's code stores 6 at $A9B0 of bank 4. $0602 takes the short tunes. They have the form of the
    // music's tracks, and play in place of the music's second pulse. $0601 takes samples. Its value $12 is the sample
    // of bit 1, then the one of bit 4 again and again: the code at $A97C of bank 4 stores 2 and adds $10. $0603 takes
    // noise, and $0604 tones with a pitch for each tick.
    //
    // The driver has no sample for bit 7 of $0601 alone: it loops without end in the American release, and plays what
    // follows the samples' tables in the Japanese one. With another bit, bit 7 selects the level at which the DMC
    // starts. The GBA's output is the same with it and without it.
    static const std::vector<RequestVariable> zelda = {
        {.address = 0x0600, .values = {0x06}},
        {.address = 0x0601, .bits = 0x7F, .values = {0x12}, .song_bits = 0, .song_values = false},
        {.address = 0x0602},
        {.address = 0x0603, .song_bits = 0},
        {.address = 0x0604, .song_bits = 0},
    };

    static const std::vector<Game> games = {
        // The Legend of Zelda (USA). The reset code ends with the stores that turn the NMI on. The handler of the NMI
        // calls the driver after the game's logic, at $E55C.
        {.code = "FZLE",
         .version = 0,
         .prg_sha1 = "30da1a5397e8c3adca4b33086cbef3ae7b374dfe",
         .prg = agb::kEwramBase,
         .prg_size = 0x20000,
         .ram = 0x03007200,
         .content = {{kHeaderSize, 0x19C9C}},
         .frames_before_first_tick = 31,
         .reset_end = 0xE452,
         .nmi_handler = 0xE484,
         .switch_bank = 0xFFAC,
         .driver_bank = 0,
         .driver = 0x9825,
         .requests = zelda},

        // The Legend of Zelda (Japan), the cartridge version. The reset code goes on to the game's loop. The loop calls
        // the driver at $E470.
        {.code = "FZLJ",
         .version = 0,
         .prg_sha1 = "61201c4d0f13f9429ac21c5fdfc82178fb6a03d8",
         .prg = agb::kEwramBase,
         .prg_size = 0x20000,
         .ram = 0x03007400,
         .power_on_ram = 0x00,
         .content = {{kHeaderSize, 0x1884C}},
         .frames_before_first_tick = 45,
         .reset_end = 0xE45A,
         .nmi_handler = 0xE4F6,
         .switch_bank = 0xFFCC,
         .driver_bank = 0,
         .driver = 0x9825,
         .requests = zelda},

        ZeldaII(),
        DiskZeldaII(),
    };

    return games;
}

const Game* FindGame(const Rom& rom, std::span<const Game> games)
{
    const std::string code = rom.GameCode();
    const auto game = std::find_if(games.begin(), games.end(),
                                   [&](const Game& g) { return g.code == code && g.version == rom.Version(); });

    return game == games.end() ? nullptr : &*game;
}

std::vector<uint8_t> ProgramOf(const Game& game, std::span<const uint8_t> ewram)
{
    const size_t start = game.prg - agb::kEwramBase;
    if (start + game.prg_size > ewram.size())
    {
        throw std::runtime_error("the NES program of " + game.code + " isn't in the work memory");
    }

    const std::span<const uint8_t> prg = ewram.subspan(start, game.prg_size);
    const std::string sha1 = xsflib::Sha1::Hex(xsflib::Sha1::Of(prg));
    if (sha1 != game.prg_sha1)
    {
        throw std::runtime_error("the NES program of " + game.code + " is another one (SHA-1 " + sha1 + ")");
    }

    return std::vector<uint8_t>(prg.begin(), prg.end());
}

std::span<const uint8_t> ClipsOf(const Game& game, const Rom& rom)
{
    const ContentSpan clips = game.disk ? game.disk->clips : ContentSpan{};
    const std::span<const uint8_t> image(rom.Ptr(agb::kRomBase), rom.Size());
    if (clips.start > clips.end || clips.end > image.size())
    {
        throw std::runtime_error("the bank of clips of " + game.code + " isn't in the cartridge");
    }

    return image.subspan(clips.start, clips.end - clips.start);
}

uint32_t FramesBeforeFirstTick(const Game& game, const Request& request)
{
    return game.disk ? game.disk->states.at(request.state).frames_before_first_tick : game.frames_before_first_tick;
}

std::vector<Request> RequestsOf(std::span<const RequestVariable> variables)
{
    std::vector<Request> requests;
    for (const RequestVariable& variable : variables)
    {
        for (int bit = 0; bit < 8; bit++)
        {
            const auto value = static_cast<uint8_t>(1 << bit);
            if (variable.bits & value)
            {
                requests.push_back(
                    {variable.address, value, (variable.song_bits & value) != 0, variable.state, variable.driver});
            }
        }

        for (const uint8_t value : variable.values)
        {
            requests.push_back({variable.address, value, variable.song_values, variable.state, variable.driver});
        }
    }

    return requests;
}

ProgramRun::ProgramRun(std::span<const uint8_t> prg, uint8_t power_on_ram)
    : machine_(std::make_unique<internal::Cartridge>(prg, power_on_ram))
{
}

ProgramRun::ProgramRun(const Game& game, std::span<const uint8_t> prg, std::span<const uint8_t> clips)
{
    if (game.disk)
    {
        machine_ = std::make_unique<internal::DiskMachine>(*game.disk, prg, clips, game.power_on_ram);
    }
    else
    {
        machine_ = std::make_unique<internal::Cartridge>(prg, game.power_on_ram);
    }
}

ProgramRun::~ProgramRun() = default;

void ProgramRun::Start()
{
    machine_->Start();
}

void ProgramRun::Tick()
{
    machine_->Tick();
}

uint32_t ProgramRun::Ticks() const
{
    return machine_->Record().ticks;
}

std::span<const uint8_t, kNesRamSize> ProgramRun::Ram() const
{
    return machine_->Record().ram;
}

std::vector<uint8_t> ProgramRun::State() const
{
    return machine_->State();
}

bool ProgramRun::Sounds() const
{
    return machine_->Sounds();
}

const std::vector<ApuWrite>& ProgramRun::Writes() const
{
    return machine_->Record().writes;
}

SongTicks InspectSong(const Game& game, std::span<const uint8_t> prg, const Request& request,
                      std::span<const uint8_t> clips, uint32_t max_ticks)
{
    std::vector<uint8_t> patched(prg.begin(), prg.end());
    ApplyPlayerPatch(game, request, patched);
    ProgramRun run(game, patched, clips);
    run.Start();

    // The RAM after the first tick, and the ticks up to the end of the last that sounds.
    SongTicks song;
    uint32_t sounded = 0;
    const auto tick = [&]
    {
        run.Tick();
        if (run.Sounds())
        {
            sounded = run.Ticks();
        }

        if (run.Ticks() == 1)
        {
            song.first_ram.assign(run.Ram().begin(), run.Ram().end());
        }
    };

    // The count of ticks after which each state came first. The SHA-1 of a state stands for it.
    std::map<xsflib::Sha1::Digest, uint32_t> seen;
    while (run.Ticks() < max_ticks && !song.loop_ticks)
    {
        tick();
        const auto [first, added] = seen.emplace(xsflib::Sha1::Of(run.State()), run.Ticks());
        if (!added)
        {
            song.loop_start = first->second;
            song.loop_ticks = run.Ticks() - first->second;
        }
    }

    if (song.loop_ticks)
    {
        const uint32_t settled = run.Ticks() + kSettleTicks;
        while (run.Ticks() < settled + *song.loop_ticks)
        {
            tick();
        }

        if (sounded <= settled)
        {
            song.end = sounded;
            song.loop_start.reset();
            song.loop_ticks.reset();
        }
    }

    song.silent = sounded == 0;

    return song;
}

} // namespace agblib::classic_nes
