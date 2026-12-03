// SPDX-License-Identifier: MIT

// A synthetic game of the Famicom Disk System in the Classic NES Series, for tests: a copy of a disk with two sides, a
// stand-in for the BIOS, a bank of clips for the sound channel, and the facts of the game. DiskCart() makes a cartridge
// with DiskProgram() as its NES program.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "xsflib/bytes.h"
#include "xsflib/sha1.h"

#include "agblib/agb/system.h"
#include "agblib/classic_nes/disk.h"
#include "agblib/classic_nes/program.h"
#include "agblib/testing/classic_nes_cart.h"

namespace agblib::testing::classic_nes_disk
{

using agblib::classic_nes::Game;

// The NES program: the copy of the disk at its start, and the BIOS at kBios, whose offset is the same as its address on
// the NES.
constexpr uint32_t kProgramSize = classic_nes_cart::kProgramSize;
constexpr uint32_t kBios = 0xE000;
constexpr uint8_t kBootLimit = 0x0F;

// The program's file, which the emulator loads at the start: the size of a side's header and a file's header, where the
// data goes, and its places. The reset code has room for a player at kReset. The handler of the NMI at kHandler calls
// the game at kCall.
constexpr uint32_t kSideHeaderSize = 12;
constexpr uint32_t kFileHeaderSize = 9;
constexpr uint32_t kCodeFile = kSideHeaderSize + kFileHeaderSize;
constexpr uint16_t kCode = 0x6000;
constexpr uint16_t kReset = 0x6000;
constexpr uint16_t kHandler = 0x6040;
constexpr uint16_t kCall = 0x6041;
constexpr uint16_t kGameLogic = 0x6048;
constexpr uint16_t kDiskId = 0x6050;
constexpr uint16_t kDriver = 0x6080;
constexpr uint16_t kOtherDriver = 0x6120;
constexpr uint16_t kCodeEnd = 0x6140;

// The lists of files: of the first side's music, of the second side's, and one without an ID.
constexpr uint16_t kFirstList = 0x6060;
constexpr uint16_t kSecondList = 0x6062;
constexpr uint16_t kEmptyList = 0x6065;

// The files of the music go to kMusicData. The first byte is the count at which the looping song goes back. The second
// side has a second file, whose byte goes behind that of the first.
constexpr uint8_t kMusicFile = 0x20;
constexpr uint8_t kMoreFile = 0x21;
constexpr uint16_t kMusicData = 0x7000;
constexpr uint8_t kFirstCount = 11;
constexpr uint8_t kSecondCount = 21;
constexpr uint8_t kMore = 0x5A;

// The variable of the requests, and the songs of kDriver by its bits.
constexpr uint16_t kMusic = 0x00E0;
constexpr uint8_t kLoopingSong = 0x01; // pulse 1: 5 ticks, then a loop up to the count
constexpr uint8_t kClipSong = 0x02;    // a clip that starts again at each tick, stopped after 20 ticks
constexpr uint8_t kSteadyClip = 0x04;  // a clip that starts again at each tick, without a stop
constexpr uint8_t kOneClip = 0x08;     // one clip, of kOneClipTicks ticks
constexpr uint32_t kOneClipTicks = 3;

// The bank of clips in the cartridge.
constexpr uint32_t kClips = 0x08014000;

// Any request of kOtherDriver: a note of pulse 1 whose length counter lasts 5 ticks.
constexpr uint8_t kNoteSong = 0x01;

// A file of a disk, with its data.
struct File
{
    uint8_t id = 0;
    uint16_t address = 0;
    uint8_t type = agblib::classic_nes::kProgramFile;
    std::vector<uint8_t> data;
};

// Appends the side `side` with `files` to the copy of a disk `disk`.
inline void AppendSide(std::vector<uint8_t>& disk, uint8_t side, const std::vector<File>& files)
{
    // The ID, the code of the count's block and the count.
    disk.insert(disk.end(), {0x01, 'T', 'D', 'S', 'K', 0x00, side, 0x00, 0x00, 0x00, 0x02});
    disk.push_back(static_cast<uint8_t>(files.size()));
    for (size_t i = 0; i < files.size(); i++)
    {
        // The code of the header's block, the number, the ID, the address, the size, the type and the code of the
        // data's block.
        const File& file = files[i];
        disk.insert(disk.end(), {0x03, static_cast<uint8_t>(i), file.id});
        xsflib::AppendLe16(disk, file.address);
        xsflib::AppendLe16(disk, static_cast<uint16_t>(file.data.size()));
        disk.insert(disk.end(), {file.type, 0x04});
        disk.insert(disk.end(), file.data.begin(), file.data.end());
    }
}

// Writes `bytes` at the NES address `address` of `memory`, whose first byte is at `base`.
inline void PutAt(std::vector<uint8_t>& memory, uint32_t base, uint32_t address, std::initializer_list<uint8_t> bytes)
{
    std::copy(bytes.begin(), bytes.end(), memory.begin() + static_cast<std::ptrdiff_t>(address - base));
}

// The data of the program's file.
inline std::vector<uint8_t> Code()
{
    std::vector<uint8_t> code(kCodeEnd - kCode);
    const auto put = [&](uint16_t address, std::initializer_list<uint8_t> bytes)
    {
        PutAt(code, kCode, address, bytes);
    };

    // The game's reset code: a JMP to itself.
    put(kReset, {0x4C, 0x00, 0x60});

    // The handler of the NMI: PHA, JSR kGameLogic, PLA, RTI. The game's logic: INC $20, JMP kDriver.
    put(kHandler, {0x48, 0x20, 0x48, 0x60, 0x68, 0x40});
    put(kGameLogic, {0xE6, 0x20, 0x4C, 0x80, 0x60});

    put(kDiskId, {0x01, 'T', 'D', 'S', 'K', 0x00, 0x00, 0x00, 0x00, 0x00});
    put(kFirstList, {kMusicFile, 0xFF});
    put(kSecondList, {kMusicFile, kMoreFile, 0xFF});
    put(kEmptyList, {0xFF});

    // The driver. A request in kMusic starts a song: $10 is the request and $11 is 0. The request is 0 then.
    put(kDriver, {0xA5, 0xE0, 0xF0, 0x08, 0x85, 0x10, 0xA9, 0x00, 0x85, 0xE0, 0x85, 0x11});

    // LDA $10, then LSR A and BCS to each song's code. RTS.
    put(kDriver + 0x0C, {0xA5, 0x10, 0x4A, 0xB0, 0x1F, 0x4A, 0xB0, 0x3C, 0x4A, 0xB0, 0x59, 0x4A, 0xB0, 0x66, 0x60});

    // A note of pulse 1 at $609B: A to $4000, 8 to $4001, $FD to $4002 and X to $4003.
    put(kDriver + 0x1B,
        {0x8D, 0x00, 0x40, 0xA9, 0x08, 0x8D, 0x01, 0x40, 0xA9, 0xFD, 0x8D, 0x02, 0x40, 0x8E, 0x03, 0x40, 0x60});

    // The looping song at $60B0. INC $11. At the count of the music's file, $11 goes back to 5. A note with the length
    // counter halted.
    put(kDriver + 0x30, {0xE6, 0x11, 0xA5, 0x11, 0xCD, 0x00, 0x70, 0xD0, 0x04, 0xA9,
                         0x05, 0x85, 0x11, 0xA9, 0xBF, 0xA2, 0x08, 0x4C, 0x9B, 0x60});

    // The clip at $60D0. With $11 at 20, the stop: $80 to $4080. Otherwise INC $11, $10 to $4082, 1 to $4083 and $20 to
    // $4080.
    put(kDriver + 0x50, {0xA5, 0x11, 0xC9, 0x14, 0xF0, 0x12, 0xE6, 0x11, 0xA9, 0x10, 0x8D, 0x82, 0x40, 0xA9, 0x01,
                         0x8D, 0x83, 0x40, 0xA9, 0x20, 0x8D, 0x80, 0x40, 0x60, 0xA9, 0x80, 0x8D, 0x80, 0x40, 0x60});

    // The clip without a stop at $60F0: 1 to $4083 and $20 to $4080.
    put(kDriver + 0x70, {0xA9, 0x01, 0x8D, 0x83, 0x40, 0xA9, 0x20, 0x8D, 0x80, 0x40, 0x60});

    // The single clip at $6100. While $11 is 0: INC $11, $10 to $4082, 1 to $4083 and $20 to $4080.
    put(kDriver + 0x80, {0xA5, 0x11, 0xD0, 0x11, 0xE6, 0x11, 0xA9, 0x10, 0x8D, 0x82, 0x40,
                         0xA9, 0x01, 0x8D, 0x83, 0x40, 0xA9, 0x20, 0x8D, 0x80, 0x40, 0x60});

    // The other driver: LDA kMusic, BEQ to an RTS, the request is 0, and a note with the length 10 half frames.
    put(kOtherDriver, {0xA5, 0xE0, 0xF0, 0x0B, 0xA9, 0x00, 0x85, 0xE0, 0xA9, 0x1F, 0xA2, 0x00, 0x4C, 0x9B, 0x60, 0x60});

    return code;
}

// The files that the emulator loads at the start: the program, the vectors of the NMI (kHandler, then two that the
// player doesn't use), the reset and the IRQ, and the graphics.
inline std::vector<File> StartFiles()
{
    constexpr uint8_t kCharacterFile = 1;

    return {{.id = 0x05, .address = kCode, .data = Code()},
            {.id = 0x06, .address = 0xDFF6, .data = {0x40, 0x60, 0x00, 0x60, 0x00, 0x60, 0x00, 0x60, 0x00, 0x60}},
            {.id = kBootLimit, .address = 0x0000, .type = kCharacterFile, .data = std::vector<uint8_t>(0x10, 0xEE)}};
}

// The stand-in for the BIOS. It has the emulator's opcodes $42 and what the player uses.
inline std::vector<uint8_t> Bios()
{
    std::vector<uint8_t> bios(0x2000);
    const auto put = [&](uint16_t address, std::initializer_list<uint8_t> bytes)
    {
        PutAt(bios, kBios, address, bytes);
    };

    // The handler of the NMI: BIT $0100, BVC to the second JMP, JMP ($DFF6), JMP ($DFF8).
    put(0xE18B, {0x2C, 0x00, 0x01, 0x50, 0x03, 0x6C, 0xF6, 0xDF, 0x6C, 0xF8, 0xDF});

    // A delay: INC $21, RTS. LoadFiles from its delay on: JSR the delay, the opcode, PLA, STA $0101, RTS.
    put(0xE1F0, {0xE6, 0x21, 0x60});
    put(0xE207, {0x20, 0xF0, 0xE1, 0x42, 0x68, 0x8D, 0x01, 0x01, 0x60});

    // The parameters. TSX, then the address of the call that they follow, from the stack to $05. The first parameter's
    // low byte goes to $00, and its high byte to A. NOPs, then the opcode in place of STA $01. The second parameter
    // goes to $02. The return address moves 4 bytes. RTS.
    put(0xE3E7, {0xBA, 0xBD, 0x03, 0x01, 0x85, 0x05, 0xBD, 0x04, 0x01, 0x85, 0x06, 0xA0, 0x01, 0xB1, 0x05, 0x85, 0x00,
                 0xC8, 0xB1, 0x05, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0x42, 0x01});
    put(0xE408, {0xC8, 0xB1, 0x05, 0x85, 0x02, 0xC8, 0xB1, 0x05, 0x85, 0x03, 0x18, 0xA5, 0x05,
                 0x69, 0x04, 0x9D, 0x03, 0x01, 0xA5, 0x06, 0x69, 0x00, 0x9D, 0x04, 0x01, 0x60});

    // The highest ID of the files that a disk starts with. The start of the game: LDA #$35, NOP, the opcode, JMP
    // ($DFFC). The vectors.
    put(0xE474, {kBootLimit});
    put(0xEE9B, {0xA9, 0x35, 0xEA, 0x42, 0x6C, 0xFC, 0xDF});
    put(0xFFFA, {0x8B, 0xE1, 0x9B, 0xEE, 0x8B, 0xE1});

    return bios;
}

// The copy of the disk.
inline std::vector<uint8_t> Disk()
{
    std::vector<File> first = StartFiles();
    first.push_back({.id = kMusicFile, .address = kMusicData, .data = {kFirstCount}});
    std::vector<uint8_t> disk;
    AppendSide(disk, 0, first);
    AppendSide(disk, 1,
               {{.id = kMusicFile, .address = kMusicData, .data = {kSecondCount}},
                {.id = kMoreFile, .address = kMusicData + 1, .data = {kMore}}});

    return disk;
}

// The NES program with the copy `disk` of a disk and the BIOS `bios`.
inline std::vector<uint8_t> DiskProgram(const std::vector<uint8_t>& disk = Disk(),
                                        const std::vector<uint8_t>& bios = Bios())
{
    std::vector<uint8_t> program(kProgramSize);
    std::copy(disk.begin(), disk.end(), program.begin());
    std::copy(bios.begin(), bios.end(), program.begin() + kBios);

    return program;
}

// The bank of clips. It has two rows of offsets of lists, and no data of the clips. The wavetable's last byte selects
// the row. The first row has a list for 1 in the frequency's high byte, and the second row one for 10. An entry has the
// clip's offset from the entry, then the frequency's low byte, the flags and the size in units of 16 bytes, and with
// some flags the volumes.
inline std::vector<uint8_t> Clips()
{
    constexpr uint32_t kRowWords = 16;
    constexpr uint32_t kLast = 0x01 << 16;
    constexpr uint32_t kCounter = 0x02 << 16;
    constexpr uint32_t kLastVolume = 0x40 << 16;
    constexpr uint32_t kVolume = 0x80 << 16;
    std::vector<uint32_t> words(2 * kRowWords);
    const auto start_list = [&](size_t list)
    {
        words[list] = static_cast<uint32_t>(words.size() * sizeof(uint32_t));
    };
    const auto add_entry = [&](std::initializer_list<uint32_t> entry)
    {
        words.insert(words.end(), entry);
    };

    // 544 samples (0.99 ticks), 4,384 samples (7.99 ticks) and 1,376 samples (2.51 ticks).
    start_list(1);
    add_entry({0, 0x00u << 24 | 0x22});
    add_entry({0, 0x10u << 24 | kVolume | 0x112, 0x21});
    add_entry({0, 0x10u << 24 | kVolume | kLast | 0x56, 0x20});

    // 560 samples (1.02 ticks) after the volume $30, and 1,104 samples (2.01 ticks) in two entries for the counter.
    start_list(kRowWords + 10);
    add_entry({0, 0x05u << 24 | kVolume | kLastVolume | kCounter | 0x23, 0x53020});
    add_entry({0, 0x05u << 24 | kVolume | kCounter | 0x45, 0x30020});
    add_entry({0, 0x05u << 24 | kVolume | kCounter | kLast | 0x45, 0x40020});

    std::vector<uint8_t> clips;
    for (const uint32_t word : words)
    {
        xsflib::AppendLe32(clips, word);
    }

    return clips;
}

// The second generation's cartridge with `program` as its NES program, and with the bank of clips.
inline classic_nes_cart::CartImage DiskCart(const std::vector<uint8_t>& program)
{
    classic_nes_cart::CartImage image = classic_nes_cart::Cart(program);
    image.PutBytes(kClips, Clips());

    return image;
}

// The facts of the game whose NES program is `program`, with a copy of a disk of `disk_size` bytes. Its hash is the
// hash of `program`.
inline Game DiskGameOf(const std::vector<uint8_t>& program, size_t disk_size = Disk().size())
{
    const uint32_t clips = kClips - agb::kRomBase;
    Game game = classic_nes_cart::GameOf(program);
    game.reset_end = kReset;
    game.nmi_handler = kHandler;
    game.switch_bank = 0;
    game.driver_bank = 0;
    game.driver = kDriver;
    game.disk = {.disk_size = static_cast<uint32_t>(disk_size),
                 .bios = kBios,
                 .program_file = kCodeFile,
                 .program_address = kCode,
                 .disk_id = kDiskId,
                 .driver_call = kCall,
                 .states = {{kFirstList, 0, 2}, {kSecondList, 1, 3}, {kEmptyList, 0, 4}},
                 .clips = {clips, clips + static_cast<uint32_t>(Clips().size())}};
    game.content.push_back(game.disk->clips);
    game.requests = {{.address = kMusic, .bits = kLoopingSong | kClipSong | kSteadyClip | kOneClip},
                     {.address = kMusic, .bits = kLoopingSong, .state = 1},
                     {.address = kMusic, .bits = kNoteSong, .song_bits = 0, .state = 2, .driver = kOtherDriver}};

    return game;
}

} // namespace agblib::testing::classic_nes_disk
