// SPDX-License-Identifier: MIT

#include "agblib/gax/driver.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ntdlib/windows1252.h"

#include "agblib/agb/rom.h"
#include "agblib/gax/song.h"

namespace agblib::gax
{

using agblib::agb::Hex;
using agblib::agb::kRomBase;

namespace
{

// The driver's table of mixer rates in the builds from 3.0 on: the rate in hertz and the timer's period. The builds
// before 3.0 have the table without 9079 Hz (Build::rate_9079).
constexpr uint16_t kRate9079 = 9079;
constexpr std::array<MixerRate, kMixerRates> kRates = {{
    {5735, 2926},
    {9079, 1848},
    {10513, 1596},
    {11469, 1463},
    {13380, 1254},
    {15769, 1064},
    {18158, 924},
    {21025, 798},
    {26760, 627},
    {31537, 532},
    {36316, 462},
    {40138, 418},
    {42049, 399},
}};

// The profiles of the games read: what each game's code passes to the library's init, and the level that it gives the
// music's channels after init. Each value was read in the game's code and seen in mGBA 0.11.0, run from reset with key
// input only. The music volume is the one that the game plays at. BD4E and BCNE raise it from 0 by 0x10 before each
// frame's play after init, up to 0x100, which play holds to kFullVolume (PlayerSettings::volume_rise).
//
// - AC8E: the sound module's start at 0x08001880 stores the set 0x084E2368 and 3 channels for effects before init
//   (0x080018B6 to 0x080018E0). 0x0800183C then calls channel_volume with 0x80, the options screen's 50 % of MUSIC.
//   A change of song fades the old song out and the new one in through the same routine. The first song after the boot
//   starts at 0x80 without the fade.
// - AJJE: the menu (0x08312C10) and the cutscenes (0x08306680) store the rate 21025 and the set 0x083D1C5C, and leave
//   the effects' channels to the song. The levels (0x08311EDE) store the rate of the level table at 0x083D39CC, 18158
//   in all 24 entries, and 4 channels. A song takes the settings where the game first plays it: the menu plays
//   "spacelevel", the intro's cutscene "cave", and the levels the six other songs of the table. After each init,
//   0x083167F8 gives the channels the setting at 0x030059B4 (10 by default) times 14: 0x8C.
// - BD4E: the start of a song at 0x0803407C stores the set 0x0820445C, 2 channels and the music volume 0, and calls
//   channel_volume with 0xC8 after init (0x0803410C). The sound update at 0x08033FF8 raises the volume, then calls
//   play.
// - BCNE: the start of a song at 0x08021AD0 stores the rate 11000 (the library mixes at 11469 Hz), the effects' rate
//   8000, the set 0x083FF0A0, 3 channels and the music volume 0, and calls channel_volume with 0x100 after init
//   (0x08021B66). The sound update at 0x08021A06 raises the volume, then calls play (0x08021A7A).
// - BQ3E: the parameters block at 0x03002400 has the set 0x0866D8C0 and 3 channels at each call of init (0x08009778,
//   0x0801BF72, 0x0802BFFE). The game calls channel_volume only once, on the menu, with 0x100 (0x0802C040).
//
// The games of the builds before 3.0. Each value was read in the game's code and seen in mGBA 0.11.0, run from reset:
// - ACQE: the start of a song at 0x080017BC calls new, then stores the set 0x08559CD8 and 3 channels for effects, and
//   0 in the byte that halts on an error, before init (0x080017F0 to 0x0800181E). The rate stays at new's 0xFFFF:
//   each song plays at its header's rate. The sound update at 0x080016EC gives every channel the music's level through
//   channel_volume, then calls play (0x080017AC, 0x080017B0). The boot sets the level to 0xC0, the options' default
//   of 75 % (0x08022252), and the options' slider sets it in steps of 0x100 / 20. The first song and a song that starts
//   with no other playing (the title's, once A skips the story) play at 0xC0 from their first play. A song that
//   starts while another plays fades in from 0 by 0x10 a frame, after the old one fades out (0x08001AD8,
//   0x0800176A): the table leaves that fade out, as AC8E's. The game never writes the music's volume.
// - AIAE: the boot's set-up at 0x08000322 calls new, then stores the rate 15769, the set 0x0813EC3C and 4 channels for
//   effects. It leaves the byte that halts on an error at new's 1, and no size check fails. The start of a song at
//   0x08004046 keeps them and stores the music volume 0 before and after init. The sound handler at 0x08003FE4 calls
//   play, then raises the volume by 8 up to 0xF8, then to 0xFF (0x080040D2 to 0x080040E2), at every change of song:
//   the first play after init runs at 0. The game never calls channel_volume.
struct GameSettings
{
    const char* code = "";
    uint32_t init = 0; // the init of the copy that the game's code calls, to check that the build is the one read
    PlayerSettings settings;
    std::vector<SceneSettings> scenes;
};

const GameSettings kGameSettings[] = {
    {.code = "AC8E", .init = 0x080450A0, .settings = {.fx_set = 0x084E2368, .fx_channels = 3, .channel_volume = 0x80}},
    {.code = "AJJE",
     .init = 0x08317CD8,
     .settings = {.rate = 21025, .fx_set = 0x083D1C5C, .channel_volume = 0x8C},
     .scenes = {{.songs = {0x0835F9FC, 0x083601B0, 0x083605F4, 0x083610FC, 0x083613EC, 0x08361A9C},
                 .settings = {.rate = 18158, .fx_set = 0x083D1C5C, .fx_channels = 4, .channel_volume = 0x8C}}}},
    {.code = "BD4E",
     .init = 0x08042AD4,
     .settings = {.fx_set = 0x0820445C, .fx_channels = 2, .channel_volume = 0xC8, .volume_rise = 0x10}},
    {.code = "BCNE",
     .init = 0x0802CC3C,
     .settings = {.rate = 11000,
                  .fx_set = 0x083FF0A0,
                  .fx_channels = 3,
                  .fx_rate = 8000,
                  .channel_volume = 0x100,
                  .volume_rise = 0x10}},
    {.code = "BQ3E", .init = 0x0804E2C0, .settings = {.fx_set = 0x0866D8C0, .fx_channels = 3}},
    {.code = "ACQE", .init = 0x08038080, .settings = {.fx_set = 0x08559CD8, .fx_channels = 3, .channel_volume = 0xC0}},
    {.code = "AIAE",
     .init = 0x08010F58,
     .settings = {.rate = 15769, .fx_set = 0x0813EC3C, .fx_channels = 4, .volume_rise = 8, .rise_after_play = true}},
};

// The driver divides a thousand times the rate by this for a frame's samples: the frames a second, times a thousand.
constexpr uint32_t kFrameRateThousandths = 59727;

// The limits that detection puts on a header's fields. The library sets none of them. No song read comes near them.
constexpr uint16_t kMaxSteps = 256;
constexpr uint16_t kMaxLength = 1024;
constexpr uint16_t kMinRate = 5000;

// The size of a header in the builds before 2.3, and from 2.3 on, where a word follows the count of channels for
// sound effects. The handler of the header follows the header.
constexpr uint32_t kEarlyHeaderSize = 0x1C;
constexpr uint32_t kLaterHeaderSize = 0x20;

// The longest text of a name and an author that detection reads before a pattern table.
constexpr uint32_t kMaxTitleBytes = 160;

// The copyright sign in Windows-1252. It parts a song's name from its author.
constexpr uint8_t kCopyrightSign = 0xA9;

// Reads the fields that both layouts share. Returns false if a field is out of the range of a song.
bool ReadHeaderFields(const Rom& rom, uint32_t address, Song& song)
{
    if (!rom.Contains(address, kEarlyHeaderSize))
    {
        return false;
    }

    song = {};
    song.address = address;
    song.channels = rom.U16(address + kHeaderChannels);
    song.steps = rom.U16(address + kHeaderSteps);
    song.length = rom.U16(address + kHeaderLength);
    song.restart = rom.U16(address + kHeaderRestart);
    song.volume = rom.U16(address + kHeaderVolume);
    song.patterns = rom.U32(address + kHeaderPatterns);
    song.instruments = rom.U32(address + kHeaderInstruments);
    song.waves = rom.U32(address + kHeaderWaves);
    song.rate = rom.U16(address + kHeaderRate);
    const bool counts_fit = song.channels != 0 && song.channels <= kMaxChannels && song.steps != 0 &&
                            song.steps <= kMaxSteps && song.length != 0 && song.length <= kMaxLength &&
                            song.restart < song.length;
    const bool tables_fit = rom.U16(address + kHeaderVolume + 2) == 0 && rom.Contains(song.patterns) &&
                            rom.Contains(song.instruments, 4) && rom.Contains(song.waves, kWaveEntrySize) &&
                            (song.instruments & 3) == 0 && (song.waves & 3) == 0;

    return counts_fit && tables_fit && song.rate >= kMinRate && song.rate <= kRates.back().rate;
}

// Returns true if every pattern that the song's tables name decodes inside the ROM.
bool PatternsDecode(const Rom& rom, const Song& song)
{
    for (const uint32_t table : song.tables)
    {
        if ((table & 3) != 0 || !rom.Contains(table, uint32_t(song.length) * kOrderSize))
        {
            return false;
        }

        for (uint32_t place = 0; place < song.length; ++place)
        {
            const Order order = ReadOrder(rom, table, place);
            std::vector<Step> steps;
            if (rom.U8(table + place * kOrderSize + 3) != 0 ||
                !DecodePattern(rom, song.patterns + order.pattern, song.steps, steps))
            {
                return false;
            }
        }
    }

    return true;
}

// Sets the song's name and author from the text before its first pattern table: "name" (c) author, padded to a
// word's end with zeros.
void ReadTitle(const Rom& rom, Song& song)
{
    const uint32_t first_table = *std::min_element(song.tables.begin(), song.tables.end());
    uint32_t end = first_table;
    while (end > kRomBase && first_table - end < 4 && rom.U8(end - 1) == 0)
    {
        --end;
    }

    uint32_t start = end;
    const auto in_text = [](uint8_t c)
    {
        return (c >= 0x20 && c < 0x7F) || c >= 0xA0 || c == 0x92;
    };
    while (start > kRomBase && end - start < kMaxTitleBytes && in_text(rom.U8(start - 1)))
    {
        --start;
    }

    // The name ends at the quotation mark before the copyright sign, and starts at the one before that. A pattern's
    // last bytes can pass as text, and the search from the sign back leaves them out.
    const uint8_t* text = rom.Ptr(start);
    if (text == nullptr || end - start < 4)
    {
        return;
    }

    const uint8_t* text_end = text + (end - start);
    const uint8_t* sign = text_end - 1;
    while (sign > text + 2 && !(sign[0] == kCopyrightSign && sign[-1] == ' ' && sign[-2] == '"'))
    {
        --sign;
    }

    const uint8_t* close = sign - 2;
    const uint8_t* open = close;
    while (open > text && open[-1] != '"')
    {
        --open;
    }

    if (sign <= text + 2 || open == text)
    {
        return;
    }

    const uint8_t* author = sign + 1;
    while (author < text_end && *author == ' ')
    {
        ++author;
    }

    song.title = ntdlib::DecodeWindows1252(std::span(open, close));
    song.author = ntdlib::DecodeWindows1252(std::span(author, text_end));
}

// Reads the song of the earlier layout whose list of handlers starts at `list`. `header` is the header's address.
bool ReadHandlerSong(const Rom& rom, uint32_t list, uint32_t header, Song& song)
{
    if (!ReadHeaderFields(rom, header, song))
    {
        return false;
    }

    song.entry = list;
    song.fx_channels = rom.U8(header + kHeaderRate + 2);
    const uint32_t handlers = rom.U32(list);
    if (handlers != song.channels + kListFixedHandlers || !rom.Contains(list, 4 + handlers * 4))
    {
        return false;
    }

    for (uint32_t channel = 0; channel < song.channels; ++channel)
    {
        const uint32_t handler = rom.U32(list + kListChannels + channel * 4);
        if (!rom.Contains(handler, kHandlerSize))
        {
            return false;
        }

        song.tables.push_back(rom.U32(handler + kHandlerData));
    }

    if (!PatternsDecode(rom, song))
    {
        return false;
    }

    ReadTitle(rom, song);

    return true;
}

// Finds the songs of the later layout: every word-aligned place where a whole song reads.
void FindHeaderSongs(const Rom& rom, DriverInfo& info)
{
    for (uint32_t address = kRomBase; rom.Contains(address, kHeaderSize); address += 4)
    {
        // Most places fail on the first bytes: a count of channels, and a byte of 0 above it.
        const uint8_t channels = rom.U8(address);
        if (channels == 0 || channels > kMaxChannels || rom.U8(address + 1) != 0)
        {
            continue;
        }

        Song song;
        if (ReadSong(rom, address, song))
        {
            info.songs.push_back(std::move(song));
        }
    }
}

// Finds the songs of the earlier layout. A header's handler follows the header, and a song's list names that
// handler as its second.
void FindHandlerSongs(const Rom& rom, DriverInfo& info)
{
    // Each header's handler, by the handler's address.
    std::map<uint32_t, uint32_t> headers;

    for (uint32_t address = kRomBase; rom.Contains(address, kLaterHeaderSize + kHandlerSize); address += 4)
    {
        const uint8_t channels = rom.U8(address);
        if (channels == 0 || channels > kMaxChannels || rom.U8(address + 1) != 0)
        {
            continue;
        }

        Song song;
        if (!ReadHeaderFields(rom, address, song))
        {
            continue;
        }

        for (const uint32_t size : {kEarlyHeaderSize, kLaterHeaderSize})
        {
            if (rom.U32(address + size + kHandlerData) == address)
            {
                headers[address + size] = address;
            }
        }
    }

    for (uint32_t address = kRomBase; rom.Contains(address + kListHeaderHandler, 4); address += 4)
    {
        const auto found = headers.find(rom.U32(address + kListHeaderHandler));
        Song song;
        if (found != headers.end() && ReadHandlerSong(rom, address, found->second, song))
        {
            info.songs.push_back(std::move(song));
        }
    }

    const auto by_address = [](const Song& a, const Song& b)
    {
        return a.address < b.address;
    };
    std::sort(info.songs.begin(), info.songs.end(), by_address);
}

} // namespace

bool ReadVersion(const Rom& rom, Version& version)
{
    const uint8_t* image = rom.Ptr(kRomBase);
    const size_t text_size = std::strlen(kVersionText);
    if (image == nullptr || rom.Size() < text_size)
    {
        return false;
    }

    const uint8_t* end = image + rom.Size();
    const uint8_t* at = std::search(image, end, kVersionText, kVersionText + text_size);

    return at != end && ReadVersionAt(rom, kRomBase + uint32_t(at - image), version);
}

bool ReadVersionAt(const Rom& rom, uint32_t address, Version& version)
{
    const size_t text_size = std::strlen(kVersionText);
    const uint8_t* at = rom.Ptr(address);
    if (at == nullptr || !rom.Contains(address, uint32_t(text_size)) ||
        !std::equal(kVersionText, kVersionText + text_size, at))
    {
        return false;
    }

    // The number: an optional "v", digits, a point, digits, then letters and a suffix up to the space.
    const uint8_t* end = rom.Ptr(kRomBase) + rom.Size();
    const uint8_t* p = at + text_size;
    if (p < end && *p == 'v')
    {
        ++p;
    }

    const uint8_t* number = p;
    const auto is_digit = [](uint8_t c)
    {
        return c >= '0' && c <= '9';
    };
    version = {};
    for (; p < end && is_digit(*p); ++p)
    {
        version.major = version.major * 10 + (*p - '0');
    }

    if (p == number || p == end || *p != '.')
    {
        return false;
    }

    for (++p; p < end && is_digit(*p); ++p)
    {
        version.minor = version.minor * 10 + (*p - '0');
    }

    while (p < end && *p > ' ' && *p < 0x7F && p - number < 16)
    {
        ++p;
    }

    version.text.assign(number, p);

    // The build's date follows in brackets.
    if (end - p > 2 && p[0] == ' ' && p[1] == '(')
    {
        const uint8_t* close = std::find(p + 2, std::min(end, p + 16), uint8_t(')'));
        if (close != std::min(end, p + 16))
        {
            version.date.assign(p + 2, close);
        }
    }

    return true;
}

bool ModelsPlayer(const Version& version)
{
    return (version.major == 3 && version.minor >= 1) || (version.major < 3 && FindBuild(version) != nullptr);
}

bool ReadSong(const Rom& rom, uint32_t address, Song& song)
{
    if (!rom.Contains(address, kHeaderSize) || !ReadHeaderFields(rom, address, song))
    {
        return false;
    }

    song.entry = address;
    song.fx_rate = rom.U16(address + kHeaderFxRate);
    song.fx_channels = rom.U8(address + kHeaderFxChannels);
    for (uint32_t channel = 0; channel < song.channels; ++channel)
    {
        song.tables.push_back(rom.U32(address + kHeaderTables + channel * 4));
    }

    if (!PatternsDecode(rom, song))
    {
        return false;
    }

    ReadTitle(rom, song);

    return true;
}

bool DetectDriver(const Rom& rom, DriverInfo& info, std::string& error)
{
    info = {};
    error.clear();
    if (!ReadVersion(rom, info.version))
    {
        return false;
    }

    FindCopies(rom, info);
    info.log.push_back("GAX Sound Engine " + info.version.text + " (" + info.version.date + ")");
    SetGameSettings(rom.GameCode(), info);

    info.layout = info.version.major >= 3 ? Layout::kHeader : Layout::kHandlers;
    if (info.layout == Layout::kHeader)
    {
        FindHeaderSongs(rom, info);
    }
    else
    {
        FindHandlerSongs(rom, info);
    }

    if (info.songs.empty())
    {
        error = "The game has the GAX Sound Engine " + info.version.text + ", and no song of it was found.";
        return false;
    }

    for (const Song& song : info.songs)
    {
        info.log.push_back("Song at " + Hex(song.address) + ": " + std::to_string(song.channels) + " channels, " +
                           std::to_string(song.length) + " patterns of " + std::to_string(song.steps) + " steps, " +
                           std::to_string(song.rate) + " Hz" + (song.title.empty() ? "" : ", \"" + song.title + "\""));
    }

    return true;
}

bool SetGameSettings(std::string_view code, DriverInfo& info)
{
    for (const GameSettings& game : kGameSettings)
    {
        if (code != game.code)
        {
            continue;
        }

        // The profile contains addresses of the build that was read. Another build under the same code keeps the
        // library's defaults.
        if (info.GameRoutines().init != game.init)
        {
            info.warnings.push_back("another build of this game: its songs play at the library's defaults");
            return false;
        }

        info.settings = game.settings;
        info.scenes = game.scenes;
        return true;
    }

    return false;
}

std::vector<uint32_t> RisingVolumes(const PlayerSettings& settings)
{
    std::vector<uint32_t> volumes;
    if (settings.volume_rise == 0)
    {
        return volumes;
    }

    if (settings.rise_after_play)
    {
        volumes.push_back(0);
    }

    for (uint32_t volume = settings.volume_rise; volume < kVolumeRiseTop; volume += settings.volume_rise)
    {
        volumes.push_back(volume);
    }

    volumes.push_back(kVolumeRiseTop);

    return volumes;
}

PlayerSettings DriverInfo::SettingsOf(uint32_t song) const
{
    for (const SceneSettings& scene : scenes)
    {
        if (std::find(scene.songs.begin(), scene.songs.end(), song) != scene.songs.end())
        {
            return scene.settings;
        }
    }

    return settings;
}

MixerRate MixerRateFor(uint16_t rate, const Build* build)
{
    const bool rate_9079 = build == nullptr || build->rate_9079;
    const auto not_below = [rate, rate_9079](const MixerRate& entry)
    {
        return entry.rate >= rate && (rate_9079 || entry.rate != kRate9079);
    };
    const auto found = std::find_if(kRates.begin(), kRates.end(), not_below);

    return found != kRates.end() ? *found : kRates.back();
}

uint32_t FrameSamples(const MixerRate& rate)
{
    return uint32_t(rate.rate) * 1000 / kFrameRateThousandths;
}

} // namespace agblib::gax
