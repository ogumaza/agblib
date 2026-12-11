// SPDX-License-Identifier: MIT

// Locating Shin'en's GAX Sound Engine in a GBA ROM: the version that the library names in its text, and the songs.
// The game passes a song's header to the library's init routine, or in the builds before 3.0 the song's list of
// handlers. No table lists the songs, and detection finds each header and list by its form.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "agblib/agb/rom.h"

namespace agblib::gax
{

using agblib::agb::Rom;

// The text that every build of the library contains, before its version: "GAX Sound Engine 3.05A (Aug 16 2004)".
// Builds up to 2.01b write a "v" before the number.
constexpr char kVersionText[] = "GAX Sound Engine ";

// The two layouts of a song. In the builds from 3.0 on, a song's header lists the pattern table of each channel. In
// the builds before 3.0, a list of handlers contains the header and the pattern tables.
enum class Layout
{
    kHandlers, // the builds before 3.0
    kHeader,   // the builds from 3.0 on
};

// The library's version: the number before the point, the number after it as written ("05" gives 5, "3" gives 3,
// "35" gives 35) and the whole text with its letter.
struct Version
{
    int major = 0;
    int minor = 0;
    std::string text; // "3.05A"
    std::string date; // "Aug 16 2004"
};

// The offsets in a song's header. The header of a song of the later layout has room for kMaxChannels pattern tables.
constexpr uint32_t kHeaderChannels = 0x00;    // a halfword: the song's channels
constexpr uint32_t kHeaderSteps = 0x02;       // a halfword: the steps of a pattern
constexpr uint32_t kHeaderLength = 0x04;      // a halfword: the patterns that each channel plays in turn
constexpr uint32_t kHeaderRestart = 0x06;     // a halfword: the place in the pattern tables that the song loops to
constexpr uint32_t kHeaderVolume = 0x08;      // a halfword: the song's volume, 0x100 for the level of the samples
constexpr uint32_t kHeaderPatterns = 0x0C;    // a word: the address that the pattern tables count from
constexpr uint32_t kHeaderInstruments = 0x10; // a word: the table of the instruments' addresses
constexpr uint32_t kHeaderWaves = 0x14;       // a word: the table of the waves
constexpr uint32_t kHeaderRate = 0x18;        // a halfword: the mixer's rate in hertz
constexpr uint32_t kHeaderFxRate = 0x1A;      // a halfword: the rate of the sound effects' mixer, or 0 for one mixer
constexpr uint32_t kHeaderFxChannels = 0x1C;  // a byte: the channels for sound effects
constexpr uint32_t kHeaderTables = 0x20;      // a word a channel: the channel's pattern table
constexpr uint32_t kHeaderSize = 0xA4;
constexpr int kMaxChannels = 32;

// The echo's fields behind the pattern tables, all words. The first kHeaderEchoChannels channels play into the echo,
// and the others play after it. Each of the three taps has a delay in milliseconds, 0 for none after the first, and a
// level in 16ths. The echo's buffer lasts kHeaderEchoLength milliseconds, or kHeaderEchoOtherLength where
// kHeaderEchoOther isn't 0 and the game's flags don't have bit 4. A length of 0 turns the echo off.
constexpr uint32_t kHeaderEchoChannels = 0xA0;
constexpr uint32_t kHeaderEchoDelays = 0xA4;
constexpr uint32_t kHeaderEchoLevels = 0xB0;
constexpr uint32_t kHeaderEchoOtherLength = 0xBC;
constexpr uint32_t kHeaderEchoLength = 0xC0;
constexpr uint32_t kHeaderEchoOther = 0xC4;
constexpr uint32_t kEchoTaps = 3;

// A handler of the earlier layout, 7 words: three routines, a count and a list of handlers that it depends on, the
// size of its record in RAM and its data. A song is a list: the count of the handlers after it, the mixer's handler,
// the handler of the header, a list of other songs or 0, and a handler for each channel. A channel's handler has the
// channel's pattern table as its data. The mixer's handler depends on the channels.
constexpr uint32_t kHandlerDependencies = 0x0C;
constexpr uint32_t kHandlerData = 0x18;
constexpr uint32_t kHandlerSize = 0x1C;
constexpr uint32_t kListMixerHandler = 4;
constexpr uint32_t kListHeaderHandler = 8;
constexpr uint32_t kListChannels = 16;
constexpr uint32_t kListFixedHandlers = 3;

// The data of the mixer's handler, 7 words: the count of channels that play into the echo, from the first, then the
// delay in milliseconds and the level in 16ths of each of the echo's kEchoTaps taps. The echo is off where the first
// delay is 0, and the taps end at the next delay of 0.
constexpr uint32_t kMixerEchoChannels = 0x00;
constexpr uint32_t kMixerEchoTaps = 0x04;
constexpr uint32_t kMixerEchoTapSize = 8;

// The full level of a song's volume.
constexpr uint16_t kSongVolume = 0x100;

// An entry of a pattern table, 4 bytes: a halfword with the pattern's offset from the header's address for patterns,
// a signed byte with the semitones that the pattern's notes play higher, and a byte of 0.
constexpr uint32_t kOrderSize = 4;

// An entry of the table of waves, 8 bytes: the address of the first point and the count of points. The points are
// unsigned bytes. The first entry belongs to no wave.
constexpr uint32_t kWaveEntrySize = 8;

// The value of a wave's point that plays nothing.
constexpr uint8_t kSilentPoint = 0x80;

// A song's header.
struct Song
{
    auto operator<=>(const Song&) const = default;

    uint32_t address = 0; // the header
    // The address that a game passes to init for the song: the header in the later layout, and the song's list of
    // handlers in the earlier one.
    uint32_t entry = 0;
    uint16_t channels = 0;
    uint16_t steps = 0;
    uint16_t length = 0;
    uint16_t restart = 0;
    uint16_t volume = kSongVolume;
    uint32_t patterns = 0;
    uint32_t instruments = 0;
    uint32_t waves = 0;
    uint16_t rate = 0;
    uint16_t fx_rate = 0;
    uint8_t fx_channels = 0;
    std::vector<uint32_t> tables; // each channel's pattern table
    // The song's name and its author, from the text that the song's data contains before its first pattern table:
    // "name" (c) author. Both are empty if the song has no such text. The text is Windows-1252, and these are UTF-8.
    std::string title;
    std::string author;
};

// The offsets in the parameters block that a game passes to the library's routines new and init. new clears the block
// and sets its defaults. Init reads it. The first three are the same in every build read, and the others are those of
// the builds from 3.0 on (Build gives each build's).
// kParamsWorkspace is a word: the RAM that the library takes its variables, buffers and code from.
constexpr uint32_t kParamsWorkspace = 0x00;
constexpr uint32_t kParamsWorkspaceSize = 0x04; // a word: the bytes of that RAM
constexpr uint32_t kParamsRate = 0x08;          // a halfword: the mixer's rate in hertz, or 0xFFFF for the song's rate
constexpr uint32_t kParamsFxRate = 0x0A;        // a halfword: the rate of the sound effects' mixer
constexpr uint32_t kParamsFxChannels = 0x10;    // a halfword: the channels for sound effects
constexpr uint32_t kParamsVolume = 0x12;        // a halfword: the music's volume, 0xFFFF for kFullVolume

// How a build finds the points that the mixer reads past the end of a wave without a loop, for the rest of the frame
// in which the wave ends. Both point at silent points that the game's data contains.
enum class Silence
{
    kFirstWave,  // the first entry of the song's table of waves points at them
    kByMegabyte, // that entry points at a table with an address for each megabyte from the table's first address on
};

// The two mixers of the builds read.
enum class Mixer
{
    // The builds from 3.0 on: unsigned points, two at a time, into sums that the output stage takes a bias off.
    kUnsignedPairs,
    // The builds before 3.0: signed points into 16-bit sums. The first channel that sounds in a frame writes the sums,
    // and the others add to them. A channel's volume skips the factors at kFullVolume and drops no bits. The pitch
    // is held to 0xEF3 as an unsigned number, and the image contains the table of the rates of the pitches. The echo
    // reads its taps from the song's list of handlers. The output stage multiplies the sums by a gain from the count
    // of channels and holds them to a byte.
    kSignedPoints,
};

// A build of the library that detection reads routines for: the places in its parameters block and its variables that
// the builds don't share, and the differences of its player.
struct Build
{
    const char* version = ""; // as the library's text names it, such as "3.05"
    const char* date = "";
    Layout layout = Layout::kHeader;
    uint32_t params_size = 0;         // the bytes that new clears
    uint32_t params_fx_set = 0;       // a word: the set of sound effects, or 0 for none
    uint32_t params_song = 0;         // a word: the song's Song::entry
    uint32_t params_checks = 0;       // a byte: the library checks its sizes, and calls its error routine
    uint32_t params_speed_offset = 0; // a signed byte: the frames added to each step, or 0 where the build has none
    uint32_t params_fx_rate = kParamsFxRate; // or 0 where the build has none
    uint32_t params_fx_channels = kParamsFxChannels;
    uint32_t params_volume = kParamsVolume;
    // The offsets in the library's variables: the word that points to the music's mixer (its rate at +2 and its
    // samples a frame at +4), the output's double buffer, and the half of it that the next play mixes, 0 or 1.
    uint32_t variables_mixer = 0x24;
    uint32_t variables_output = 0x30;
    uint32_t variables_half = 0x48;
    // The bytes of a channel's record: 0x48 from 3.0 on. Before 3.0 the size includes the record's header of 0xC
    // bytes: 0x48 + 0xC in 2.01D and 0x4C + 0xC in 2.11. The record of 2.11 has one more word.
    uint32_t channel_record = 0x48;
    Silence silence = Silence::kFirstWave;
    // The echo runs only while a channel has a volume, the song steps and the music's volume isn't 0.
    bool echo_needs_sound = false;
    // The step of the song clears the flag of its end in each frame while the speed isn't 0. 2.01D never clears it.
    bool clears_ended = true;
    // The frames to the next step, the vibrato's wait and the frames to a window's next move count down as unsigned
    // bytes, and each runs out at 0. The builds from 3.0 on test them as signed bytes above 0.
    bool unsigned_countdowns = false;
    // A note-off for an instrument whose envelope has no sustain point keeps the instrument: its performance list
    // plays on, and its next row with a note sounds again. The builds from 3.0 on clear the instrument.
    bool release_keeps_instrument = false;
    Mixer mixer = Mixer::kUnsignedPairs;
    // The table of mixer rates has 9079 Hz. The builds before 3.0 have the other 12 rates.
    bool rate_9079 = true;
};

// The routines of a copy of the library that a game calls, as Thumb addresses with bit 0 clear, and the word in RAM
// that points to the library's variables.
struct Routines
{
    uint32_t new_params = 0; // new(params): clears the parameters block and sets its defaults
    uint32_t init = 0;       // init(params): sets the library up and starts the song in the block
    uint32_t interrupt = 0;  // the game calls it at each vertical blank: starts the timer and restarts the sound DMA
    uint32_t play = 0;       // the game calls it once a frame: steps the song and mixes the frame
    // channel_volume(channel, level): sets the volume of a channel of the music, or of every channel for -1, to the
    // level, up to kFullVolume. Init sets each channel's to kFullVolume.
    uint32_t channel_volume = 0;
    uint32_t variables = 0;
};

// A copy of the library in the image. Detection finds each copy by its mixer's frame routine.
struct Copy
{
    uint32_t mixer = 0;
    Routines routines; // all 0 where the copy has no routines of the builds read
    // The build that the copy's text names. Empty where the copy's code reads its text from RAM: the copy runs from
    // RAM, as the program that a game sends to a linked GBA does.
    Version version;
    bool in_ram = false;
    size_t calls = 0; // the calls of the copy's init in the image
};

// The full level of a channel's volumes and of the player's volume.
constexpr uint8_t kFullVolume = 0xFF;

// The top of the rise of the music's volume that a game makes after init (PlayerSettings::volume_rise). Play holds the
// volume to kFullVolume.
constexpr uint32_t kVolumeRiseTop = 0x100;

// The count of sound effects' channels that the parameters block starts with: the driver then takes the count from the
// song's header.
constexpr uint16_t kFxChannelsOfHeader = 0xFFFF;

// What a game sets besides the song.
struct PlayerSettings
{
    // The music's volume that the game passes to the driver, up to kFullVolume.
    uint8_t volume = kFullVolume;
    // The frames that the game adds to each step, or takes off it. The driver's parameters contain the byte, and the
    // library's defaults leave it at 0. Builds before 3.05 have no such byte, and the player ignores it there.
    int8_t speed_offset = 0;
    // The mixer's rate in hertz that the game asks for, or 0 for the song's rate. The driver mixes at the lowest of
    // its rates that isn't below it.
    uint16_t rate = 0;
    // The set of sound effects that the game passes, or 0 for none, and the channels for sound effects. Without a set
    // the driver has no such channels.
    uint32_t fx_set = 0;
    uint16_t fx_channels = kFxChannelsOfHeader;
    // The rate of the sound effects' mixer in hertz that the game asks for, or 0 for the library's choice.
    uint16_t fx_rate = 0;
    // The level that the game gives every channel of the music after init, through the library's channel_volume
    // routine. The routine holds it to kFullVolume, the level that init sets.
    uint16_t channel_volume = kFullVolume;
    // The step by which the game raises the music's volume in the parameters before each call of play after init,
    // from 0 up to kVolumeRiseTop, or 0 where the game leaves `volume` there. With a rise, `volume` is kFullVolume.
    uint8_t volume_rise = 0;
    // The game raises the volume after each call of play in place of before it: the first call after init plays at 0.
    bool rise_after_play = false;
};

// The settings that a game passes for some of its songs in place of DriverInfo::settings: the songs that one of its
// scenes plays first, such as its levels, and the scene's settings.
struct SceneSettings
{
    std::vector<uint32_t> songs; // the songs' headers
    PlayerSettings settings;
};

// What detection found.
struct DriverInfo
{
    // The version of the copy that the game's code calls, or else the first version text of the image.
    Version version;
    Layout layout = Layout::kHeader;
    std::vector<Song> songs; // in the order of their headers' addresses
    std::vector<Copy> copies;
    // The copy whose init the cartridge's code calls, or -1, and the build of that copy where detection has read it.
    int game_copy = -1;
    const Build* build = nullptr;
    // What the game sets besides the song, from the table of the games read, or the library's defaults, and the
    // settings of the game's scenes that pass others.
    PlayerSettings settings;
    std::vector<SceneSettings> scenes;
    std::vector<std::string> log;
    std::vector<std::string> warnings;

    // The routines that a game driver and a ripper call, or all 0.
    Routines GameRoutines() const;

    // The build that Player plays the songs as: `build`, or else the build that FindBuild() gives for `version`, or
    // else NewestBuild().
    const Build& PlayerBuild() const;

    // The settings that the game passes for the song at `song`: those of the first scene that plays it first, or else
    // `settings`.
    PlayerSettings SettingsOf(uint32_t song) const;
};

// Reads the library's version from the text of `rom`. Returns false if the ROM has no such text.
bool ReadVersion(const Rom& rom, Version& version);

// Reads the library's version from the text at `address`. Returns false if no such text starts there.
bool ReadVersionAt(const Rom& rom, uint32_t address, Version& version);

// Returns the music's volumes that the game stores in the parameters before each call of play after init while the
// volume rises (PlayerSettings::volume_rise), from the first call's: 0 where the game raises the volume after play.
// Without a rise there are none.
std::vector<uint32_t> RisingVolumes(const PlayerSettings& settings);

// Returns true if Player plays the songs of the build: one from 3.01 on, or one before 3.0 that FindBuild() has. The
// other builds before 3.01 differ in ways that the model doesn't follow.
bool ModelsPlayer(const Version& version);

// Reads the header at `address` in the later layout, with its pattern tables, its name and its author. Returns false
// if no song that the library can play starts there: a field is out of range, a table or a pattern isn't whole in the
// ROM, or a pattern doesn't decode.
bool ReadSong(const Rom& rom, uint32_t address, Song& song);

// Finds the library in `rom` by its text, and the songs by their headers, or by their lists of handlers in the builds
// before 3.0. Returns false and leaves `error` empty if the game shows no sign of the library. Returns false and sets
// `error` if the library is there and no song can be read. Finds the copies of the library and their routines too
// (FindCopies()).
bool DetectDriver(const Rom& rom, DriverInfo& info, std::string& error);

// Finds every copy of the library in `rom`, the routines of each copy of a build that detection reads, and the copy
// whose init the cartridge's code calls. Sets `info.copies`, `info.game_copy` and `info.build`, and logs each copy.
void FindCopies(const Rom& rom, DriverInfo& info);

// Sets `info.settings` and `info.scenes` from the profile of the game with the game code `code`, in the table of the
// games read, after FindCopies(). Returns false and changes nothing for a game that the table doesn't have. Returns
// false and adds a warning where the init of the copy that the game's code calls isn't the one of the build that the
// table read: the profile's addresses belong to that build. DetectDriver() calls it.
bool SetGameSettings(std::string_view code, DriverInfo& info);

// Returns the build that detection reads routines for whose text and date are `version`'s, or null.
const Build* FindBuild(const Version& version);

// Returns the newest build that detection reads routines for.
const Build& NewestBuild();

// The mixer's rates in hertz, and the timer's period of each in cycles of the system clock. A frame has 280896
// cycles. The driver mixes a frame's samples at each call of its play routine.
struct MixerRate
{
    uint16_t rate = 0;
    uint16_t period = 0;
};
constexpr int kMixerRates = 13;
constexpr uint32_t kFrameCycles = 280896;

// Returns the mixer's rate for a song's rate: the lowest of the driver's rates that isn't below it, or the highest.
// `build` gives the table of rates, NewestBuild()'s where it's null.
MixerRate MixerRateFor(uint16_t rate, const Build* build = nullptr);

// Returns the samples that the driver mixes a frame at `rate`.
uint32_t FrameSamples(const MixerRate& rate);

} // namespace agblib::gax
