// SPDX-License-Identifier: MIT

// What the tests of the GBA's drivers share: the check that a call throws, the comparisons of levels, a ROM of a test
// image, the check of the marks of a cartridge's reads, and a test program's set for archive mode.

#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "seqlib/testing/check.h"
#include "xsflib/testing/near.h"

#include "agblib/agb/rom.h"

namespace agblib::testing::agb_tests
{

using seqlib::testing::Throws;

// Whether a level of an enhanced mix is within 0.5 % of `expected`, and 1e-6 more.
inline bool NearLevel(float value, double expected)
{
    return xsflib::testing::Near(value, expected, 0.005 * std::fabs(expected) + 1e-6);
}

// Whether `value` is within `within` of `expected`. Prints both when it isn't.
inline bool NearPrinted(float value, double expected, double within = 0.002)
{
    const bool near = xsflib::testing::Near(value, expected, within);
    if (!near)
    {
        std::printf("%f, expected %f\n", double(value), expected);
    }

    return near;
}

// A ROM of the image `bytes`.
inline agblib::agb::Rom RomOf(std::vector<uint8_t> bytes)
{
    agblib::agb::Rom rom;
    rom.Assign(std::move(bytes));

    return rom;
}

// Whether the bytes of the cartridge from `first` up to `last` are all marked as read, or with `marked` false none of
// them (System::MarkRomReads).
inline bool Marked(const std::vector<uint8_t>& reads, uint32_t first, uint32_t last, bool marked = true)
{
    for (uint32_t address = first; address < last; address++)
    {
        if ((reads.at(address - agblib::agb::kRomBase) != 0) != marked)
        {
            return false;
        }
    }

    return true;
}

// A test program's set for archive mode: its files by path, and the song that it plays.
struct RomSet
{
    std::vector<uint8_t>* File(const std::string& path)
    {
        const auto file = files.find(path);
        return file != files.end() ? &file->second : nullptr;
    }

    std::map<std::string, std::vector<uint8_t>> files;
    int song = 0;
};

} // namespace agblib::testing::agb_tests
