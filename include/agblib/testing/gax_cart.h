// SPDX-License-Identifier: MIT

// A synthetic cartridge with songs of the GAX Sound Engine, for tests: the library's version text, a table of waves,
// instruments, patterns, pattern tables and song headers in either layout, and the table of the pitches' rates that
// the builds before 3.0 keep in the image. The offsets of the earlier layout's instruments and handlers are written
// here as numbers, from a reading of the code of the builds 2.01D and 2.11, and not taken from the library's readers.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/player.h"
#include "agblib/gax/song.h"
#include "agblib/testing/agb_cart.h"

namespace agblib::testing::gax_cart
{

using agblib::agb::Rom;
using agblib::gax::Instrument;
using agblib::gax::kHeaderChannels;
using agblib::gax::kHeaderFxChannels;
using agblib::gax::kHeaderFxRate;
using agblib::gax::kHeaderInstruments;
using agblib::gax::kHeaderLength;
using agblib::gax::kHeaderPatterns;
using agblib::gax::kHeaderRate;
using agblib::gax::kHeaderRestart;
using agblib::gax::kHeaderSteps;
using agblib::gax::kHeaderTables;
using agblib::gax::kHeaderVolume;
using agblib::gax::kHeaderWaves;
using agblib::gax::kInstrumentEmpty;
using agblib::gax::kInstrumentEnvelope;
using agblib::gax::kInstrumentPerfList;
using agblib::gax::kInstrumentPerfRows;
using agblib::gax::kInstrumentPerfSpeed;
using agblib::gax::kInstrumentSettings;
using agblib::gax::kInstrumentVibratoDepth;
using agblib::gax::kInstrumentVibratoSpeed;
using agblib::gax::kInstrumentVibratoWait;
using agblib::gax::kInstrumentWaves;
using agblib::gax::kOrderSize;
using agblib::gax::kSilentPoint;
using agblib::gax::kWaveEntrySize;
using agblib::gax::kWaveSettingsSize;
using agblib::gax::kWaveSlots;
using agblib::gax::Layout;
using agblib::gax::Order;
using agblib::gax::WaveSettings;
using agblib::testing::agb_files::CartImage;

// The cartridge's layout: the version text, the table of waves, the table of instruments, the waves' points, the
// instruments, the first song and the table of the pitches' rates. Each instrument takes kInstrumentSpace, with its
// envelope and its performance list behind its header. Each song takes kSongSpace: its patterns, its text and pattern
// tables, then its header, and in the earlier layout its handlers and list.
constexpr uint32_t kText = 0x08000200;
constexpr uint32_t kWaves = 0x08000400;
constexpr uint32_t kInstruments = 0x08000800;
constexpr uint32_t kPoints = 0x08001000;
constexpr uint32_t kInstrumentData = 0x08004000;
constexpr uint32_t kInstrumentSpace = 0x200;
constexpr uint32_t kEnvelopeOffset = 0x90;
constexpr uint32_t kPerfOffset = 0x100;
constexpr uint32_t kFirstSong = 0x08008000;
constexpr uint32_t kSongSpace = 0x2000;
constexpr uint32_t kSongTables = 0x1000;
constexpr uint32_t kSongHeader = 0x1800;
constexpr uint32_t kPitchTable = 0x0801C000;
constexpr size_t kCartSize = 0x20000;

// The points of each test wave, and the space between two waves.
constexpr uint32_t kWavePoints = 0x400;
constexpr uint32_t kWaveSpace = 0x800;

// The table of the silent points by megabyte, and the silent points that the mixer reads past the end of a wave
// without a loop, both behind the table of waves. The first entry of the table of waves points at one of them
// (gax::Silence). The points come before the waves, as in the games' data: the mixer reads on from their start.
constexpr uint32_t kSilenceTable = 0x08000500;
constexpr uint32_t kSilence = 0x08000600;
constexpr uint32_t kSilenceSize = 0x200;

// The mixer's rate of the test songs, and a frame's samples at it.
constexpr uint16_t kRate = 15769;
constexpr uint32_t kFrame = 264;

// The version text of the build 2.11, one of the builds before 3.0 that the player models. Its songs take the earlier
// layout, and its cartridges the table of the pitches' rates (Cart::PutPitchTable()).
constexpr char kEarlierVersion[] = "2.11 (Jan  4 2002)";

// A test song: its header's fields, each channel's pattern table, and the patterns' bytes by their offsets.
struct TestSong
{
    uint16_t steps = 8;
    uint16_t restart = 0;
    uint16_t volume = 0x100;
    uint16_t rate = kRate;
    std::string text = "\"Test\" \xA9 Nobody";
    std::vector<std::vector<Order>> tables;
    std::vector<std::pair<uint16_t, std::vector<uint8_t>>> patterns;
    // The echo: the channels that play into it, its taps' delays in milliseconds and levels in 16ths, and its buffer's
    // length in milliseconds, 0 for no echo. The earlier layout has no length: a first delay of 0 is no echo.
    uint32_t echo_channels = 0;
    std::array<uint32_t, agblib::gax::kEchoTaps> echo_delays = {};
    std::array<uint32_t, agblib::gax::kEchoTaps> echo_levels = {};
    uint32_t echo_length = 0;
};

// An instrument that plays wave `wave` at envelope level `level`, with a performance list of one row. The wave loops
// over all its points, or plays once.
inline Instrument OneRowInstrument(uint8_t wave, uint8_t level, bool loops)
{
    Instrument instrument;
    instrument.empty = false;
    instrument.waves = {wave, 0, 0, 0};
    instrument.perf_speed = 1;
    instrument.envelope.points = {{0, 0, level}};
    instrument.perf = {{2, false, 1, {}, {}}};
    instrument.settings[0].loop_end = loops ? kWavePoints : 0;

    return instrument;
}

// A song of 16 steps a pattern whose channels each play one pattern: channel c plays `patterns[c]`.
inline TestSong PatternSong(const std::vector<std::vector<uint8_t>>& patterns)
{
    TestSong song;
    song.steps = 16;
    for (size_t c = 0; c < patterns.size(); ++c)
    {
        song.tables.push_back({{uint16_t(c * 0x100), 0}});
        song.patterns.push_back({uint16_t(c * 0x100), patterns[c]});
    }

    return song;
}

// Gives the song's first channel the echo of the build 3.01, with a buffer of 2 ms and one tap of 1 ms at the level 8:
// 31 and 15 samples at 15769 Hz.
inline void SetShortEcho(TestSong& song)
{
    song.echo_channels = 1;
    song.echo_delays = {1, 0, 0};
    song.echo_levels = {8, 0, 0};
    song.echo_length = 2;
}

// A cartridge under construction.
class Cart
{
public:
    // Starts a cartridge of the library's build `version`, such as "3.05A (Aug 16 2004)", with `waves` waves of
    // kWavePoints points each, all 0. Wave 0 has no points: it points at the silent points as `silence` says.
    explicit Cart(const std::string& version = "3.05A (Aug 16 2004)", uint32_t waves = 4,
                  agblib::gax::Silence silence = agblib::gax::Silence::kByMegabyte)
        : image_(kCartSize)
    {
        const std::string text = std::string(agblib::gax::kVersionText) + version;
        image_.PutBytes(kText, std::vector<uint8_t>(text.begin(), text.end()));
        for (uint32_t wave = 1; wave <= waves; ++wave)
        {
            image_.Put32(kWaves + wave * kWaveEntrySize, WavePoints(wave));
            image_.Put32(kWaves + wave * kWaveEntrySize + 4, kWavePoints);
        }

        image_.PutBytes(kSilence, std::vector<uint8_t>(kSilenceSize, kSilentPoint));
        image_.Put32(kSilenceTable, kSilence);
        image_.Put32(kWaves, silence == agblib::gax::Silence::kFirstWave ? kSilence : kSilenceTable);
    }

    // Returns the address of the first point of wave `wave`.
    static uint32_t WavePoints(uint32_t wave)
    {
        return kPoints + (wave - 1) * kWaveSpace;
    }

    // Returns the address of the header of song `number`, from 0.
    static uint32_t SongAddress(uint32_t number)
    {
        return kFirstSong + number * kSongSpace + kSongHeader;
    }

    // Writes `points` at the start of wave `wave`, from 1.
    void PutPoints(uint32_t wave, const std::vector<uint8_t>& points)
    {
        image_.PutBytes(WavePoints(wave), points);
    }

    // Writes instrument `number`, from 1, in the songs' `layout`.
    void PutInstrument(uint32_t number, const Instrument& instrument, Layout layout = Layout::kHeader)
    {
        const uint32_t address = kInstrumentData + number * kInstrumentSpace;
        image_.Put32(kInstruments + number * 4, address);
        image_.Put8(address + kInstrumentEmpty, instrument.empty ? 1 : 0);
        for (uint32_t slot = 0; slot < uint32_t(kWaveSlots); ++slot)
        {
            image_.Put8(address + kInstrumentWaves + slot, instrument.waves[slot]);
        }

        image_.Put8(address + kInstrumentVibratoWait, instrument.vibrato_wait);
        image_.Put8(address + kInstrumentVibratoDepth, instrument.vibrato_depth);
        image_.Put8(address + kInstrumentVibratoSpeed, instrument.vibrato_speed);

        // The earlier layout has four slots of 28 bytes from 0x0C, then the envelope at 0x7C and the list's speed,
        // rows and address at 0x84, 0x85 and 0x88.
        const bool earlier = layout == Layout::kHandlers;
        for (uint32_t slot = 0; slot < uint32_t(kWaveSlots); ++slot)
        {
            if (earlier)
            {
                PutEarlierSettings(address + 0x0C + slot * 28, instrument.settings[slot]);
            }
            else
            {
                PutSettings(address + kInstrumentSettings + slot * kWaveSettingsSize, instrument.settings[slot]);
            }
        }

        image_.Put8(address + (earlier ? 0x84 : kInstrumentPerfSpeed), instrument.perf_speed);
        image_.Put8(address + (earlier ? 0x85 : kInstrumentPerfRows), uint8_t(instrument.perf.size()));
        image_.Put32(address + (earlier ? 0x7C : kInstrumentEnvelope), address + kEnvelopeOffset);
        image_.Put32(address + (earlier ? 0x88 : kInstrumentPerfList), address + kPerfOffset);

        // The envelope: the count and the three points' numbers, then 8 bytes a point.
        const uint32_t envelope = address + kEnvelopeOffset;
        image_.Put8(envelope, uint8_t(instrument.envelope.points.size()));
        image_.Put8(envelope + 1, instrument.envelope.sustain);
        image_.Put8(envelope + 2, instrument.envelope.loop_start);
        image_.Put8(envelope + 3, instrument.envelope.loop_end);
        for (uint32_t i = 0; i < instrument.envelope.points.size(); ++i)
        {
            const uint32_t point = envelope + 4 + i * 8;
            image_.Put16(point, instrument.envelope.points[i].frame);
            image_.Put16(point + 2, uint16_t(instrument.envelope.points[i].slope));
            image_.Put8(point + 4, instrument.envelope.points[i].level);
        }

        // The performance list: 8 bytes a row.
        for (uint32_t i = 0; i < instrument.perf.size(); ++i)
        {
            const uint32_t row = address + kPerfOffset + i * 8;
            image_.Put8(row, instrument.perf[i].note);
            image_.Put8(row + 1, instrument.perf[i].fixed ? 1 : 0);
            image_.Put8(row + 2, instrument.perf[i].wave_slot);
            for (uint32_t column = 0; column < 2; ++column)
            {
                image_.Put8(row + 4 + column * 2, instrument.perf[i].operand[column]);
                image_.Put8(row + 5 + column * 2, instrument.perf[i].effect[column]);
            }
        }
    }

    // Writes song `number`, from 0, in the layout of the builds from 3.0 on. Returns the header's address.
    uint32_t PutSong(uint32_t number, const TestSong& song)
    {
        const uint32_t header = PutSongData(number, song);
        image_.Put16(header + kHeaderFxRate, 0);
        image_.Put8(header + kHeaderFxChannels, 2);
        for (uint32_t channel = 0; channel < song.tables.size(); ++channel)
        {
            image_.Put32(header + kHeaderTables + channel * 4, TableAddress(number, channel));
        }

        image_.Put32(header + agblib::gax::kHeaderEchoChannels, song.echo_channels);
        image_.Put32(header + agblib::gax::kHeaderEchoLength, song.echo_length);
        for (uint32_t tap = 0; tap < agblib::gax::kEchoTaps; ++tap)
        {
            image_.Put32(header + agblib::gax::kHeaderEchoDelays + tap * 4, song.echo_delays[tap]);
            image_.Put32(header + agblib::gax::kHeaderEchoLevels + tap * 4, song.echo_levels[tap]);
        }

        return header;
    }

    // Writes song `number` in the layout of the builds before 3.0: the header, its handler, a handler for each
    // channel, the list of handlers, and the mixer's handler with the song's echo. `header_size` is the header's size
    // in the build. Returns the header's address.
    uint32_t PutHandlerSong(uint32_t number, const TestSong& song, uint32_t header_size = 0x1C)
    {
        constexpr uint32_t kHandlerSize = 0x1C;
        constexpr uint32_t kHandlerDependencies = 0x0C;
        constexpr uint32_t kHandlerData = 0x18;
        const uint32_t header = PutSongData(number, song);
        const uint32_t header_handler = header + header_size;
        const uint32_t channels = uint32_t(song.tables.size());
        image_.Put8(header + kHeaderRate + 2, 2);
        image_.Put32(header_handler + kHandlerData, header);

        // The channels' handlers, then the list: the count, the mixer's handler, the header's handler, the list of
        // other songs and the channels.
        const uint32_t list = header_handler + (channels + 1) * kHandlerSize;
        const uint32_t mixer_handler = list + 16 + channels * 4;
        image_.Put32(list, channels + 3);
        image_.Put32(list + 4, mixer_handler);
        image_.Put32(list + 8, header_handler);
        for (uint32_t channel = 0; channel < channels; ++channel)
        {
            const uint32_t handler = header_handler + (channel + 1) * kHandlerSize;
            image_.Put32(handler + kHandlerData, TableAddress(number, channel));
            image_.Put32(list + 16 + channel * 4, handler);
        }

        // The mixer depends on the channels. Its data: the channels that play into the echo, then each tap's delay and
        // level.
        const uint32_t mixer_data = mixer_handler + kHandlerSize;
        image_.Put32(mixer_handler + kHandlerDependencies, channels);
        image_.Put32(mixer_handler + kHandlerData, mixer_data);
        image_.Put32(mixer_data, song.echo_channels);
        for (uint32_t tap = 0; tap < agblib::gax::kEchoTaps; ++tap)
        {
            image_.Put32(mixer_data + 4 + tap * 8, song.echo_delays[tap]);
            image_.Put32(mixer_data + 8 + tap * 8, song.echo_levels[tap]);
        }

        return header;
    }

    // Writes the table of the pitches' rates of the builds before 3.0: the rates of gax::PitchRate() below the pitch
    // 0xD80, and those rates plus 1 from it on, as the bit that the doubling of the later builds drops.
    void PutPitchTable()
    {
        constexpr int kTablePitch = 0xC00;
        constexpr int kOddFrom = 0xD80;
        for (int pitch = 0; pitch <= int(agblib::gax::kTopUnsignedPitch); ++pitch)
        {
            uint32_t rate = 0;
            if (pitch >= kOddFrom)
            {
                rate = (agblib::gax::PitchRate(pitch - kOddFrom) << 1) + 1;
            }
            else
            {
                int index = pitch - kTablePitch;
                int octaves = 0;
                for (; index < 0; index += agblib::gax::kOctavePitches)
                {
                    ++octaves;
                }

                rate = agblib::gax::PitchRate(index) >> octaves;
            }

            image_.Put32(kPitchTable + uint32_t(pitch) * 4, rate);
        }
    }

    CartImage& Image()
    {
        return image_;
    }

    Rom ToRom() const
    {
        return image_.ToRom();
    }

private:
    static uint32_t TableAddress(uint32_t number, uint32_t channel)
    {
        return kFirstSong + number * kSongSpace + kSongTables + channel * 0x40;
    }

    void PutSettings(uint32_t address, const WaveSettings& settings)
    {
        image_.Put16(address, uint16_t(settings.fine_tune));
        image_.Put8(address + 2, settings.modulate ? 1 : 0);
        image_.Put8(address + 3, settings.ping_pong ? 1 : 0);
        image_.Put32(address + 4, settings.start);
        image_.Put32(address + 8, settings.loop_start);
        image_.Put32(address + 12, settings.loop_end);
        image_.Put32(address + 16, uint32_t(settings.window));
        image_.Put16(address + 20, uint16_t(settings.window_step));
        image_.Put16(address + 22, settings.window_frames);
    }

    // Writes what both layouts share: the patterns, the text, the pattern tables and the header's first fields.
    uint32_t PutSongData(uint32_t number, const TestSong& song)
    {
        const uint32_t base = kFirstSong + number * kSongSpace;
        const uint32_t header = base + kSongHeader;
        for (const auto& [offset, bytes] : song.patterns)
        {
            image_.PutBytes(base + offset, bytes);
        }

        // The text ends at the first table, padded to a word's end.
        const uint32_t text_size = (uint32_t(song.text.size()) + 3) & ~3u;
        image_.PutBytes(TableAddress(number, 0) - text_size, std::vector<uint8_t>(song.text.begin(), song.text.end()));
        for (uint32_t channel = 0; channel < song.tables.size(); ++channel)
        {
            for (uint32_t place = 0; place < song.tables[channel].size(); ++place)
            {
                const uint32_t entry = TableAddress(number, channel) + place * kOrderSize;
                image_.Put16(entry, song.tables[channel][place].pattern);
                image_.Put8(entry + 2, uint8_t(song.tables[channel][place].transpose));
            }
        }

        image_.Put16(header + kHeaderChannels, uint16_t(song.tables.size()));
        image_.Put16(header + kHeaderSteps, song.steps);
        image_.Put16(header + kHeaderLength, uint16_t(song.tables.empty() ? 0 : song.tables[0].size()));
        image_.Put16(header + kHeaderRestart, song.restart);
        image_.Put16(header + kHeaderVolume, song.volume);
        image_.Put32(header + kHeaderPatterns, base);
        image_.Put32(header + kHeaderInstruments, kInstruments);
        image_.Put32(header + kHeaderWaves, kWaves);
        image_.Put16(header + kHeaderRate, song.rate);

        return header;
    }

    // Writes a wave's settings in the earlier layout, 28 bytes.
    void PutEarlierSettings(uint32_t address, const WaveSettings& settings)
    {
        image_.Put8(address, settings.modulate ? 1 : 0);
        image_.Put8(address + 1, settings.ping_pong ? 1 : 0);
        image_.Put32(address + 4, settings.start);
        image_.Put32(address + 8, settings.loop_start);
        image_.Put32(address + 12, settings.loop_end);
        image_.Put32(address + 16, uint32_t(settings.window));
        image_.Put32(address + 20, uint32_t(settings.window_step));
        image_.Put16(address + 24, settings.window_frames);
        image_.Put16(address + 26, uint16_t(settings.fine_tune));
    }

    CartImage image_;
};

} // namespace agblib::testing::gax_cart
