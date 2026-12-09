// SPDX-License-Identifier: MIT

// Small synthetic cartridges of Konami's GBA driver for tests. SyntheticRom contains two songs and a sample at fixed
// places, for a driver whose tables a test gives by hand. ScanRom lays out a song table and a sample table for the
// detection scans to find. Neither contains the driver's code. CommandReader and CodeWithLiterals write pieces of that
// code, and DungeonDiceImage contains all the code that detection of the Dungeon Dice Monsters revision reads.

#pragma once

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "agblib/agb/gba.h"
#include "agblib/agb/rom.h"
#include "agblib/konami/seqformat.h"
#include "agblib/testing/agb_files.h"

namespace agblib::testing::konami_cart
{

using agblib::agb::kRomBase;
using agblib::agb::Rom;
using agblib::konami::Revision;

// The size of a song table entry with 16 tracks, as the tests' songs have.
inline constexpr uint32_t kSongEntrySize = 36;

// A cartridge image being put together.
class Image : public agblib::testing::agb_files::CartImage
{
public:
    using CartImage::CartImage;

    // Writes entry `song` of the song table at `table` in revision `revision`: its base address and the offset of every
    // track. Each offset is `rest` unless `offsets` gives another. Entries of the WCT 2004 revision have the same
    // layout as those of the Ultimate Masters revision.
    void Song(uint32_t table, int song, uint32_t base, uint16_t rest, const std::vector<std::pair<int, int>>& offsets,
              Revision revision = Revision::kUltimateMasters)
    {
        const uint32_t e = table + uint32_t(song) * SongEntrySize(revision);
        Put32(e, base);
        for (int t = 0; t < TrackCount(revision); t++)
        {
            Put16(e + 4 + 2 * uint32_t(t), rest);
        }

        for (const auto& [t, o] : offsets)
        {
            Put16(e + 4 + 2 * uint32_t(t), uint16_t(o));
        }
    }
};

// Songs and one sample at fixed places, for use with DriverOverrides.
inline constexpr uint32_t kSongTable = kRomBase + 0x100;
inline constexpr uint32_t kSongBase = kRomBase + 0x200;
inline constexpr uint32_t kSampleTable = kRomBase + 0x400;
inline constexpr uint32_t kSampleHeader = kRomBase + 0x500;

// The starts of song 0's tracks, relative to kSongBase: every track ends at once except 0 (PSG), 4 and 5 (samples).
inline constexpr uint16_t kRestOffset = 0x100;
inline const std::vector<std::pair<int, int>> kTrackOffsets = {{0, 0x40}, {4, 0x00}, {5, 0x80}};

// Returns a cartridge without driver code, holding two songs and a sample at the places above. Song 0 loops and plays
// notes on tracks 0, 4 and 5; song 1 plays none.
inline Image SyntheticImage()
{
    Image m(0x1000);

    // Song 0.
    m.Song(kSongTable, 0, kSongBase, kRestOffset, kTrackOffsets);
    m.PutBytes(kSongBase + 0x100, {0x00, 0xFD});

    // Track 4: note (vol 16, sample 5), wait 10, rest, wait 5, loop the song.
    m.PutBytes(kSongBase + 0x00, {0x00, 0xA8, 0x10, 0x05, 0x0A, 0xE0, 0x05, 0xFF, 0x01, 0x00});

    // Track 5: wait 5, loop point (+2 bytes), wait 2, note (vol 7, sample 5, +12), wait 3, rest, wait 1, end.
    m.PutBytes(kSongBase + 0x80, {0x05, 0xF3, 0xAA, 0xBB, 0x02, 0xB7, 0x05, 0x0C, 0x03, 0xE0, 0x01, 0xFE});

    // Track 0: duty 25%, PSG note (vol 3, note 24), wait 4, rest, wait 0, end.
    m.PutBytes(kSongBase + 0x40, {0x00, 0x81, 0x00, 0xD3, 0x18, 0x04, 0xE0, 0x00, 0xFE});

    // Song 1: a placeholder that plays no notes. Every track: rest, wait 5, end.
    m.Song(kSongTable, 1, kSongBase + 0x180, 0, {});
    m.PutBytes(kSongBase + 0x180, {0x00, 0xE0, 0x05, 0xFE});

    // Sample 5: 64-point sawtooth at the mixer rate, one-shot.
    m.Put32(kSampleTable + 4 * 5, kSampleHeader);
    m.Put32(kSampleHeader, 0x1000);
    m.Put32(kSampleHeader + 4, 64);
    m.Put32(kSampleHeader + 8, 0xFFFFFFFF);
    for (int i = 0; i < 64; i++)
    {
        m.Put8(kSampleHeader + 12 + i, uint8_t(int8_t(i * 4 - 128)));
    }

    return m;
}

inline Rom SyntheticRom()
{
    return SyntheticImage().ToRom();
}

// The addresses ScanRom puts the song and sample tables at.
inline constexpr uint32_t kScanSongTable = kRomBase + 0x100;
inline constexpr uint32_t kScanSampleTable = kRomBase + 0x168;

// Returns a cartridge with no driver code, but with song and sample tables laid out the way the driver's data is, for
// the detection scans to find: two songs right after the song table, the tracks of each song tiling its data, and
// sample headers right after the sample table. `gap` puts that many bytes between the two songs.
inline Image ScanImage(uint32_t gap = 0)
{
    Image m(0x400);
    constexpr uint32_t kSong0 = kScanSongTable + 2 * kSongEntrySize;

    // Song 0: track 4 at +0 (note, sample 0), track 0 at +8 (PSG note), the other tracks share +17.
    m.Song(kScanSongTable, 0, kSong0, 17, {{4, 0}, {0, 8}});
    m.PutBytes(kSong0 + 0, {0x00, 0xA8, 0x10, 0x00, 0x0A, 0xE0, 0x05, 0xFE});
    m.PutBytes(kSong0 + 8, {0x00, 0x81, 0x00, 0xD3, 0x18, 0x04, 0xE0, 0x00, 0xFE});
    m.PutBytes(kSong0 + 17, {0x00, 0xFD});

    // Song 1, from the end of song 0's data: track 5 at +0 (note, sample 1, then stop the song), the other tracks share
    // +8.
    const uint32_t song1 = kSong0 + 19 + gap;
    m.Song(kScanSongTable, 1, song1, 8, {{5, 0}});
    m.PutBytes(song1 + 0, {0x00, 0xA3, 0x01, 0x08, 0xE0, 0x00, 0xFF, 0x00});
    m.PutBytes(song1 + 8, {0x00, 0xFD});

    // Samples 0 (one-shot) and 1 (looped), with their headers right after the table.
    constexpr uint32_t kHeader0 = kScanSampleTable + 8, kHeader1 = kHeader0 + 12 + 32;
    m.Put32(kScanSampleTable, kHeader0);
    m.Put32(kScanSampleTable + 4, kHeader1);

    m.Put32(kHeader0, 0x1000);
    m.Put32(kHeader0 + 4, 32);
    m.Put32(kHeader0 + 8, 0xFFFFFFFF);
    for (uint32_t i = 0; i < 32; i++)
    {
        m.Put8(kHeader0 + 12 + i, uint8_t(i * 8));
    }

    m.Put32(kHeader1, 0xC2D);
    m.Put32(kHeader1 + 4, 16);
    m.Put32(kHeader1 + 8, 4);
    for (uint32_t i = 0; i < 16; i++)
    {
        m.Put8(kHeader1 + 12 + i, uint8_t(i * 16));
    }

    return m;
}

inline Rom ScanRom(uint32_t gap = 0)
{
    return ScanImage(gap).ToRom();
}

// Returns the start of a command reader in Thumb code: ldrb r5,[r3] / cmp r5,#0xFC / ble / cmp r5,#0xFF / bne, then
// `third` (a cmp) / bne / cmp r5,#0xEF / bgt, then `fifth` (a cmp) / bne.
inline std::vector<uint16_t> CommandReader(uint16_t third, uint16_t fifth)
{
    return {0x781D, 0x2DFC, 0xDD1E, 0x2DFF, 0xD107, third, 0xD100, 0x2DEF, 0xDC00, fifth, 0xD110};
}

// Writes Thumb code `code` at `at`, a multiple of 4, and after it the literals that its ldr instructions load: for each
// (index, value) of `literals`, the instruction at that index loads the value.
inline void CodeWithLiterals(Image& m, uint32_t at, std::vector<uint16_t> code,
                             const std::vector<std::pair<int, uint32_t>>& literals)
{
    uint32_t literal = (at + 2 * uint32_t(code.size()) + 3) & ~3u;
    for (const auto& [index, value] : literals)
    {
        const uint32_t pc = (at + 2 * uint32_t(index) + 4) & ~3u;
        code[size_t(index)] = uint16_t((code[size_t(index)] & 0xFF00) | ((literal - pc) / 4));
        m.Put32(literal, value);
        literal += 4;
    }

    m.PutHalfwords(at, code);
}

// The tables of DungeonDiceImage().
inline constexpr uint32_t kDdmTable = kRomBase + 0x100;
inline constexpr uint32_t kDdmBase = kRomBase + 0x200;
inline constexpr uint32_t kDdmSamples = kRomBase + 0x2000;
inline constexpr uint32_t kDdmMap = kRomBase + 0x2200;
inline constexpr uint32_t kDdmPeriods = kRomBase + 0x2400;
inline constexpr uint32_t kDdmFreq = kRomBase + 0x2C00;
inline constexpr uint32_t kDdmWaves = kRomBase + 0x3800;
inline constexpr uint32_t kDdmWaveVolumes = kRomBase + 0x3900;

// Returns a cartridge with the code of the Dungeon Dice Monsters revision that detection looks for, its tables, and a
// song. Square 1: NR50 53, vibrato at depth 2, note (vol 8, note 0x20), wait 16, vibrato off, rest, end. Wave: wave 0,
// note (vol 9, note 0x20), wait 8, wave 1, wait 8, rest, end. Noise: note (vol 8, note 0x4A), wait 4, rest, end. Voice
// 0: note (vol 8, map entry 5, sample 3), wait 8, duty byte 3 and note 0x1C of the track's sample (vol 10), wait 8, a
// bend of +16, wait 8, rest, end.
inline Image DungeonDiceImage()
{
    Image m(0x4000);
    m.PutHalfwords(kRomBase + 0x800, CommandReader(0x2DFE, 0x2DFC));
    CodeWithLiterals(m, kRomBase + 0x1000, {0x00A0, 0x1900, 0x0080, 0x4900, 0x1841, 0x884C, 0x0420, 0x880D, 0x4328},
                     {{3, kDdmTable}});
    CodeWithLiterals(m, kRomBase + 0x1040, {0x00D1, 0x4800, 0x1808, 0x6805, 0x6841}, {{1, kDdmSamples}});
    CodeWithLiterals(m, kRomBase + 0x1080, {0x4900, 0x2400, 0x5F30, 0x0040, 0x1840, 0x8800}, {{0, kDdmFreq}});
    CodeWithLiterals(m, kRomBase + 0x10C0, {0x4800, 0x786D, 0x1828, 0x7800, 0x70A0}, {{0, kDdmMap}});
    CodeWithLiterals(m, kRomBase + 0x1100, {0x4800, 0x0051, 0x1809, 0x8808, 0x8038, 0x8808, 0x8018},
                     {{0, kDdmPeriods}});
    CodeWithLiterals(m, kRomBase + 0x1140, {0x0118, 0x4900, 0x1840, 0x6010}, {{1, kDdmWaves}});
    CodeWithLiterals(m, kRomBase + 0x1180, {0x4900, 0x7EF2, 0x0050, 0x1840, 0x7EB3, 0x8800, 0x4303},
                     {{0, kDdmWaveVolumes}});
    CodeWithLiterals(m, kRomBase + 0x11C0, {0x109B, 0x4800, 0x4900, 0x1A40}, {{1, kDdmFreq + 2 * 1164}, {2, kDdmFreq}});

    m.Song(kDdmTable, 0, kDdmBase, 0x60, {{0, 0x00}, {2, 0x10}, {3, 0x20}, {4, 0x30}}, Revision::kDungeonDiceMonsters);
    m.PutBytes(kDdmBase + 0x00, {0x00, 0xF0, 0x53, 0x00, 0x82, 0x00, 0xE8, 0x20, 0x10, 0x80, 0x00, 0xFC, 0x00, 0xFD});
    m.PutBytes(kDdmBase + 0x10, {0x00, 0x70, 0x00, 0xE9, 0x20, 0x08, 0x71, 0x08, 0xFC, 0x00, 0xFD});
    m.PutBytes(kDdmBase + 0x20, {0x00, 0xE8, 0x4A, 0x04, 0xFC, 0x00, 0xFD});
    m.PutBytes(kDdmBase + 0x30,
               {0x00, 0xB8, 0x05, 0x08, 0x03, 0x00, 0x9A, 0x1C, 0x08, 0xF2, 0x30, 0x08, 0xFC, 0x00, 0xFD});
    m.PutBytes(kDdmBase + 0x60, {0x00, 0xFD});

    // Sample 3: 64 points of a sawtooth at a period of 1677, with map entry 5 naming it. Pitch 24 * 16 + 1 has the
    // sample's period, and the pitches of notes 28 and 29 the periods 4 and 5 semitones up.
    m.Put32(kDdmSamples + 8 * 3, kDdmSamples + 0x100);
    m.Put32(kDdmSamples + 8 * 3 + 4, (4u << 20) | 1677);
    for (uint32_t i = 0; i < 64; i++)
    {
        m.Put8(kDdmSamples + 0x100 + i, uint8_t(i * 4));
    }

    m.Put8(kDdmMap + 5, 3);
    m.Put16(kDdmPeriods + 2 * (24 * 16 + 1), 1677);
    m.Put16(kDdmPeriods + 2 * (28 * 16 + 1), 1331);
    m.Put16(kDdmPeriods + 2 * (29 * 16 + 1), 1256);

    // The frequency table: a register value for each 1/16 semitone, restarting the channel, then 12 noise settings, and
    // the vibrato part, 4 entries for each note.
    for (uint32_t p = 0; p < 1152; p++)
    {
        m.Put16(kDdmFreq + 2 * p, uint16_t(0x8000 | std::min<uint32_t>(44 + p, 2047)));
    }

    for (uint32_t i = 0; i < 12; i++)
    {
        m.Put16(kDdmFreq + 2 * (1152 + i), uint16_t(0x8010 + 0x10 * i));
    }

    for (uint32_t i = 0; i < 288; i++)
    {
        m.Put16(kDdmFreq + 2 * (1164 + i), uint16_t(0x8000 | std::min<uint32_t>(44 + 4 * i, 2047)));
    }

    // Waves 0 and 1, a square and a sawtooth, and the volume codes: 25%, 50%, 75% and 100% from volumes 1, 3, 6 and 9.
    for (uint32_t i = 0; i < 16; i++)
    {
        m.Put8(kDdmWaves + i, i < 8 ? 0xFF : 0x00);
        m.Put8(kDdmWaves + 16 + i, uint8_t(i * 0x11));
    }

    constexpr uint16_t kCodes[16] = {0x0000, 0x6000, 0x6000, 0x4000, 0x4000, 0x4000, 0x8000, 0x8000,
                                     0x8000, 0x2000, 0x2000, 0x2000, 0x2000, 0x2000, 0x2000, 0x2000};
    for (uint32_t v = 0; v < 16; v++)
    {
        m.Put16(kDdmWaveVolumes + 2 * v, kCodes[v]);
    }

    return m;
}

} // namespace agblib::testing::konami_cart
