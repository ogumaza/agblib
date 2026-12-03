// SPDX-License-Identifier: MIT

// Synthetic cartridges with the start of a game of the Classic NES Series, for tests: the entry code and its tables, a
// loader that the BIOS unpacks, the emulator's first code in VRAM, and a NES program with a sound driver. There's one
// for each generation of the emulator. The loaders copy plain data with DMA 3 where the games' loaders unpack them. The
// emulator itself is missing: nothing runs after the loader's last exit.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "ntdlib/testing/lz_literals.h"
#include "xsflib/bytes.h"
#include "xsflib/sha1.h"

#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/classic_nes/program.h"
#include "agblib/testing/agb_cart.h"

namespace agblib::testing::classic_nes_cart
{

using agblib::agb::kRomBase;
using agblib::classic_nes::Game;
using agblib::testing::agb_files::CartImage;

constexpr std::string_view kGameCode = "TNES";

// The layout of the second generation's cartridge: the entry code and its table, the loader's packed data, the lists of
// what the loader copies, the code for VRAM and the NES program.
constexpr uint32_t kEntry = 0x080000C0;
constexpr uint32_t kTable = 0x08000100;
constexpr uint32_t kLoaderSource = 0x08000200;
constexpr uint32_t kLists = 0x08000300;
constexpr uint32_t kVramCode = 0x08000400;
constexpr uint32_t kProgram = 0x08001000;
constexpr size_t kCartSize = 0x20000;

// The first generation's cartridge has its entry code, its first table, the code for VRAM and the NES program at the
// same addresses. The loader's packed data follows the second table. The lists are kFirstListsUnits units of 16 bytes
// after it.
constexpr uint32_t kSecondTable = 0x08000110;
constexpr uint32_t kFirstLoaderSource = kSecondTable + 8;
constexpr uint32_t kFirstListsUnits = 0x1F;
constexpr uint32_t kFirstLists = kFirstLoaderSource + 0x10 * kFirstListsUnits;

// Where the loader unpacks, its size, its exit, and the word that a hook's address goes to.
constexpr uint32_t kLoader = 0x03007400;
constexpr uint32_t kLoaderSize = 0x64;
constexpr uint32_t kExit = kLoader + 0xC;
constexpr uint32_t kAddressWord = kExit + 0x54;

// The same of the first generation's loader. It unpacks to the same address.
constexpr uint32_t kFirstLoaderSize = 0x40;
constexpr uint32_t kFirstExit = kLoader + 0x3C;
constexpr uint32_t kFirstAddressWord = kLoader + 0x20;

// The stacks that the entry code sets.
constexpr uint32_t kIrqStack = 0x03007FA0;
constexpr uint32_t kSupervisorStack = 0x03007FE0;
constexpr uint32_t kSystemStack = 0x03007F00;

// Where the loader's exits go: the emulator's first code in VRAM, and its next. The first generation's loader leaves to
// the first.
constexpr uint32_t kFirstTarget = 0x06000080;
constexpr uint32_t kLastTarget = 0x060000A0;

// Where the missing emulator would keep the NES's RAM.
constexpr uint32_t kRam = 0x03007200;

// The NES program: 4 banks of 16 KiB, of which the last one is at $C000. Its reset code ends at kResetEnd, and the
// handler of its NMI is at kNmiHandler. The driver is in the bank kDriverBank at $8000.
constexpr uint32_t kProgramSize = 0x10000;
constexpr uint32_t kProgramBankSize = 0x4000;
constexpr uint16_t kResetEnd = 0xC040;
constexpr uint16_t kNmiHandler = 0xC060;
constexpr uint16_t kSwitchBank = 0xC080;
constexpr uint8_t kDriverBank = 1;
constexpr uint16_t kDriver = 0x8000;

// The variables that take the requests of the music and of the effects.
constexpr uint16_t kMusic = 0x0600;
constexpr uint16_t kEffects = 0x0601;

// The songs, by the bit of kMusic. Each plays on pulse 1.
constexpr uint8_t kLoopingSong = 0x01;  // loops: 5 ticks, then a loop of 6
constexpr uint8_t kEndingSong = 0x02;   // a note whose length counter lasts 5 ticks
constexpr uint8_t kSilentSong = 0x04;   // plays nothing
constexpr uint8_t kCountingSong = 0x08; // counts its ticks in 2 bytes of the RAM, and plays on
constexpr uint8_t kLongNoteSong = 0x10; // a note whose length counter lasts 127 ticks
constexpr uint8_t kSteadySong = 0x20;   // a note without an end
constexpr uint8_t kBadSong = 0x40;      // reaches an undocumented opcode
constexpr uint8_t kStuckSong = 0x80;    // never returns

// The one effect: a note of the noise whose length counter lasts 5 ticks.
constexpr uint8_t kNoteEffect = 0x01;

// Writes `bytes` at the NES address `address` of the bank `bank` in the NES program `program`.
inline void PutCode(std::vector<uint8_t>& program, uint32_t bank, uint16_t address,
                    std::initializer_list<uint8_t> bytes)
{
    std::copy(bytes.begin(), bytes.end(),
              program.begin() + static_cast<std::ptrdiff_t>(bank * kProgramBankSize + address % kProgramBankSize));
}

// The NES program.
inline std::vector<uint8_t> Program()
{
    constexpr uint32_t kLast = kProgramSize / kProgramBankSize - 1;
    constexpr uint16_t kReset = 0xC000;
    constexpr uint16_t kEffectCode = 0x8060;
    constexpr uint16_t kNoteCode = 0x8070;
    constexpr uint16_t kSongCode = 0x8100;
    constexpr uint16_t kSongSize = 0x20;
    std::vector<uint8_t> program(kProgramSize);

    // The reset code: SEI, CLD, LDX #$FF, TXS, a wait for the vertical blank with LDA $2002 and BPL, the pages 0 and 6
    // cleared, LDA #$0F, STA $4015, JMP kResetEnd.
    PutCode(program, kLast, kReset, {0x78, 0xD8, 0xA2, 0xFF, 0x9A, 0xAD, 0x02, 0x20, 0x10, 0xFB});
    PutCode(program, kLast, kReset + 0x0A, {0xA9, 0x00, 0xAA, 0x95, 0x00, 0x9D, 0x00, 0x06, 0xE8, 0xD0, 0xF8});
    PutCode(program, kLast, kReset + 0x15, {0xA9, 0x0F, 0x8D, 0x15, 0x40, 0x4C, 0x40, 0xC0});

    // LDA #$80, STA $2000, a JMP to itself.
    PutCode(program, kLast, kResetEnd, {0xA9, 0x80, 0x8D, 0x00, 0x20, 0x4C, 0x45, 0xC0});

    // The handler: INC $20 in place of the game's logic, LDA #1, JSR kSwitchBank, JSR kDriver, RTI.
    PutCode(program, kLast, kNmiHandler, {0xE6, 0x20, 0xA9, kDriverBank, 0x20, 0x80, 0xC0, 0x20, 0x00, 0x80, 0x40});

    // Five STA $E000 with LSR A between them, RTS.
    PutCode(program, kLast, kSwitchBank, {0x8D, 0x00, 0xE0, 0x4A, 0x8D, 0x00, 0xE0, 0x4A, 0x8D, 0x00,
                                          0xE0, 0x4A, 0x8D, 0x00, 0xE0, 0x4A, 0x8D, 0x00, 0xE0, 0x60});

    // The vectors of the NMI, the reset and the IRQ.
    PutCode(program, kLast, 0xFFFA, {0x60, 0xC0, 0x00, 0xC0, 0x60, 0xC0});

    // The driver. A request in kMusic starts a song: $10 is the request and $11 is 0. A request in kEffects runs the
    // effect's code. A request is 0 once it's taken.
    PutCode(program, kDriverBank, kDriver,
            {0xAD, 0x00, 0x06, 0xF0, 0x0B, 0x85, 0x10, 0xA9, 0x00, 0x8D, 0x00, 0x06, 0x85, 0x11, 0xEA, 0xEA});
    PutCode(program, kDriverBank, kDriver + 0x10,
            {0xAD, 0x01, 0x06, 0xF0, 0x08, 0xA9, 0x00, 0x8D, 0x01, 0x06, 0x20, 0x60, 0x80});

    // LDA $10, then for each bit LSR A, BCC past a JMP to the song's code. RTS.
    PutCode(program, kDriverBank, kDriver + 0x1D, {0xA5, 0x10});
    for (uint16_t song = 0; song < 8; song++)
    {
        const auto code = static_cast<uint16_t>(kSongCode + kSongSize * song);
        PutCode(program, kDriverBank, static_cast<uint16_t>(kDriver + 0x1F + 6 * song),
                {0x4A, 0x90, 0x03, 0x4C, static_cast<uint8_t>(code), static_cast<uint8_t>(code >> 8)});
    }

    PutCode(program, kDriverBank, kDriver + 0x4F, {0x60});

    // The effect: $1F to $400C, 5 to $400E and 0 to $400F.
    PutCode(program, kDriverBank, kEffectCode,
            {0xA9, 0x1F, 0x8D, 0x0C, 0x40, 0xA9, 0x05, 0x8D, 0x0E, 0x40, 0xA9, 0x00, 0x8D, 0x0F, 0x40, 0x60});

    // A note of pulse 1: A to $4000, 8 to $4001, $FD to $4002 and X to $4003.
    PutCode(program, kDriverBank, kNoteCode,
            {0x8D, 0x00, 0x40, 0xA9, 0x08, 0x8D, 0x01, 0x40, 0xA9, 0xFD, 0x8D, 0x02, 0x40, 0x8E, 0x03, 0x40, 0x60});

    // The songs.
    const auto put_song = [&](uint8_t song, std::initializer_list<uint8_t> bytes)
    {
        int bit = 0;
        while (song >> bit != 1)
        {
            bit++;
        }

        PutCode(program, kDriverBank, static_cast<uint16_t>(kSongCode + kSongSize * bit), bytes);
    };

    // INC $11. At 11, $11 goes back to 5. A note with the length counter halted.
    put_song(kLoopingSong, {0xE6, 0x11, 0xA5, 0x11, 0xC9, 0x0B, 0xD0, 0x04, 0xA9, 0x05, 0x85, 0x11, 0xA9, 0xBF, 0xA2,
                            0x08, 0x4C, 0x70, 0x80});

    // While $11 is 0: INC $11 and a note. The lengths are the table's entries 0 and 1.
    put_song(kEndingSong, {0xA5, 0x11, 0xD0, 0x09, 0xE6, 0x11, 0xA9, 0x1F, 0xA2, 0x00, 0x4C, 0x70, 0x80, 0x60});
    put_song(kLongNoteSong, {0xA5, 0x11, 0xD0, 0x09, 0xE6, 0x11, 0xA9, 0x1F, 0xA2, 0x08, 0x4C, 0x70, 0x80, 0x60});
    put_song(kSteadySong, {0xA5, 0x11, 0xD0, 0x09, 0xE6, 0x11, 0xA9, 0xBF, 0xA2, 0x08, 0x4C, 0x70, 0x80, 0x60});

    put_song(kSilentSong, {0x60});

    // INC $12, and INC $13 at each 256th tick. A note with the length counter halted.
    put_song(kCountingSong, {0xE6, 0x12, 0xD0, 0x02, 0xE6, 0x13, 0xA9, 0xBF, 0xA2, 0x08, 0x4C, 0x70, 0x80});

    // An undocumented opcode. NOP and a JMP back to it.
    put_song(kBadSong, {0x02});
    put_song(kStuckSong, {0xEA, 0x4C, 0xE0, 0x81});

    return program;
}

// The facts of the game whose NES program is `program`. Its hash is the hash of `program`.
inline Game GameOf(const std::vector<uint8_t>& program)
{
    return {.code = std::string(kGameCode),
            .version = 0,
            .prg_sha1 = xsflib::Sha1::Hex(xsflib::Sha1::Of(program)),
            .prg = agb::kEwramBase,
            .prg_size = kProgramSize,
            .ram = kRam,
            .content = {{kEntry - kRomBase, kProgram + kProgramSize - kRomBase}},
            .frames_before_first_tick = 2,
            .reset_end = kResetEnd,
            .nmi_handler = kNmiHandler,
            .switch_bank = kSwitchBank,
            .driver_bank = kDriverBank,
            .driver = kDriver,
            .requests = {{.address = kMusic}, {.address = kEffects, .bits = kNoteEffect, .song_bits = 0}}};
}

// The words of the second generation's loader. Each of its runs copies one block with DMA 3 and leaves with r9, r10 and
// the PC from the words that the list names.
inline std::vector<uint32_t> LoaderWords()
{
    std::vector<uint32_t> words = {
        0xE8B60E00, // ldm r6!, {r9, r10, r11}
        0xE8840E00, // stm r4, {r9, r10, r11}
        0xE4965004, // ldr r5, [r6], #4
        0xE8B58600, // ldm r5!, {r9, r10, pc}
    };
    words.resize(kLoaderSize / 4);

    return words;
}

// The words of the first generation's loader. Each of its two steps copies one block with DMA 3. Both end through the
// exit: the first goes on with the second step, and the second leaves to kFirstTarget.
inline std::vector<uint32_t> FirstLoaderWords()
{
    return {
        0xE20560FF,     // and r6, r5, #0xFF
        0xE0806206,     // add r6, r0, r6, lsl #4
        0xE8B60E00,     // ldm r6!, {r9, r10, r11}
        0xE8840E00,     // stm r4, {r9, r10, r11}
        0xE28F500C,     // add r5, pc, #0xC: the first step's words
        0xEA000008,     // b to the exit
        0,              // what the exit loads at the end: r9
        0,              // r10
        kFirstTarget,   // the PC
        0,              // what the exit loads after the first step: r9
        0,              // r10
        kLoader + 0x30, // the PC: the next instruction here
        0xE8B60E00,     // ldm r6!, {r9, r10, r11}
        0xE8840E00,     // stm r4, {r9, r10, r11}
        0xE24F5028,     // sub r5, pc, #0x28: the end's words
        0xE8B58600,     // ldm r5!, {r9, r10, pc}
    };
}

// Writes `words` at `address` in `image`.
inline void PutWords(CartImage& image, uint32_t address, const std::vector<uint32_t>& words)
{
    for (size_t i = 0; i < words.size(); i++)
    {
        image.Put32(address + 4 * static_cast<uint32_t>(i), words[i]);
    }
}

// Writes the loader `words`, packed, at `address` in `image`.
inline void PutLoader(CartImage& image, uint32_t address, const std::vector<uint32_t>& words)
{
    std::vector<uint8_t> bytes(4 * words.size());
    for (size_t i = 0; i < words.size(); i++)
    {
        xsflib::StoreLe32(&bytes[4 * i], words[i]);
    }

    image.PutBytes(address, ntdlib::testing::Lz77Literals(bytes));
}

// The words of a DMA 3 that copies `words` words from `source` to `destination` at once.
inline std::vector<uint32_t> CopyWords(uint32_t source, uint32_t destination, uint32_t words)
{
    constexpr uint32_t kDma32Now = 0x84000000;

    return {source, destination, kDma32Now | words};
}

// Writes the list of one run of the second generation's loader at `list` and the words of its exit 0x10 after it:
// `words` words from `source` go to `destination`, and the exit goes to `target`.
inline void PutList(CartImage& image, uint32_t list, uint32_t source, uint32_t destination, uint32_t words,
                    uint32_t target)
{
    PutWords(image, list, CopyWords(source, destination, words));
    PutWords(image, list + 0xC, {list + 0x10, 0, 0, target});
}

// A cartridge with the entry code `entry`, the code `vram_code` for VRAM and `program` as its NES program, of
// kProgramSize bytes.
inline CartImage CartOf(const std::vector<uint32_t>& entry, const std::vector<uint32_t>& vram_code,
                        const std::vector<uint8_t>& program)
{
    CartImage image(kCartSize);
    image.SetGameCode(kGameCode);
    image.Put32(kRomBase, 0xEA000000 | (kEntry - kRomBase - 8) / 4);
    PutWords(image, kEntry, entry);
    PutWords(image, kVramCode, vram_code);
    image.PutBytes(kProgram, program);

    return image;
}

// The second generation's cartridge with `program` as its NES program, of kProgramSize bytes.
inline CartImage Cart(const std::vector<uint8_t>& program)
{
    const std::vector<uint32_t> entry = {
        0xE28F5000 | (kTable - kEntry - 8), // add r5, pc, #table
        0xE8B503D3,                         // ldm r5!, {r0, r1, r4, r6, r7, r8, r9}
        0xE129F007,                         // msr cpsr_fc, r7
        0xE281DEBA,                         // add sp, r1, #0xBA0
        0xE129F008,                         // msr cpsr_fc, r8
        0xE281DEBE,                         // add sp, r1, #0xBE0
        0xE129F009,                         // msr cpsr_fc, r9
        0xE281DC0B,                         // add sp, r1, #0xB00
        0xE92D0003,                         // push {r0, r1}
        0xEF110000,                         // svc 0x11
        0xE8BD8001,                         // pop {r0, pc}
    };
    const std::vector<uint32_t> vram_code = {
        0xE59F6000,    // ldr r6, =the second list
        0xE59FF000,    // ldr pc, =kLoader
        kLists + 0x20, // the second list
        kLoader,
    };
    CartImage image = CartOf(entry, vram_code, program);
    PutWords(image, kTable, {kLoaderSource, kLoader, 0x040000D4, kLists, 0x12, 0x13, 0x1F});
    PutLoader(image, kLoaderSource, LoaderWords());
    PutList(image, kLists, kVramCode, kFirstTarget, static_cast<uint32_t>(vram_code.size()), kFirstTarget);
    PutList(image, kLists + 0x20, kProgram, agb::kEwramBase, kProgramSize / 4, kLastTarget);

    return image;
}

// The first generation's cartridge with `program` as its NES program, of kProgramSize bytes.
inline CartImage FirstCart(const std::vector<uint8_t>& program)
{
    constexpr uint32_t kSecondTableCode = kEntry + 0x20;
    const std::vector<uint32_t> entry = {
        0xE28F0000 | (kTable - kEntry - 8),                 // add r0, pc, #table
        0xE890001E,                                         // ldm r0, {r1, r2, r3, r4}
        0xE129F001,                                         // msr cpsr_fc, r1
        0xE1A0D002,                                         // mov sp, r2
        0xE129F003,                                         // msr cpsr_fc, r3
        0xE282D040,                                         // add sp, r2, #0x40
        0xE129F004,                                         // msr cpsr_fc, r4
        0xE242D0A0,                                         // sub sp, r2, #0xA0
        0xE28F0000 | (kSecondTable - kSecondTableCode - 8), // add r0, pc, #second table
        0xE24D1C0B,                                         // sub r1, sp, #0xB00
        0xE8B00030,                                         // ldm r0!, {r4, r5}
        0xE92D0003,                                         // push {r0, r1}
        0xEF110000,                                         // svc 0x11
        0xE8BD8001,                                         // pop {r0, pc}
    };
    const std::vector<uint32_t> vram_code = {0xE1A00000, 0xEAFFFFFE}; // nop, then a branch to itself
    CartImage image = CartOf(entry, vram_code, program);
    PutWords(image, kTable, {0x12, kIrqStack, 0x13, 0x1F});
    PutWords(image, kSecondTable, {0x040000D4, 0x15C60000 | kFirstListsUnits});
    PutLoader(image, kFirstLoaderSource, FirstLoaderWords());
    PutWords(image, kFirstLists, CopyWords(kVramCode, kFirstTarget, static_cast<uint32_t>(vram_code.size())));
    PutWords(image, kFirstLists + 0xC, CopyWords(kProgram, agb::kEwramBase, kProgramSize / 4));

    return image;
}

} // namespace agblib::testing::classic_nes_cart
