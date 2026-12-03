// SPDX-License-Identifier: MIT

#include "agblib/classic_nes/boot.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>

#include "ntdlib/arm/cpu.h"

#include "agblib/agb/rom.h"
#include "classic_nes/run_internal.h"

namespace agblib::classic_nes
{
namespace internal
{
namespace
{

// The cycles of a run to one address. The games' starts take about a tenth of it.
constexpr uint64_t kRunCycles = 100'000'000;

// No instruction's address.
constexpr uint32_t kNoStop = 0xFFFFFFFF;

} // namespace

void StartAt(agb::System& gba, uint32_t entry)
{
    gba.Cpu().Jump(entry, ntdlib::arm::Mode::kSystem);
    gba.Cpu().SetReg(13, agb::System::kStack);
}

void RunTo(agb::System& gba, uint32_t address)
{
    gba.Cpu().SetStopAddress(address);
    const ntdlib::arm::StopReason reason = gba.Cpu().Run(kRunCycles);
    gba.Cpu().SetStopAddress(kNoStop);

    if (reason != ntdlib::arm::StopReason::kStopAddress)
    {
        throw std::runtime_error("the game's start doesn't reach " + agb::Hex(address) + ": it stops at " +
                                 agb::Hex(gba.Cpu().Pc()));
    }
}

void RunOne(agb::System& gba)
{
    gba.Cpu().Run(1);
}

} // namespace internal

namespace
{

// Runs to where a hook gets control, and past the instruction there. The first generation's loader ends each of its
// steps through its exit. A hook there runs only at the continuation.
void RunToHook(agb::System& gba, const LoaderHook& hook)
{
    internal::RunTo(gba, hook.continuation ? hook.continuation : hook.exit);
    internal::RunOne(gba);
}

} // namespace

BootedMemory Boot(const Rom& rom, const Build& build)
{
    BootedMemory memory;
    agb::System gba(rom);
    gba.MapVram();
    gba.MarkRomReads(&memory.reads);

    internal::StartAt(gba, build.entry);
    for (int exit = 0; exit < build.exits; exit++)
    {
        RunToHook(gba, build.hook);
    }

    memory.ewram.resize(agb::kEwramSize);
    for (size_t i = 0; i < memory.ewram.size(); i++)
    {
        memory.ewram[i] = static_cast<uint8_t>(gba.Load(agb::kEwramBase + static_cast<uint32_t>(i), 1));
    }

    return memory;
}

} // namespace agblib::classic_nes
