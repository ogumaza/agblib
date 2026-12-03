// SPDX-License-Identifier: MIT

// Reading the disk of a Disk System game in the Classic NES Series. The emulator has no disk drive. It keeps a copy of
// the disk in the work memory: for each side, a header and the side's files one after another. A file is its header and
// its data. The copy has no file names, checksums or gaps.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace agblib::classic_nes
{

// The ID of a side of a disk, and the byte of it that is the side's number. The BIOS compares the disk's ID with the
// one that a program passes to it.
constexpr size_t kDiskIdSize = 10;
constexpr size_t kDiskIdSide = 6;

// The type of a file whose data goes to the CPU's memory. The other types' data goes to the PPU's.
constexpr uint8_t kProgramFile = 0;

struct DiskFile
{
    uint8_t id = 0;
    uint16_t address = 0; // where the data goes
    uint8_t type = kProgramFile;
    std::span<const uint8_t> data; // in the copy
};

// The files of each side of `disk`, a whole copy of a disk. Throws std::runtime_error when `disk` isn't one.
std::vector<std::vector<DiskFile>> ReadDisk(std::span<const uint8_t> disk);

} // namespace agblib::classic_nes
