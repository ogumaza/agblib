// SPDX-License-Identifier: MIT

// Reading how a game of the Classic NES Series or the Famicom Mini series starts. Such a cartridge contains a NES
// program, packed, and an emulator of the NES that runs it. The games' emulators are builds of one family. What this
// file reads is what a ripper's stub requires to start the emulator in place of the game's entry code.
//
// The cartridge's entry code, in ARM state, loads registers from a table, sets the three stacks, unpacks a loader with
// the BIOS into the work memory and jumps to it. The emulator has two generations of entry code and loader. The first
// generation's loader unpacks the emulator into VRAM and the NES program into the work memory, and leaves once. The
// second generation's loader unpacks the emulator alone. The emulator's first code enters the loader again, and the
// loader unpacks the NES program. It leaves both times through one instruction.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"

namespace agblib::classic_nes
{

using agblib::agb::Rom;

// A register r0 to r15 and its value.
struct RegisterValue
{
    friend bool operator==(const RegisterValue&, const RegisterValue&) = default;

    int reg = 0;
    uint32_t value = 0;
};

// How code in the cartridge, a hook, gets control when the loader leaves. The loader leaves through the instruction at
// `exit`. That instruction loads r9, r10 and the PC. Its replacement and the hook's address, in ARM state, go into the
// unpacked loader before it starts.
//
// In the first generation, the hook's address goes to the word that the exit loads the PC from when the loader leaves.
// The hook keeps every register and ends with a jump to `continuation`, the address that the word contained. The loader
// also ends its steps through the instruction at `exit`, with other words.
//
// In the second generation, `exit_word` replaces the instruction at `exit`. The hook ends with that instruction,
// `exit_instruction`. It may use r9 and r10, and keeps the other registers.
struct LoaderHook
{
    uint32_t exit = 0;
    uint32_t exit_instruction = 0; // 0 in the first generation
    uint32_t exit_word = 0;        // an ARM load of the PC from address_word, or 0 in the first generation
    uint32_t address_word = 0;     // in the second generation, a word that the loader doesn't use
    uint32_t continuation = 0;     // 0 in the second generation
};

struct Build
{
    // The entry code, in ARM state: the target of the cartridge's first word.
    uint32_t entry = 0;

    // The entry code's table, or the first of its two tables, and the registers that the entry code sets for the
    // loader. The loader of the first generation reads its data relative to r0, the address of its packed data.
    uint32_t table = 0;
    std::vector<RegisterValue> registers;

    // The stacks of the IRQ, the supervisor and the system mode.
    uint32_t irq_stack = 0;
    uint32_t supervisor_stack = 0;
    uint32_t system_stack = 0;

    // The loader's packed data in the cartridge, for the BIOS's LZ77UnCompWram, where it unpacks and its size.
    uint32_t loader_source = 0;
    uint32_t loader = 0;
    uint32_t loader_size = 0;

    // The loader's exit. The NES program is in the work memory at the last of the `exits` times that the loader leaves.
    LoaderHook hook;
    int exits = 0;
};

// Reads the build of the emulator from the entry code and the loader. Returns false and leaves `error` empty for a
// cartridge with other entry code. Returns false and sets `error` when the loader can't be unpacked or isn't the one of
// the family.
bool ReadBuild(const Rom& rom, Build& build, std::string& error);

} // namespace agblib::classic_nes
