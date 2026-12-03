// SPDX-License-Identifier: MIT

#include "agblib/classic_nes/disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

#include "xsflib/bytes.h"

namespace agblib::classic_nes
{
namespace
{

// A side's header: the disk's ID with the side's number, the code of the next block and the count of files.
constexpr size_t kSideHeaderSize = kDiskIdSize + 2;
constexpr uint8_t kCountCode = 0x02;

// A file's header: its code, its number, its ID, its address, its size, its type and the code of its data.
constexpr size_t kFileHeaderSize = 9;
constexpr uint8_t kFileCode = 0x03;
constexpr uint8_t kDataCode = 0x04;

// The next `size` bytes of `disk` from `at`, which moves behind them.
std::span<const uint8_t> Take(std::span<const uint8_t> disk, size_t& at, size_t size)
{
    if (size > disk.size() - at)
    {
        throw std::runtime_error("the copy of the disk ends inside a side");
    }

    const std::span<const uint8_t> taken = disk.subspan(at, size);
    at += size;

    return taken;
}

DiskFile TakeFile(std::span<const uint8_t> disk, size_t& at)
{
    const std::span<const uint8_t> header = Take(disk, at, kFileHeaderSize);
    if (header[0] != kFileCode || header[8] != kDataCode)
    {
        throw std::runtime_error("the copy of the disk has no file where one starts");
    }

    DiskFile file = {.id = header[2], .address = xsflib::LoadLe16(&header[3]), .type = header[7]};
    file.data = Take(disk, at, xsflib::LoadLe16(&header[5]));

    return file;
}

} // namespace

std::vector<std::vector<DiskFile>> ReadDisk(std::span<const uint8_t> disk)
{
    std::vector<std::vector<DiskFile>> sides;
    size_t at = 0;
    while (at < disk.size())
    {
        const std::span<const uint8_t> header = Take(disk, at, kSideHeaderSize);
        if (header[kDiskIdSide] != sides.size() || header[kDiskIdSize] != kCountCode)
        {
            throw std::runtime_error("the copy of the disk has no side where one starts");
        }

        std::vector<DiskFile>& files = sides.emplace_back();
        for (uint8_t i = 0; i < header[kDiskIdSize + 1]; i++)
        {
            files.push_back(TakeFile(disk, at));
        }
    }

    return sides;
}

} // namespace agblib::classic_nes
