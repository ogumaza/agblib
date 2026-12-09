// SPDX-License-Identifier: MIT

// Enough of a GBA to call a game's sound driver: the ARM7TDMI, the work memories, the cartridge's ROM, the I/O
// registers, the DMA's immediate transfers and a BIOS of high-level calls in place of the console's. The caller calls
// the game's routines one at a time, in the order of the game's interrupts. Nothing runs between the calls: no
// interrupt, timer, sound DMA or display. The I/O registers keep what the code writes to them. The vertical count is
// the exception. It reads as a line that the caller sets, or else moves on a line with each read. Code that waits for a
// line then goes on. A timed DMA without repeat is the other exception. The system never runs its transfer. It clears
// the DMA's enable bit when the call returns. The console clears it after the one transfer. A later call can then start
// a DMA at once on that channel. The video memories and the save memory aren't modelled. Their accesses count as
// unmapped ones. A game that runs code from VRAM is the exception: the caller maps VRAM with MapVram(). The cartridge's
// ROM is a copy, and a write there changes the copy.
//
// The BIOS's calls follow GBATEK's description of the GBA's BIOS.

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "ntdlib/arm/cpu.h"
#include "xsflib/bytes.h"

#include "agblib/agb/rom.h"
#include "agblib/agb/sound_registers.h"

namespace agblib::agb
{

// The GBA's memory map.
constexpr uint32_t kBiosSize = 0x4000;
constexpr uint32_t kEwramBase = 0x02000000;
constexpr uint32_t kEwramSize = 0x40000;
constexpr uint32_t kIwramBase = 0x03000000;
constexpr uint32_t kIwramSize = 0x8000;
constexpr uint32_t kIoBase = 0x04000000;
constexpr uint32_t kIoSize = 0x400;
constexpr uint32_t kVramBase = 0x06000000;
constexpr uint32_t kVramSize = 0x18000;
constexpr uint32_t kMaxRomSize = 0x2000000;

// Whether all `size` bytes at `address` are in EWRAM.
constexpr bool InEwram(uint32_t address, uint32_t size)
{
    return xsflib::Holds(kEwramSize, kEwramBase, address, size);
}

// Whether all `size` bytes at `address` are in IWRAM.
constexpr bool InIwram(uint32_t address, uint32_t size)
{
    return xsflib::Holds(kIwramSize, kIwramBase, address, size);
}

// Whether all `size` bytes at `address` are in EWRAM, or all in IWRAM.
constexpr bool InWorkRam(uint32_t address, uint32_t size)
{
    return InEwram(address, size) || InIwram(address, size);
}

// The I/O registers that the sound drivers use. DISPSTAT gives the line of the vertical count's interrupt.
constexpr uint32_t kRegDispStat = 0x04000004;
constexpr uint32_t kRegVcount = 0x04000006;
constexpr uint32_t kRegDma0Source = 0x040000B0; // DMAs 1 to 3 follow, 12 bytes apart
constexpr uint32_t kRegTimer0Reload = 0x04000100;
constexpr uint32_t kRegWaitCnt = 0x04000204; // the wait states of the cartridge's accesses

// The registers of DMA channel n start at kRegDma0Source + n * kDmaStride: the source, the destination, the count at
// kDmaCount and the control at kDmaControl, by GBATEK. The control's bits: the enable, the repeat, 32-bit units, and
// the timing (0 at once, 1 the vertical blank, 2 the horizontal blank, 3 special, such as a sound FIFO's request).
constexpr uint32_t kDmaStride = 12;
constexpr uint32_t kDmaCount = 8;
constexpr uint32_t kDmaControl = 10;
constexpr uint16_t kDmaEnable = 0x8000;
constexpr uint16_t kDmaTiming = 0x3000;
constexpr uint16_t kDmaRepeat = 0x0200;
constexpr uint16_t kDmaWords = 0x0400;

// The lines of a frame, and the first line of the vertical blank.
constexpr int kFrameLines = 228;
constexpr int kVblankLine = 160;

class System final : public ntdlib::arm::Bus
{
public:
    // What Restore() uses to go back to the system's state between calls: the work memories, the I/O registers, VRAM
    // where it's mapped, the vertical count and the CPU's registers r0 to r12 and r14 of the system mode. The BIOS and
    // the cartridge stay out. A snapshot shares the 4 KiB pages that contain the same bytes with the snapshot that it
    // was saved after.
    class Snapshot
    {
        friend class System;

        // EWRAM's, IWRAM's, the I/O's, then VRAM's where it's mapped.
        std::vector<std::shared_ptr<const std::vector<uint8_t>>> pages_;
        std::array<uint32_t, 14> registers_ = {};
        int vcount_ = 0;
        std::optional<int> held_vcount_;
        uint64_t unmapped_ = 0;
    };

    // The stack pointer that each call starts with. The BIOS gives the system mode this stack.
    static constexpr uint32_t kStack = 0x03007F00;

    // The cycles after which a call fails.
    static constexpr uint64_t kCallCycles = 400'000'000;

    // A system with a copy of `rom` as its cartridge. Throws std::invalid_argument when the image is larger than the
    // GBA's 32 MiB.
    explicit System(const Rom& rom);
    System(const System&) = delete;
    System& operator=(const System&) = delete;
    ~System() override;

    ntdlib::arm::Cpu& Cpu();

    // Calls the routine at `address` (Thumb when bit 0 is set) in system mode with `args` in r0 to r3, from kStack, and
    // returns r0. Throws std::runtime_error when the routine makes a BIOS call that the system doesn't model, runs an
    // undefined instruction or doesn't return within kCallCycles.
    uint32_t Call(uint32_t address, std::span<const uint32_t> args = {});

    // Reads and writes memory as the CPU does. Unmapped addresses read as 0 and ignore writes.
    uint32_t Load(uint32_t address, int size);
    void Store(uint32_t address, int size, uint32_t value);

    // Holds the vertical count at `line`, or with std::nullopt lets it move on a line with each read.
    void HoldVcount(std::optional<int> line);

    // The count of reads and writes of addresses that the system doesn't map.
    uint64_t UnmappedAccesses() const;

    // Maps VRAM as plain memory, all 0, for a game that keeps code or data there. A write of a byte stores that byte
    // alone. The console stores it twice or not at all. Snapshots from before the call can't be restored after it.
    void MapVram();

    // Marks each byte of the cartridge that the CPU, a DMA or a BIOS call reads, from now on, with a 1 at the byte's
    // offset in `reads`. The system makes `reads` as large as the cartridge, in whole pages, and keeps its marks. A
    // ripper trims a game's image to the marked bytes. While the system marks, the CPU reads the cartridge one access
    // at a time and runs slower. A null `reads` stops the marking.
    void MarkRomReads(std::vector<uint8_t>* reads);

    // Takes a snapshot between calls. The pages that contain the same bytes as `previous`'s share its memory.
    Snapshot Save(const Snapshot* previous = nullptr) const;

    // Goes back to `snapshot`. The next calls give what they gave after the save.
    void Restore(const Snapshot& snapshot);

    // ntdlib::arm::Bus.
    uint8_t* Page(uint32_t page) override;
    uint32_t Read(uint32_t address, int size) override;
    void Write(uint32_t address, int size, uint32_t value) override;

    // Called after each write to an I/O register, with the register's address and the written bytes.
    std::function<void(uint32_t address, int size, uint32_t value)> on_io_write;

    // Called for an SWI whose call the BIOS doesn't model, with the call's number. It returns true when it handled the
    // call, and the CPU goes on after the SWI. A handler may call a routine with Cpu().Call(). That call uses the stack
    // where the SWI left it. Call() would start the stack again at kStack.
    std::function<bool(uint32_t number)> on_swi;

private:
    // The cartridge's byte at `address` while the system marks the cartridge's reads, or null.
    uint8_t* MarkedRom(uint32_t address);

    uint32_t ReadIo(uint32_t offset, int size);
    void WriteIo(uint32_t offset, int size, uint32_t value);

    // Runs DMA `channel`'s transfer if its control starts one at once.
    void StartDma(int channel);

    // Clears the enable bit of each timed DMA without repeat. The console clears it after that DMA's one transfer, at
    // the next blank or FIFO request after the call. The system doesn't run that transfer.
    void EndTimedDmas();

    // The BIOS's calls: Div, CpuSet, CpuFastSet, GetBiosChecksum, LZ77UnCompWram and LZ77UnCompVram. Returns false
    // for a call that the system doesn't model.
    bool Swi(ntdlib::arm::Cpu& cpu, uint32_t comment);
    void CpuSet(uint32_t source, uint32_t destination, uint32_t control, bool fast);

    // Decompresses the LZ77 data at `source` to `destination`. Returns false when the header doesn't name LZ77.
    bool Lz77(uint32_t source, uint32_t destination);

    std::vector<uint8_t> bios_;
    std::vector<uint8_t> ewram_;
    std::vector<uint8_t> iwram_;
    std::vector<uint8_t> io_;
    std::vector<uint8_t> vram_; // empty where it isn't mapped
    std::vector<uint8_t> rom_;
    std::optional<int> held_vcount_;
    int vcount_ = 0;
    uint64_t unmapped_ = 0;
    std::vector<uint8_t>* rom_reads_ = nullptr;
    std::string failure_;
    std::unique_ptr<ntdlib::arm::Cpu> cpu_;
};

} // namespace agblib::agb
