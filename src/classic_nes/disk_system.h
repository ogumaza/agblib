// SPDX-License-Identifier: MIT

// The NES with the Famicom Disk System as the emulator of the Classic NES Series has it: the memory, the BIOS from the
// emulator's copy, and the sound channel of the Disk System.
//
// The emulator has no disk drive. Its copy of the BIOS has the undocumented opcode $42 at some places. The opcode
// enters the emulator, which does the work of the code that was there. The machine has the three of them that the
// player reaches, and starts the program as the emulator does: the emulator does the work of the BIOS's start by
// itself, and enters the BIOS where it jumps to the game. The facts come from the emulator's code (by disassembly).

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

#include "agblib/classic_nes/disk.h"
#include "agblib/classic_nes/program.h"
#include "classic_nes/extra_channel.h"
#include "classic_nes/machine.h"

namespace agblib::classic_nes::internal
{

class DiskMachine final : public Machine
{
public:
    // A machine on `prg`, the copies of the disk and the BIOS that `disk` describes. Throws std::runtime_error when the
    // disk can't be read, and std::invalid_argument when `prg` has no room for the copies, or `clips` isn't as large as
    // the bank that `disk` describes. The machine keeps a view of `clips`.
    DiskMachine(const DiskSystem& disk, std::span<const uint8_t> prg, std::span<const uint8_t> clips,
                uint8_t power_on_ram);

protected:
    void PowerOn() override;
    uint8_t ReadBoard(uint16_t address) override;
    void WriteBoard(uint16_t address, uint8_t value) override;
    std::vector<uint8_t> BoardState() const override;
    void TickBoardSound() override;
    bool BoardSounds() const override;
    bool HandleInstruction() override;

private:
    static constexpr uint16_t kProgramRam = 0x6000;
    static constexpr uint16_t kBios = 0xE000;

    // Loads the files of the side whose IDs are in `ids`, in the order of the side. The files that a disk starts with
    // have the IDs up to the one in the BIOS. Those are loaded where there's no ID in `ids`.
    void LoadFiles(const std::vector<uint8_t>& ids);

    // Loads `file` and counts it.
    void Load(const DiskFile& file);

    // The IDs of the list at the address in $02, up to its end.
    std::vector<uint8_t> ListedIds();

    std::vector<uint8_t> prg_;
    std::vector<std::vector<DiskFile>> sides_; // in prg_
    std::span<const uint8_t> bios_;            // in prg_
    std::array<uint8_t, kBios - kProgramRam> program_ram_ = {};
    std::map<uint16_t, uint8_t> written_; // what the program has written to the program RAM
    uint8_t side_ = 0;
    ExtraChannel extra_;
};

} // namespace agblib::classic_nes::internal
