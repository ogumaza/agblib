// SPDX-License-Identifier: MIT

// The NES that runs a game's NES program, without what differs between a cartridge and the Disk System: the CPU, the
// RAM, the PPU as far as a reset code waits for it, and the APU with the log of its writes.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ntdlib/mos6502/cpu.h"

#include "agblib/classic_nes/program.h"
#include "classic_nes/apu.h"

namespace agblib::classic_nes::internal
{

// What a run has made so far (ProgramRun::Ticks(), ProgramRun::Ram() and ProgramRun::Writes()).
struct RunRecord
{
    uint32_t ticks = 0;
    std::array<uint8_t, kNesRamSize> ram = {};
    std::vector<ApuWrite> writes;
};

class Machine : public ntdlib::mos6502::Bus
{
public:
    // A machine whose RAM has the byte `power_on_ram` everywhere.
    explicit Machine(uint8_t power_on_ram);
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    // Runs the start of the program to its wait. Throws std::runtime_error when the program doesn't come to one, or has
    // an opcode that the machine doesn't have.
    void Start();

    // Runs one NMI, to the next wait. Throws as Start() does, and when the program has the NMI off.
    void Tick();

    const RunRecord& Record() const;

    // The bytes that the next ticks depend on.
    std::vector<uint8_t> State() const;

    bool Sounds() const;

    uint8_t Read(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;

protected:
    // Sets the CPU and the memory to where the program starts.
    virtual void PowerOn() = 0;

    // The memory and the devices above the APU's registers.
    virtual uint8_t ReadBoard(uint16_t address) = 0;
    virtual void WriteBoard(uint16_t address, uint8_t value) = 0;

    // The bytes of the memory and the devices above the APU's registers that the next ticks depend on.
    virtual std::vector<uint8_t> BoardState() const = 0;

    // Runs one tick of the board's sound, and whether the board sounds in the tick that ran last.
    virtual void TickBoardSound();
    virtual bool BoardSounds() const;

    // Handles the instruction at the PC in place of the CPU. Returns whether it did. The machine itself handles PHP.
    virtual bool HandleInstruction();

    // A write to the sound registers, with its entry in the log.
    void WriteSound(uint16_t address, uint8_t value);

    ntdlib::mos6502::Cpu& Cpu();
    std::array<uint8_t, kNesRamSize>& MutableRam();

private:
    // Runs to an instruction that jumps to itself.
    void RunToWait();

    RunRecord record_;
    uint8_t ppu_control_ = 0;
    bool vblank_ = true;
    Apu apu_;
    ntdlib::mos6502::Cpu cpu_;
    bool status_read_ = false; // whether the program has read the APU's status
    bool started_ = false;
};

} // namespace agblib::classic_nes::internal
