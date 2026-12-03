// SPDX-License-Identifier: MIT

#include "classic_nes/disk_system.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "ntdlib/mos6502/cpu.h"
#include "xsflib/bytes.h"

#include "agblib/classic_nes/disk.h"
#include "agblib/classic_nes/program.h"

namespace agblib::classic_nes::internal
{
namespace
{

// The status of the drive, and its value for the BIOS: a disk is in the drive and ready. Only the BIOS's check before a
// load reads it here.
constexpr uint16_t kDriveStatus = 0x4032;
constexpr uint8_t kDriveReady = 0x40;

// The opcode that enters the emulator, and its places in the BIOS.
constexpr uint8_t kTrap = 0x42;
constexpr uint16_t kTrapParameters = 0xE406; // STA $01, the end of reading the first parameter. Two bytes
constexpr uint16_t kTrapLoad = 0xE20A;       // the load of the files, after a delay
constexpr uint16_t kTrapGame = 0xEE9E;       // before the jump to the game

// The delay before the load. The emulator repeats the delay until the count in A is down to 0.
constexpr uint16_t kLoadDelay = 0xE207;

// Where the emulator enters the BIOS at the start of a game, and the highest ID of the files that a disk starts with:
// the operand of the BIOS's LDA.
constexpr uint16_t kGameStart = 0xEE9B;
constexpr uint16_t kBootLimit = 0xE474;

// What the BIOS's start leaves in the RAM from $FA on: its copies of the PPU's and the drive's registers, what the NMI
// and the IRQ do, and the mark of a start that isn't a soft reset.
constexpr size_t kBiosRam = 0xFA;
constexpr std::array<uint8_t, 10> kBiosRamAtStart = {0x2F, 0x00, 0x00, 0x00, 0x06, 0x10, 0xC0, 0x80, 0x35, 0xAC};

// The RAM that the BIOS's load of files uses: the addresses of its two parameters and the count of the loaded files.
constexpr size_t kDiskIdPointer = 0x00;
constexpr size_t kListPointer = 0x02;
constexpr size_t kFileCount = 0x0E;
constexpr uint8_t kListEnd = 0xFF;
constexpr size_t kMaxListedFiles = 0x100;

constexpr size_t kBiosSize = 0x2000;

// The size of a file above which the emulator leaves it out. The emulator leaves an empty file out too.
constexpr size_t kMaxFileSize = 0x8000;

} // namespace

DiskMachine::DiskMachine(const DiskSystem& disk, std::span<const uint8_t> prg, std::span<const uint8_t> clips,
                         uint8_t power_on_ram)
    : Machine(power_on_ram), prg_(prg.begin(), prg.end()), extra_(clips)
{
    if (clips.size() != disk.clips.end - disk.clips.start)
    {
        throw std::invalid_argument("the clips aren't the bank of the game");
    }

    const std::span<const uint8_t> copy = prg_;
    if (disk.disk_size == 0 || disk.disk_size > copy.size() || disk.bios > copy.size() ||
        copy.size() - disk.bios < kBiosSize)
    {
        throw std::invalid_argument("the NES program has no room for the disk and the BIOS");
    }

    sides_ = ReadDisk(copy.first(disk.disk_size));
    bios_ = copy.subspan(disk.bios, kBiosSize);
}

void DiskMachine::PowerOn()
{
    MutableRam().fill(0);
    LoadFiles({});
    std::copy(kBiosRamAtStart.begin(), kBiosRamAtStart.end(), MutableRam().begin() + kBiosRam);
    Write(0x4015, 0x00);
    Write(0x4015, 0x0F);

    // The BIOS has the interrupts on here.
    Cpu().SetRegs({.s = 0xFF, .pc = kGameStart});
}

uint8_t DiskMachine::ReadBoard(uint16_t address)
{
    if (address >= kBios)
    {
        return bios_[address - kBios];
    }

    if (address >= kProgramRam)
    {
        return program_ram_[address - kProgramRam];
    }

    return address == kDriveStatus ? kDriveReady : uint8_t{0};
}

void DiskMachine::WriteBoard(uint16_t address, uint8_t value)
{
    if (address >= kProgramRam && address < kBios)
    {
        program_ram_[address - kProgramRam] = value;
        written_[address] = value;
    }
    else if (address >= kExtraStart && address < kExtraEnd)
    {
        WriteSound(address, value);
        extra_.Write(address, value);
    }
}

std::vector<uint8_t> DiskMachine::BoardState() const
{
    std::vector<uint8_t> state;
    for (const auto& [address, value] : written_)
    {
        xsflib::AppendLe16(state, address);
        state.push_back(value);
    }

    return state;
}

void DiskMachine::TickBoardSound()
{
    extra_.Tick();
}

bool DiskMachine::BoardSounds() const
{
    return extra_.Sounds();
}

bool DiskMachine::HandleInstruction()
{
    ntdlib::mos6502::Registers registers = Cpu().Regs();
    if (Read(registers.pc) != kTrap)
    {
        return Machine::HandleInstruction();
    }

    switch (registers.pc)
    {
    case kTrapParameters:
        {
            MutableRam()[kDiskIdPointer + 1] = registers.a;
            const uint16_t disk_id = xsflib::LoadLe16(&MutableRam()[kDiskIdPointer]);
            side_ = Read(static_cast<uint16_t>(disk_id + kDiskIdSide));
            registers.pc += 2;
            break;
        }

    case kTrapLoad:
        registers.a--;
        if (registers.a == 0)
        {
            LoadFiles(ListedIds());
            registers.pc++;
        }
        else
        {
            registers.pc = kLoadDelay;
        }

        break;

    case kTrapGame:
        registers.pc++;
        break;

    default:
        return false;
    }

    Cpu().SetRegs(registers);

    return true;
}

void DiskMachine::LoadFiles(const std::vector<uint8_t>& ids)
{
    if (side_ >= sides_.size())
    {
        throw std::runtime_error("the NES program loads from side " + std::to_string(side_) +
                                 ", which the disk doesn't have");
    }

    for (const DiskFile& file : sides_[side_])
    {
        const bool asked = ids.empty() ? file.id <= bios_[kBootLimit - kBios]
                                       : std::find(ids.begin(), ids.end(), file.id) != ids.end();
        if (asked && !file.data.empty() && file.data.size() <= kMaxFileSize)
        {
            Load(file);
        }
    }
}

void DiskMachine::Load(const DiskFile& file)
{
    // A file that goes past its memory counts, but isn't loaded.
    const size_t end = file.address + file.data.size();
    if (file.type == kProgramFile && end <= kNesRamSize)
    {
        std::copy(file.data.begin(), file.data.end(), MutableRam().begin() + file.address);
    }
    else if (file.type == kProgramFile && file.address >= kProgramRam && end <= kBios)
    {
        std::copy(file.data.begin(), file.data.end(), program_ram_.begin() + (file.address - kProgramRam));
    }

    MutableRam()[kFileCount]++;
}

std::vector<uint8_t> DiskMachine::ListedIds()
{
    std::vector<uint8_t> ids;
    uint16_t list = xsflib::LoadLe16(&MutableRam()[kListPointer]);
    while (Read(list) != kListEnd && ids.size() < kMaxListedFiles)
    {
        ids.push_back(Read(list));
        list++;
    }

    return ids;
}

} // namespace agblib::classic_nes::internal
