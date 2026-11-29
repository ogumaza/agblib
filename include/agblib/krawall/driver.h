// SPDX-License-Identifier: MIT

// Locating Krawall, Sebastian Kienzl's XM and S3M player for the GBA, in a ROM: its code, its tables, the game's
// samples and instruments, and the modules it plays. The modules' format and the player are ntdlib's (krawall).

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ntdlib/krawall/module.h"

#include "agblib/agb/rom.h"

namespace agblib::krawall
{

using agblib::agb::Rom;

// User-supplied overrides for driver detection.
struct DriverOverrides
{
    uint32_t module_table = 0; // a table of the game's modules, a word each, in place of the scan
    int module_count = 0;
    std::string program = "ntdlib"; // the name that the messages of what can't be read give
};

// Krawall's tables that the player reads and the settings that the game gives the mixer (ntdlib::krawall::PlayerInfo),
// with what detection found in the ROM.
struct DriverInfo : ntdlib::krawall::PlayerInfo
{
    uint32_t version = 0;      // the library's version string, or 0 if the game doesn't have it
    uint32_t play = 0;         // krapPlay(): starts a module (Thumb)
    uint32_t module_table = 0; // the game's table of modules that the scan found, a word each, or 0
    uint32_t play_table = 0;   // the game's table of what it plays, 8 bytes an entry, or 0
    int table_count = 0;       // its entries: the first ones of `modules`

    // The modified build loads each module from a music file. Detection unpacks the modules and maps them after the
    // ROM's end, in `unpacked`, a copy of the ROM with them. Each module's music file is in `files`, in the order of
    // `modules`.
    std::shared_ptr<const Rom> unpacked;
    std::vector<uint32_t> files;

    std::vector<std::string> log;      // detection results as text
    std::vector<std::string> warnings; // assumptions detection had to make
};

// Finds Krawall in `rom`. Returns false and sets `error` if the player's tables or the game's modules can't be found,
// or returns false with `error` empty if the game shows no sign of Krawall.
bool DetectDriver(const Rom& rom, const DriverOverrides& overrides, DriverInfo& info, std::string& error);

// Returns the ROM that the player reads: the copy with the unpacked modules in the modified build, or else `rom`.
inline const Rom& ModulesRom(const Rom& rom, const DriverInfo& info)
{
    return info.unpacked ? *info.unpacked : rom;
}

} // namespace agblib::krawall
