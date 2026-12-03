// SPDX-License-Identifier: MIT

// GBA cartridge image access.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "ntdlib/mapped_bytes.h"
#include "xsflib/text.h"

namespace agblib::agb
{

constexpr uint32_t kRomBase = 0x08000000;

// Returns `v` as 0x and 8 capital hexadecimal digits, for messages about addresses and values in the ROM.
inline std::string Hex(uint32_t v)
{
    return xsflib::Hex(v, 8, true);
}

// A cartridge image mapped at 0x08000000. All reads take GBA bus addresses and are bounds-checked: out-of-range reads
// return 0 rather than failing. Callers must validate addresses with Contains() where it matters. The reads are those
// of View().
class Rom
{
public:
    // Loads a raw .gba image, or a GSF rip (.gsf / .minigsf / .gsflib, following _lib references). Returns false and
    // sets `error` on failure.
    bool Load(const std::string& path, std::string& error);

    // Uses `image` (mapped at 0x08000000) as the cartridge, e.g. for tests.
    void Assign(std::vector<uint8_t> image)
    {
        data_ = std::move(image);
        from_gsf_ = false;
        library_.clear();
        gsf_entry_.reset();
        gsf_reserved_.clear();
    }

    // Returns the image as bytes mapped at 0x08000000. The view is valid until the image changes.
    ntdlib::MappedBytes View() const
    {
        return ntdlib::MappedBytes(data_, kRomBase);
    }

    bool Contains(uint32_t addr, uint32_t len = 1) const
    {
        return View().Contains(addr, len);
    }

    uint8_t U8(uint32_t addr) const
    {
        return View().U8(addr);
    }

    int8_t S8(uint32_t addr) const
    {
        return View().S8(addr);
    }

    uint16_t U16(uint32_t addr) const
    {
        return View().U16(addr);
    }

    uint32_t U32(uint32_t addr) const
    {
        return View().U32(addr);
    }

    int32_t S32(uint32_t addr) const
    {
        return View().S32(addr);
    }

    // Returns a pointer to the byte at `addr`, or nullptr if the address is outside the image.
    const uint8_t* Ptr(uint32_t addr) const
    {
        return View().Ptr(addr);
    }

    // Returns the address just past the image.
    uint32_t End() const
    {
        return View().End();
    }

    size_t Size() const
    {
        return data_.size();
    }

    // Returns the game title in the header (0xA0, 12 characters).
    std::string Title() const;

    // Returns the game code in the header (0xAC, 4 characters).
    std::string GameCode() const;

    // Returns the software version in the header (0xBC): 0 for a game's first release, 1 for its first revision.
    uint8_t Version() const;

    bool FromGsf() const
    {
        return from_gsf_;
    }

    // Returns the ROM library used by a mini-GSF, or an empty string for other inputs.
    const std::string& GsfLibrary() const
    {
        return library_;
    }

    // Returns where the CPU of a GSF set starts: the start address of the first program loaded. A cartridge image
    // starts at 0x08000000.
    uint32_t GsfEntry() const
    {
        return gsf_entry_.value_or(kRomBase);
    }

    // Returns the reserved area of each file of a GSF set that has one, in the order of loading. The format sets the
    // area aside for a save state and defines no layout for it.
    const std::vector<std::vector<uint8_t>>& GsfReserved() const
    {
        return gsf_reserved_;
    }

private:
    // Loads a GSF file, the program in it and its libraries. `depth` counts the libraries that led to it.
    bool LoadGsf(const std::string& path, int depth, std::string& error);

    // Copies a GSF program section into the image, at the address it gives.
    bool ApplyGsfProgram(const std::vector<uint8_t>& program, std::string& error);

    std::vector<uint8_t> data_;
    bool from_gsf_ = false;
    std::string library_;
    std::optional<uint32_t> gsf_entry_;
    std::vector<std::vector<uint8_t>> gsf_reserved_;
};

// Resets `info`, and sets its `game` to the entry of `games` with the game code and the software version of `rom`, the
// entry's members `code` and `version`. Returns false when there is none.
template <typename Game, typename Info>
bool FindRelease(const Rom& rom, const std::vector<Game>& games, Info& info)
{
    info = Info();
    const std::string code = rom.GameCode();
    for (const Game& game : games)
    {
        if (code == game.code && rom.Version() == game.version)
        {
            info.game = game;
            return true;
        }
    }

    return false;
}

// Returns the `count` bytes of `rom` from `address` on in hex. Each byte comes out as two capital digits and a space.
// The listings of a song's commands show each command's bytes this way.
std::string HexBytes(const Rom& rom, uint32_t address, uint32_t count);

// A table that detection found: its address, the bytes that it takes up and its name for an error.
struct RomTable
{
    uint32_t address = 0;
    uint32_t size = 0;
    const char* name = "";
};

// Returns the name of the first of `tables` that isn't whole in `rom`, or null if all of them are.
const char* MissingTable(const Rom& rom, std::span<const RomTable> tables);

} // namespace agblib::agb
