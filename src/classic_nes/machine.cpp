// SPDX-License-Identifier: MIT

#include "classic_nes/machine.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

#include "ntdlib/mos6502/cpu.h"
#include "xsflib/bytes.h"

#include "agblib/classic_nes/program.h"

namespace agblib::classic_nes::internal
{
namespace
{

constexpr uint16_t kPpu = 0x2000;
constexpr uint16_t kApu = 0x4000;
constexpr uint16_t kApuStatus = 0x4015;
constexpr uint16_t kApuEnd = 0x4018;

// The PPU's registers repeat each 8 bytes up to kApu.
constexpr uint16_t kPpuRegisters = 8;
constexpr uint16_t kPpuControl = 0;
constexpr uint16_t kPpuStatus = 2;
constexpr uint8_t kNmiOn = 0x80;
constexpr uint8_t kVblank = 0x80;

// The registers below kApuEnd that aren't the APU's: the sprites' DMA and the controllers' first port.
constexpr uint16_t kSpriteDma = 0x4014;
constexpr uint16_t kPad1 = 0x4016;

// The opcode PHP.
constexpr uint8_t kPushStatus = 0x08;

// The instructions after which a start or a tick fails. The games' take a small part of it.
constexpr uint32_t kMaxInstructions = 2'000'000;

} // namespace

Machine::Machine(uint8_t power_on_ram) : cpu_(*this)
{
    record_.ram.fill(power_on_ram);
}

void Machine::Start()
{
    PowerOn();
    RunToWait();
    started_ = true;
}

void Machine::Tick()
{
    if (!(ppu_control_ & kNmiOn))
    {
        throw std::runtime_error("the NES program waits with the NMI off");
    }

    // The NMI comes at the start of a vertical blank. The PC takes two bytes of the stack, and P the next.
    vblank_ = true;
    const auto pushed = static_cast<uint8_t>(cpu_.Regs().s - 2);
    cpu_.Nmi();
    record_.ram[ntdlib::mos6502::kStackPage + pushed] &= static_cast<uint8_t>(~ntdlib::mos6502::kUnused);
    RunToWait();
    apu_.Tick();
    TickBoardSound();
    record_.ticks++;
}

const RunRecord& Machine::Record() const
{
    return record_;
}

std::vector<uint8_t> Machine::State() const
{
    std::vector<uint8_t> state(record_.ram.begin(), record_.ram.end());
    const ntdlib::mos6502::Registers& regs = cpu_.Regs();
    state.insert(state.end(), {regs.a, regs.x, regs.y, regs.s, regs.p});
    xsflib::AppendLe16(state, regs.pc);
    if (status_read_)
    {
        const std::vector<uint8_t> apu = apu_.StatusState();
        state.insert(state.end(), apu.begin(), apu.end());
    }

    const std::vector<uint8_t> board = BoardState();
    state.insert(state.end(), board.begin(), board.end());

    return state;
}

bool Machine::Sounds() const
{
    return apu_.Sounds() || BoardSounds();
}

uint8_t Machine::Read(uint16_t address)
{
    if (address < kPpu)
    {
        return record_.ram[address % kNesRamSize];
    }

    if (address >= kApuEnd)
    {
        return ReadBoard(address);
    }

    if (address < kApu && address % kPpuRegisters == kPpuStatus)
    {
        // A read clears the flag. The next vertical blank comes before the read after that one.
        const uint8_t status = vblank_ ? kVblank : uint8_t{0};
        vblank_ = !vblank_;
        return status;
    }

    if (address == kApuStatus)
    {
        status_read_ = true;
        return apu_.Status();
    }

    return 0;
}

void Machine::Write(uint16_t address, uint8_t value)
{
    if (address < kPpu)
    {
        record_.ram[address % kNesRamSize] = value;
    }
    else if (address >= kApuEnd)
    {
        WriteBoard(address, value);
    }
    else if (address < kApu)
    {
        if (address % kPpuRegisters == kPpuControl)
        {
            ppu_control_ = value;
        }
    }
    else if (address != kSpriteDma && address != kPad1)
    {
        WriteSound(address, value);
    }
}

void Machine::TickBoardSound()
{
}

bool Machine::BoardSounds() const
{
    return false;
}

bool Machine::HandleInstruction()
{
    ntdlib::mos6502::Registers registers = cpu_.Regs();
    if (Read(registers.pc) != kPushStatus)
    {
        return false;
    }

    // The emulator pushes P without the two bits that the 6502 sets in the copy.
    Write(ntdlib::mos6502::kStackPage + registers.s, registers.p);
    registers.s--;
    registers.pc++;
    cpu_.SetRegs(registers);

    return true;
}

void Machine::WriteSound(uint16_t address, uint8_t value)
{
    apu_.Write(address, value);
    record_.writes.push_back({started_ ? std::optional<uint32_t>(record_.ticks) : std::nullopt, address, value});
}

ntdlib::mos6502::Cpu& Machine::Cpu()
{
    return cpu_;
}

std::array<uint8_t, kNesRamSize>& Machine::MutableRam()
{
    return record_.ram;
}

void Machine::RunToWait()
{
    for (uint32_t i = 0; i < kMaxInstructions; i++)
    {
        if (HandleInstruction())
        {
            continue;
        }

        const uint16_t pc = cpu_.Regs().pc;
        cpu_.Step();
        if (cpu_.Regs().pc == pc)
        {
            return;
        }
    }

    throw std::runtime_error("the NES program doesn't come to a wait");
}

} // namespace agblib::classic_nes::internal
