// SPDX-License-Identifier: MIT

// Finding the copies of the library in an image, and the routines of each copy that a game calls. The routines start
// with the same instructions in each build read of a major version. Their literal loads differ, and so do the offsets
// that name the parameters block's song and debug buffer, and the stack and the registers that init keeps. The
// patterns leave those out.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/agb/thumb.h"
#include "agblib/gax/driver.h"

namespace agblib::gax
{

using agblib::agb::Hex;

namespace
{

// The builds that detection reads routines for, by the text and the date of the copy's version.
constexpr std::array<Build, 5> kBuilds = {{
    {.version = "2.01D",
     .date = "Sep 28 2001",
     .layout = Layout::kHandlers,
     .params_size = 0x3C,
     .params_fx_set = 0x2C,
     .params_song = 0x30,
     .params_checks = 0x38,
     .params_fx_rate = 0,
     .params_fx_channels = 0x0E,
     .params_volume = 0x10,
     .variables_mixer = 0x14,
     .variables_output = 0x18,
     .variables_half = 0x2C,
     .channel_record = 0x54,
     .clears_ended = false,
     .unsigned_countdowns = true,
     .release_keeps_instrument = true,
     .mixer = Mixer::kSignedPoints,
     .rate_9079 = false},
    {.version = "2.11",
     .date = "Jan  4 2002",
     .layout = Layout::kHandlers,
     .params_size = 0x3C,
     .params_fx_set = 0x2C,
     .params_song = 0x30,
     .params_checks = 0x38,
     .params_fx_rate = 0,
     .params_fx_channels = 0x0E,
     .params_volume = 0x10,
     .variables_mixer = 0x14,
     .variables_output = 0x18,
     .variables_half = 0x2C,
     .channel_record = 0x58,
     .unsigned_countdowns = true,
     .release_keeps_instrument = true,
     .mixer = Mixer::kSignedPoints,
     .rate_9079 = false},
    {.version = "3.01",
     .date = "Sep 13 2002",
     .params_size = 0x3C,
     .params_fx_set = 0x2C,
     .params_song = 0x30,
     .params_checks = 0x38},
    {.version = "3.03A",
     .date = "Jun 30 2003",
     .params_size = 0x3C,
     .params_fx_set = 0x2C,
     .params_song = 0x30,
     .params_checks = 0x38,
     .silence = Silence::kByMegabyte,
     .echo_needs_sound = true},
    {.version = "3.05",
     .date = "Aug 13 2003",
     .params_size = 0x40,
     .params_fx_set = 0x30,
     .params_song = 0x34,
     .params_checks = 0x3C,
     .params_speed_offset = 0x14,
     .silence = Silence::kByMegabyte,
     .echo_needs_sound = true},
}};

// The first instructions of the mixer's frame routine, by which detection finds each copy, and of the routines that a
// game calls, in the builds of one major version. Init loads the song's address from the parameters block and play
// the debug buffer's, at offsets that differ by build.
struct RoutineCode
{
    std::string_view mixer;
    std::string_view new_params;
    std::string_view init;
    std::string_view interrupt;
    std::string_view play;
    std::string_view channel_volume;
};

constexpr std::array<RoutineCode, 2> kRoutineCode = {{
    // From 3.0 on.
    {.mixer = "B5F0 B084 1C04 1C0E 4F11 6839 6AC8 8882 7840 1C15 4345",
     .new_params = "B5F0 4647 B480 B081 1C06 2E00 D108 4802 4902 F001",
     .init = "B5F0 4657 464E 4645 B4E0 B081 1C07 2600 480E 6839 6001 6Bx9 4681 480D 4684",
     .interrupt = "B5F0 483B 6802 6811 483A 4281 D16D 6D50 2800 D06A",
     .play = "B570 B081 4847 6801 6D48 2800 D100 E0CB 6848 6Bx0 2800 D02B",
     .channel_volume = "B530 1C02 1C0D 2DFF D900 25FF 2001 4240 4282"},
    // Before 3.0.
    {.mixer = "B570 B085 1C04 1C0E 6820 68C1 6960 1808 2801 D002 3008 0183",
     .new_params = "B510 1C04 2C00 D109 4802 4903 F001 Fxxx E013",
     .init = "B5F0 4657 464E 4645 B4E0 B08x 1C07 2000 468x 683x 9x0x 687x 9x0x 48xx 428x D800",
     .interrupt = "B510 4C2x 6823 6819 482x 4281 D14x 6B18 2800 D0xx 6B18 2801 D110",
     .play = "B570 4E4C 6831 6B08 2800 D100 E08E 6848 6B40 2800 D002 2140 F7FF Fxxx 6830 6841",
     .channel_volume = "B510 1C02 1C0C 2CFF D900 24FF 2001 4240 4282 D125"},
}};

// The routines that a game calls come before the mixer's frame routine, within this many bytes.
constexpr uint32_t kCopySpan = 0x3000;

// The bytes of init that the search for the literal of the version's text reads.
constexpr uint32_t kInitSearch = 0x500;

// The instruction of the interrupt routine that loads the address of the word that points to the variables, in every
// build read.
constexpr uint32_t kInterruptVariables = 2;

// Returns the last match of `code` before `mixer`, within kCopySpan bytes, or 0.
uint32_t RoutineBefore(const std::vector<uint32_t>& matches, uint32_t mixer)
{
    uint32_t found = 0;
    for (const uint32_t at : matches)
    {
        if (at < mixer && mixer - at <= kCopySpan)
        {
            found = at;
        }
    }

    return found;
}

// Reads the version of the copy whose init is at `init`: a literal of init points to a word in the ROM that points to
// the version's text. Sets `in_ram` where no literal does, and the copy reads its text from RAM.
void ReadCopyVersion(const Rom& rom, uint32_t init, Copy& copy)
{
    for (uint32_t at = init; at < init + kInitSearch && rom.Contains(at, 2); at += 2)
    {
        if (!agb::IsThumbLiteralLoad(rom, at))
        {
            continue;
        }

        const uint32_t table = agb::ThumbLiteral(rom, at);
        if (rom.Contains(table, 4) && ReadVersionAt(rom, rom.U32(table), copy.version))
        {
            return;
        }
    }

    copy.in_ram = true;
}

// Returns a line of the log for `copy`.
std::string CopyLine(const Copy& copy)
{
    std::string line = "Copy at " + Hex(copy.mixer) + ": ";
    if (copy.routines.init == 0)
    {
        return line + "no routines of the builds read";
    }

    line += copy.in_ram ? "runs from RAM" : copy.version.text + " (" + copy.version.date + ")";
    line += ", new " + Hex(copy.routines.new_params) + ", init " + Hex(copy.routines.init) + ", interrupt " +
            Hex(copy.routines.interrupt) + ", play " + Hex(copy.routines.play) + ", channel volume " +
            Hex(copy.routines.channel_volume) + ", variables at " + Hex(copy.routines.variables) + ", " +
            std::to_string(copy.calls) + " calls of init";

    return line;
}

// Adds the copies of the builds of one major version to `info.copies`, each with its routines where it has all four.
void FindCopiesOf(const Rom& rom, const RoutineCode& code, DriverInfo& info)
{
    const auto find = [&rom](std::string_view pattern)
    {
        return agb::FindThumb(rom, agb::ParseThumbPattern(pattern));
    };
    const std::vector<uint32_t> news = find(code.new_params);
    const std::vector<uint32_t> inits = find(code.init);
    const std::vector<uint32_t> interrupts = find(code.interrupt);
    const std::vector<uint32_t> plays = find(code.play);
    const std::vector<uint32_t> channel_volumes = find(code.channel_volume);

    for (const uint32_t mixer : find(code.mixer))
    {
        Copy copy;
        copy.mixer = mixer;
        const Routines routines = {
            .new_params = RoutineBefore(news, mixer),
            .init = RoutineBefore(inits, mixer),
            .interrupt = RoutineBefore(interrupts, mixer),
            .play = RoutineBefore(plays, mixer),
            .channel_volume = RoutineBefore(channel_volumes, mixer),
        };
        if (routines.new_params != 0 && routines.init != 0 && routines.interrupt != 0 && routines.play != 0)
        {
            copy.routines = routines;
            copy.routines.variables = agb::ThumbLiteral(rom, routines.interrupt + kInterruptVariables);
            ReadCopyVersion(rom, routines.init, copy);
            copy.calls = agb::FindCalls(rom, routines.init).size();
        }

        info.copies.push_back(copy);
    }
}

} // namespace

Routines DriverInfo::GameRoutines() const
{
    return game_copy >= 0 ? copies[size_t(game_copy)].routines : Routines{};
}

const Build& DriverInfo::PlayerBuild() const
{
    if (build != nullptr)
    {
        return *build;
    }

    const Build* found = FindBuild(version);

    return found != nullptr ? *found : NewestBuild();
}

const Build* FindBuild(const Version& version)
{
    for (const Build& build : kBuilds)
    {
        if (version.text == build.version && version.date == build.date)
        {
            return &build;
        }
    }

    return nullptr;
}

const Build& NewestBuild()
{
    return kBuilds.back();
}

void FindCopies(const Rom& rom, DriverInfo& info)
{
    for (const RoutineCode& code : kRoutineCode)
    {
        FindCopiesOf(rom, code, info);
    }

    // The game's copy runs from the cartridge, and the cartridge's code calls its init.
    for (size_t i = 0; i < info.copies.size(); ++i)
    {
        const Copy& copy = info.copies[i];
        info.log.push_back(CopyLine(copy));
        const bool better = info.game_copy < 0 || copy.calls > info.copies[size_t(info.game_copy)].calls;
        if (copy.routines.init != 0 && !copy.in_ram && copy.calls != 0 && better)
        {
            info.game_copy = int(i);
        }
    }

    if (info.game_copy >= 0)
    {
        const Copy& copy = info.copies[size_t(info.game_copy)];
        info.version = copy.version;
        info.build = FindBuild(copy.version);
        info.log.push_back("The game calls the copy at " + Hex(copy.mixer) +
                           (info.build != nullptr ? "" : ", a build whose routines detection doesn't read"));
    }
}

} // namespace agblib::gax
