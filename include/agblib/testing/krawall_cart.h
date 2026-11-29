// SPDX-License-Identifier: MIT

// Builds small cartridges with Krawall for tests: a synthetic copy of the code patterns that detection reads, the
// player's tables, the game's samples and the modules. A Cart places modules of the patterns that
// ntdlib/testing/krawall_files.h writes, with that header's tables and test samples.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ntdlib/krawall/build.h"
#include "ntdlib/krawall/module.h"
#include "ntdlib/testing/krawall_files.h"

#include "agblib/agb/gba.h"
#include "agblib/krawall/driver.h"
#include "agblib/testing/agb_cart.h"

namespace agblib::testing::krawall_cart
{

using agblib::agb::kRomBase;
using ntdlib::krawall::Build;
using ntdlib::krawall::kModeJingle;
using ntdlib::krawall::kModulePatterns;
using ntdlib::krawall::kOrderEnd;
using ntdlib::krawall::kOrderSkip;
using ntdlib::testing::krawall_files::Cell;
using ntdlib::testing::krawall_files::Pattern;

// Addresses in a test cartridge: the code patterns that detection reads, the game's calls of the library's settings,
// the game's routine that plays a jingle and its calls, the game's routine that plays an entry of its table of what it
// plays, the version string, the player's tables, the game's tables of samples and modules, the table of what the game
// plays, the samples and the modules.
inline constexpr uint32_t kPlay = kRomBase + 0x100;
inline constexpr uint32_t kTables = kRomBase + 0x140;
inline constexpr uint32_t kTimer = kRomBase + 0x180;
inline constexpr uint32_t kFrame = kRomBase + 0x1C0;
inline constexpr uint32_t kInit = kRomBase + 0x200;
inline constexpr uint32_t kQuality = kRomBase + 0x240;
inline constexpr uint32_t kMaster = kRomBase + 0x280;
inline constexpr uint32_t kGameInit = kRomBase + 0x2C0;
inline constexpr uint32_t kJingle = kRomBase + 0x300;
inline constexpr uint32_t kJingleCalls = kRomBase + 0x340;
inline constexpr uint32_t kPlayEntry = kRomBase + 0x380;
inline constexpr uint32_t kVersion = kRomBase + 0x400;
inline constexpr uint32_t kSineTable = kRomBase + 0x1000;
inline constexpr uint32_t kRampTable = kRomBase + 0x1080;
inline constexpr uint32_t kSquareTable = kRomBase + 0x1100;
inline constexpr uint32_t kRandomTable = kRomBase + 0x1180;
inline constexpr uint32_t kPeriodTable = kRomBase + 0x1200;
inline constexpr uint32_t kFineTuneTable = kRomBase + 0x1300;
inline constexpr uint32_t kLinearTable = kRomBase + 0x1400;
inline constexpr uint32_t kSampleTable = kRomBase + 0x2000;
inline constexpr uint32_t kInstrumentTable = kRomBase + 0x2100;
inline constexpr uint32_t kModuleTable = kRomBase + 0x2200;
inline constexpr uint32_t kPlayTable = kRomBase + 0x2800;
inline constexpr uint32_t kSampleData = kRomBase + 0x3000;
inline constexpr uint32_t kModules = kRomBase + 0x4000;

// A cartridge image being put together: a synthetic copy of the code patterns that detection reads, Krawall's tables,
// and the game's samples and modules.
class Cart : public agblib::testing::agb_files::CartImage
{
public:
    explicit Cart(bool code = true) : CartImage(0x10000)
    {
        WriteTables();
        if (code)
        {
            WriteCode();
        }
    }

    void PutString(uint32_t a, const std::string& s)
    {
        for (size_t i = 0; i < s.size(); i++)
        {
            Put8(a + uint32_t(i), uint8_t(s[i]));
        }
    }

    // Writes a module of `channels` channels, at the S3M module's speed and tempo, with `cells` in its one pattern of
    // `rows` rows, and adds it to the game's table of modules if `listed`. The header goes at `at`, if given, as in a
    // game. Returns its header's address.
    uint32_t Module(int channels, int rows, const std::vector<Cell>& cells, bool listed = true, uint32_t at = 0)
    {
        return Module(channels, {{rows, cells}}, listed, at);
    }

    // Writes a module of `channels` channels, at the S3M module's speed and tempo, whose orders play `patterns` in
    // turn, and adds it to the game's table of modules if `listed`. The header goes at `at`, if given, as in a game.
    // Returns its header's address.
    uint32_t Module(int channels, const std::vector<Pattern>& patterns, bool listed = true, uint32_t at = 0)
    {
        std::vector<uint32_t> addresses;
        uint32_t header = next_module_;
        for (const Pattern& p : patterns)
        {
            addresses.push_back(header);
            header = ntdlib::testing::krawall_files::WritePattern(*this, header, p, Build::k2003_09_01);
        }

        const uint32_t next = header;
        if (at)
        {
            header = at;
            size_ = std::max<size_t>(size_, at - kRomBase + kModulePatterns + 4 * patterns.size() + 0x100);
            Resize(size_);
        }

        const uint32_t table_end =
            ntdlib::testing::krawall_files::WriteModuleHeader(*this, header, channels, addresses, Build::k2003_09_01);
        const uint32_t end = at ? next : table_end;
        next_module_ = (end + 0xFF) & ~0xFFu;
        if (listed)
        {
            Put32(kModuleTable + 4 * uint32_t(listed_++), header);
        }

        return header;
    }

    // Makes the module at `header` hold songs separated by +++. Each song plays its patterns in turn.
    void Songs(uint32_t header, const std::vector<std::vector<uint8_t>>& songs)
    {
        std::vector<uint8_t> orders;
        for (size_t s = 0; s < songs.size(); s++)
        {
            if (s > 0)
            {
                orders.push_back(kOrderSkip);
            }

            Put8(header + 0x123 + uint32_t(s), uint8_t(orders.size()));
            orders.insert(orders.end(), songs[s].begin(), songs[s].end());
        }

        Put8(header + 1, uint8_t(orders.size()));
        for (uint32_t o = 0; o < 256; o++)
        {
            Put8(header + 3 + o, o < orders.size() ? orders[o] : kOrderEnd);
        }
    }

    // Writes the game's routine that plays an entry of its table of modules once, in krapPlay()'s jingle mode. The
    // routine takes the form of the one in Digimon Racing: push {r4, lr}; lsls r0, r0, #24; lsrs r4, r0, #24; ldr r1,
    // =table; lsls r0, r4, #2; adds r0, r0, r1; ldr r0, [r0]; movs r1, #mode; movs r2, #0; bl krapPlay. Digimon Racing
    // gives the jingle mode alone. One of the calls gives entry `entry` with movs r0, #entry. The other passes r5.
    void Jingle(int entry, int mode = kModeJingle)
    {
        PutHalfwords(kJingle,
                     {0xB510, 0x0600, 0x0E04, 0x4906, 0x00A0, 0x1840, 0x6800, uint16_t(0x2100 | mode), 0x2200});
        PutBl(kJingle + 18, kPlay);
        PutHalfwords(kJingle + 22, {0xBC10, 0xBC01, 0x4700});
        Put32(kJingle + 0x20, kModuleTable);
        Put16(kJingleCalls, uint16_t(0x2000 | entry));
        PutBl(kJingleCalls + 2, kJingle);
        Put16(kJingleCalls + 6, 0x1C28);
        PutBl(kJingleCalls + 8, kJingle);
    }

    // Writes the game's routine that plays an entry of its table of what it plays, in the form of Eragon's: ldr r1,
    // =table; lsls r0, r6, #3; adds r0, r0, r1; ldr r3, [r0]; ldr r4, [r0, #4]; ldrb r1, [r0, #4]; lsrs r2, r4, #8;
    // lsls r2, r2, #24; lsrs r2, r2, #24; adds r0, r3, #0; bl krapPlay. The table holds `entries`: a module, a mode
    // and a song each, in 8 bytes.
    void PlayTable(const std::vector<std::array<uint32_t, 3>>& entries)
    {
        PutHalfwords(kPlayEntry, {0x4906, 0x00F0, 0x1840, 0x6803, 0x6844, 0x7901, 0x0A22, 0x0612, 0x0E12, 0x1C18});
        PutBl(kPlayEntry + 20, kPlay);
        Put16(kPlayEntry + 24, 0x4770);
        Put32(kPlayEntry + 28, kPlayTable);

        for (size_t i = 0; i < entries.size(); i++)
        {
            const uint32_t entry = kPlayTable + 8 * uint32_t(i);
            Put32(entry, entries[i][0]);
            Put8(entry + 4, uint8_t(entries[i][1]));
            Put8(entry + 5, uint8_t(entries[i][2]));
        }
    }

    // Writes the game's routine that plays entry n of its table of modules, in the form of Franklin's Great
    // Adventures': push {r4, lr}; adds r4, r0, #0; ldr r0, =modules; lsls r1, r4, #2; adds r0, r1, r0; ldr r0, [r0];
    // ldr r3, =modes; adds r1, r1, r3; ldr r1, [r1]; bl krapPlay; ldr r0, =volumes; adds r0, r4, r0; ldrb r0, [r0];
    // movs r1, #0; bl krapSetMusicVol. The routine reads the table of modules at `modules`. The table of modes holds
    // a word for each entry, and the table of volumes a byte.
    void ModuleSettings(uint32_t modules, const std::vector<uint32_t>& modes, const std::vector<uint8_t>& volumes)
    {
        PutHalfwords(kPlayEntry, {0xB510, 0x1C04, 0x4807, 0x00A1, 0x1808, 0x6800, 0x4B06, 0x18C9, 0x6809});
        PutBl(kPlayEntry + 18, kPlay);
        PutHalfwords(kPlayEntry + 22, {0x4805, 0x1820, 0x7800, 0x2100});
        PutBl(kPlayEntry + 30, kPlayEntry + 34);
        Put16(kPlayEntry + 34, 0x4770);
        Put32(kPlayEntry + 36, modules);
        Put32(kPlayEntry + 40, kPlayTable);
        Put32(kPlayEntry + 44, kPlayTable + 0x100);
        for (size_t i = 0; i < modes.size(); i++)
        {
            Put32(kPlayTable + 4 * uint32_t(i), modes[i]);
            Put8(kPlayTable + 0x100 + uint32_t(i), volumes[i]);
        }
    }

private:
    // Writes the player's tables, then the samples and their table.
    void WriteTables()
    {
        ntdlib::krawall::PlayerInfo at;
        at.sine = kSineTable;
        at.ramp = kRampTable;
        at.square = kSquareTable;
        at.random = kRandomTable;
        at.periods = kPeriodTable;
        at.fine_tunes = kFineTuneTable;
        at.linear = kLinearTable;
        ntdlib::testing::krawall_files::WritePlayerTables(*this, at);
        ntdlib::testing::krawall_files::WriteTestSamples(*this, kSampleTable, kSampleData, Build::k2003_09_01);
    }

    // Writes the patterns of krapPlay(), the loads of the tables in the row's routine, the timers' setup,
    // getDmaAddress(), kragInit(), kramQualityMode() and kramSetMasterVol(), the game's calls of the last three, and
    // the version string.
    void WriteCode()
    {
        PutHalfwords(kPlay,
                     {0xB5F0, 0x4657, 0x464E, 0x4645, 0xB4E0, 0x1C0F, 0x4680, 0x4692, 0x1C38, 0x2204, 0x4010, 0x2800});
        PutHalfwords(kTables,
                     {0x0407, 0x4907, 0x0BBA, 0x588F, 0x0071, 0x616F, 0x3902, 0x5A78, 0x4F04, 0x0082, 0x58B8, 0x6128});
        Put32(kTables + 0x20, kInstrumentTable);
        Put32(kTables + 0x24, kSampleTable);
        PutHalfwords(kTimer, {0x4800, 0x4900, 0x4B00, 0x8008, 0x3102, 0x4805, 0x800B, 0x3906, 0x8008});
        Put32(kTimer + 0x20, 0xFC00);
        PutHalfwords(kFrame, {0x4900, 0x238A, 0x0058, 0x680B, 0x181A, 0x600A});
        PutHalfwords(kInit, {0xB510, 0x1C04, 0x2080, 0xF000, 0xF93B, 0x1C20, 0xF000, 0xF800, 0xF000, 0xF800});
        PutHalfwords(kQuality, {0xB530, 0x2210, 0x4002, 0x2A00, 0xD000, 0x4900, 0x2301, 0x700B});
        PutHalfwords(kMaster, {0xB5F0, 0x1C04, 0x0C20, 0x2800, 0xD000, 0x4900});

        // kragInit(1), kramSetMasterVol(0x40080) with the level from a literal, and kramQualityMode(0).
        Put16(kGameInit, 0x2001);
        PutBl(kGameInit + 2, kInit);
        Put16(kGameInit + 6, 0x4806);
        Put32(kGameInit + 0x20, 0x40080);
        PutBl(kGameInit + 8, kMaster);
        Put16(kGameInit + 0xC, 0x2000);
        PutBl(kGameInit + 0xE, kQuality);
        PutString(kVersion, "$Id: Krawall $Date: 2003/09/01 06:51:01 $");
    }

    uint32_t next_module_ = kModules;
    size_t size_ = 0x10000;
    int listed_ = 0;
};

} // namespace agblib::testing::krawall_cart
