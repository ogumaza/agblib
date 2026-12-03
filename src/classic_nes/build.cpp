// SPDX-License-Identifier: MIT

#include "agblib/classic_nes/build.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "ntdlib/arm/branch.h"

#include "agblib/agb/arm.h"
#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "classic_nes/run_internal.h"

namespace agblib::classic_nes
{
namespace
{

using agblib::agb::ArmPattern;

// The entry code of the first generation of the emulator. It loads the modes and the IRQ's stack from one table, sets
// the other stacks relative to that one, and the loader's address relative to the system mode's. It loads two registers
// from a second table. The loader's packed data follows that table.
constexpr std::array<ArmPattern, 14> kFirstEntryCode = {{
    {0xE28F0000, 0xFFFFFF00}, // add r0, pc, #table
    {0xE890001E},             // ldm r0, {r1, r2, r3, r4}
    {0xE129F001},             // msr cpsr_fc, r1: the IRQ mode
    {0xE1A0D002},             // mov sp, r2
    {0xE129F003},             // msr cpsr_fc, r3: the supervisor mode
    {0xE282D040},             // add sp, r2, #0x40
    {0xE129F004},             // msr cpsr_fc, r4: the system mode
    {0xE242D0A0},             // sub sp, r2, #0xA0
    {0xE28F0000, 0xFFFFFF00}, // add r0, pc, #second table
    {0xE24D1C0B},             // sub r1, sp, #0xB00
    {0xE8B00030},             // ldm r0!, {r4, r5}
    {0xE92D0003},             // push {r0, r1}
    {0xEF110000},             // svc 0x11: LZ77UnCompWram
    {0xE8BD8001},             // pop {r0, pc}
}};
constexpr uint32_t kFirstTableSize = 0x10;
constexpr uint32_t kFirstTableStack = 4;
constexpr uint32_t kSecondTableCode = 0x20;
constexpr uint32_t kSecondTableSize = 8;

// The entry code of the second generation. It loads seven registers from the table and sets the stacks relative to the
// loader's address.
constexpr std::array<ArmPattern, 11> kSecondEntryCode = {{
    {0xE28F5000, 0xFFFFFF00}, // add r5, pc, #table
    {0xE8B503D3},             // ldm r5!, {r0, r1, r4, r6, r7, r8, r9}
    {0xE129F007},             // msr cpsr_fc, r7: the IRQ mode
    {0xE281DEBA},             // add sp, r1, #0xBA0
    {0xE129F008},             // msr cpsr_fc, r8: the supervisor mode
    {0xE281DEBE},             // add sp, r1, #0xBE0
    {0xE129F009},             // msr cpsr_fc, r9: the system mode
    {0xE281DC0B},             // add sp, r1, #0xB00
    {0xE92D0003},             // push {r0, r1}
    {0xEF110000},             // svc 0x11: LZ77UnCompWram
    {0xE8BD8001},             // pop {r0, pc}
}};
constexpr std::array<int, 7> kTableRegisters = {0, 1, 4, 6, 7, 8, 9};

// The stacks of both generations, from the loader's address.
constexpr uint32_t kIrqStackOffset = 0xBA0;
constexpr uint32_t kSupervisorStackOffset = 0xBE0;
constexpr uint32_t kSystemStackOffset = 0xB00;

// The loader's exit in both generations: ldm r5!, {r9, r10, pc}.
constexpr uint32_t kExitInstruction = 0xE8B58600;

// The first generation's loader leaves once, with the emulator's code and the NES program unpacked. The instruction
// before its exit points r5 to the words that the exit loads: sub r5, pc, #offset.
constexpr int kFirstExits = 1;
constexpr uint32_t kPointInstruction = 0xE24F5000;
constexpr uint32_t kPointMask = 0xFFFFFF00;

// The second generation's loader leaves once with the emulator's code unpacked, and once with the NES program. A hook
// takes the place of its exit through ldr pc, [pc, #0x4C].
constexpr int kSecondExits = 2;
constexpr uint32_t kExitWord = 0xE59FF04C;
constexpr uint32_t kAddressWordOffset = 8 + 0x4C;

// The most bytes of a loader. The games' loaders are under 0x300.
constexpr uint32_t kMaxLoaderSize = 0x400;

// Whether the first word of the cartridge is a branch, and where it goes.
bool ReadEntry(const Rom& rom, uint32_t& entry)
{
    const uint32_t word = rom.U32(agb::kRomBase);
    if (word >> 24 != 0xEA)
    {
        return false;
    }

    entry = ntdlib::arm::BranchTarget(agb::kRomBase, word);

    return true;
}

// The address that `add rd, pc, #offset` at `address` gives.
uint32_t PcRelative(const Rom& rom, uint32_t address)
{
    return address + 8 + (rom.U32(address) & 0xFF);
}

// Sets the stacks of `build` and the loader's size. Returns false when the loader's data isn't in the cartridge, or the
// loader isn't in the work memory.
bool ReadLoader(const Rom& rom, Build& build)
{
    build.loader_size = rom.U32(build.loader_source) >> 8;
    build.irq_stack = build.loader + kIrqStackOffset;
    build.supervisor_stack = build.loader + kSupervisorStackOffset;
    build.system_stack = build.loader + kSystemStackOffset;

    return rom.Contains(build.loader_source, 4) && build.loader_size <= kMaxLoaderSize && build.loader % 4 == 0 &&
           build.loader >= agb::kIwramBase && build.loader + build.loader_size <= agb::kIwramBase + agb::kIwramSize;
}

// Reads the tables of the first generation's entry code.
bool ReadFirstTables(const Rom& rom, Build& build)
{
    build.table = PcRelative(rom, build.entry);
    const uint32_t second = PcRelative(rom, build.entry + kSecondTableCode);
    if (!rom.Contains(build.table, kFirstTableSize))
    {
        return false;
    }

    build.loader_source = second + kSecondTableSize;
    build.loader = rom.U32(build.table + kFirstTableStack) - kIrqStackOffset;
    build.registers = {{0, build.loader_source}, {1, build.loader}, {4, rom.U32(second)}, {5, rom.U32(second + 4)}};

    return ReadLoader(rom, build);
}

// Reads the table of the second generation's entry code.
bool ReadSecondTable(const Rom& rom, Build& build)
{
    build.table = PcRelative(rom, build.entry);
    if (!rom.Contains(build.table, 4 * static_cast<uint32_t>(kTableRegisters.size())))
    {
        return false;
    }

    uint32_t at = build.table;
    for (const int reg : kTableRegisters)
    {
        build.registers.push_back({reg, rom.U32(at)});
        at += 4;
    }

    build.loader_source = build.registers[0].value;
    build.loader = build.registers[1].value;

    return ReadLoader(rom, build);
}

// Finds the one exit in the unpacked loader.
bool FindExit(agb::System& gba, Build& build)
{
    int found = 0;
    for (uint32_t at = build.loader; at + 4 <= build.loader + build.loader_size; at += 4)
    {
        if (gba.Load(at, 4) == kExitInstruction)
        {
            build.hook.exit = at;
            found++;
        }
    }

    return found == 1;
}

// Reads how a hook gets control in the first generation's loader: the word that the exit loads the PC from, the last of
// its three.
bool ReadFirstHook(agb::System& gba, Build& build)
{
    const uint32_t point = build.hook.exit - 4;
    const uint32_t instruction = gba.Load(point, 4);
    if ((instruction & kPointMask) != kPointInstruction)
    {
        return false;
    }

    build.exits = kFirstExits;
    build.hook.address_word = point + 8 - (instruction & ~kPointMask) + 8;
    build.hook.continuation = gba.Load(build.hook.address_word, 4);

    return build.hook.continuation % 4 == 0 && build.hook.continuation >= agb::kVramBase &&
           build.hook.continuation < agb::kVramBase + agb::kVramSize;
}

// Reads how a hook gets control in the second generation's loader: the unused word that the exit's replacement loads.
bool ReadSecondHook(agb::System& gba, Build& build)
{
    build.exits = kSecondExits;
    build.hook.exit_instruction = kExitInstruction;
    build.hook.exit_word = kExitWord;
    build.hook.address_word = build.hook.exit + kAddressWordOffset;

    return build.hook.address_word + 4 <= build.loader + build.loader_size && gba.Load(build.hook.address_word, 4) == 0;
}

} // namespace

bool ReadBuild(const Rom& rom, Build& build, std::string& error)
{
    build = Build();
    error.clear();
    if (!ReadEntry(rom, build.entry))
    {
        return false;
    }

    const bool first = agb::MatchesArm(rom, build.entry, kFirstEntryCode);
    if (!first && !agb::MatchesArm(rom, build.entry, kSecondEntryCode))
    {
        return false;
    }

    if (!(first ? ReadFirstTables(rom, build) : ReadSecondTable(rom, build)))
    {
        error = "the NES emulator's entry code at " + agb::Hex(build.entry) + " has a table that can't be read";
        return false;
    }

    try
    {
        agb::System gba(rom);
        internal::StartAt(gba, build.entry);
        internal::RunTo(gba, build.loader);
        if (!FindExit(gba, build) || !(first ? ReadFirstHook(gba, build) : ReadSecondHook(gba, build)))
        {
            error = "the NES emulator's loader at " + agb::Hex(build.loader) + " isn't one that is known";
            return false;
        }
    }
    catch (const std::runtime_error& e)
    {
        error = std::string("the NES emulator's loader can't be unpacked: ") + e.what();
        return false;
    }

    return true;
}

} // namespace agblib::classic_nes
