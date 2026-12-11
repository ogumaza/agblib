// SPDX-License-Identifier: MIT

#include "agblib/gax/song.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"

namespace agblib::gax
{

using agblib::agb::Hex;

namespace
{

// The instruments of the later layout, and of the earlier one.
constexpr InstrumentLayout kLaterInstruments;
constexpr InstrumentLayout kEarlierInstruments = {
    .envelope = 0x7C,
    .perf_speed = 0x84,
    .perf_rows = 0x85,
    .perf_list = 0x88,
    .settings = 0x0C,
    .settings_size = 28,
    .size = 0x8C,
    .fine_tune = 0x1A,
    .modulate = 0x00,
    .ping_pong = 0x01,
    .window_frames = 0x18,
    .signed_window_step = true,
};

// The steps that a run of empty steps with a count of 0 covers: the driver counts down from the byte below 0.
constexpr uint32_t kLongestRest = 256;

std::string StepText(const Step& step)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%02X %02X %X%02X", unsigned(step.note), unsigned(step.instrument),
                  unsigned(step.effect & 0xF), unsigned(step.operand));

    return text;
}

} // namespace

Order ReadOrder(const Rom& rom, uint32_t table, uint32_t place)
{
    const uint32_t entry = table + place * kOrderSize;

    return {rom.U16(entry), rom.S8(entry + 2)};
}

bool DecodePattern(const Rom& rom, uint32_t address, uint32_t count, std::vector<Step>& steps)
{
    steps.clear();
    if (!rom.Contains(address))
    {
        return false;
    }

    // An empty pattern is its first byte alone.
    if (rom.U8(address) != 0)
    {
        steps.assign(count, Step{});
        return true;
    }

    uint32_t at = address + 1;
    while (steps.size() < count)
    {
        if (!rom.Contains(at, 4))
        {
            return false;
        }

        const uint8_t first = rom.U8(at);
        if (first == kStepRest)
        {
            const uint32_t run = rom.U8(at + 1) != 0 ? rom.U8(at + 1) : kLongestRest;
            steps.resize(std::min<size_t>(count, steps.size() + run));
            at += 2;
        }
        else if (first == kStepEmpty)
        {
            steps.push_back({});
            at += 1;
        }
        else if ((first & kStepShort) != 0 && (first & 0x7F) <= kLastShortNote)
        {
            steps.push_back({uint8_t(first & 0x7F), rom.U8(at + 1), 0, 0});
            at += 2;
        }
        else if ((first & kStepShort) != 0)
        {
            steps.push_back({kNoNote, 0, rom.U8(at + 1), rom.U8(at + 2)});
            at += 3;
        }
        else
        {
            steps.push_back({first, rom.U8(at + 1), rom.U8(at + 2), rom.U8(at + 3)});
            at += 4;
        }
    }

    return true;
}

const InstrumentLayout& InstrumentLayoutOf(Layout layout)
{
    return layout == Layout::kHandlers ? kEarlierInstruments : kLaterInstruments;
}

bool ReadInstrument(const Rom& rom, uint32_t instruments, uint32_t number, Instrument& instrument, Layout layout)
{
    instrument = {};
    const InstrumentLayout& at = InstrumentLayoutOf(layout);
    const uint32_t address = rom.U32(instruments + number * 4);
    if (!rom.Contains(instruments + number * 4, 4) || !rom.Contains(address, at.size))
    {
        return false;
    }

    instrument.address = address;
    instrument.empty = rom.U8(address + kInstrumentEmpty) != 0;
    if (instrument.empty)
    {
        return true;
    }

    // The header.
    for (int slot = 0; slot < kWaveSlots; ++slot)
    {
        instrument.waves[size_t(slot)] = rom.U8(address + kInstrumentWaves + uint32_t(slot));
    }

    instrument.vibrato_wait = rom.U8(address + kInstrumentVibratoWait);
    instrument.vibrato_depth = rom.U8(address + kInstrumentVibratoDepth);
    instrument.vibrato_speed = rom.U8(address + kInstrumentVibratoSpeed);
    instrument.perf_speed = rom.U8(address + at.perf_speed);

    // The envelope.
    const uint32_t envelope = rom.U32(address + at.envelope);
    const uint32_t points = rom.U8(envelope + kEnvelopeCount);
    if (!rom.Contains(envelope, kEnvelopePoints + points * kEnvelopePointSize))
    {
        return false;
    }

    instrument.envelope.sustain = rom.U8(envelope + kEnvelopeSustain);
    instrument.envelope.loop_start = rom.U8(envelope + kEnvelopeLoopStart);
    instrument.envelope.loop_end = rom.U8(envelope + kEnvelopeLoopEnd);
    for (uint32_t i = 0; i < points; ++i)
    {
        const uint32_t point = envelope + kEnvelopePoints + i * kEnvelopePointSize;
        instrument.envelope.points.push_back(
            {rom.U16(point + kPointFrame), int16_t(rom.U16(point + kPointSlope)), rom.U8(point + kPointLevel)});
    }

    // The performance list.
    const uint32_t list = rom.U32(address + at.perf_list);
    const uint32_t rows = rom.U8(address + at.perf_rows);
    if (rows != 0 && !rom.Contains(list, rows * kPerfRowSize))
    {
        return false;
    }

    for (uint32_t i = 0; i < rows; ++i)
    {
        const uint32_t row = list + i * kPerfRowSize;
        PerfRow read;
        read.note = rom.U8(row + kPerfRowNote);
        read.fixed = rom.U8(row + kPerfRowFixed) != 0;
        read.wave_slot = rom.U8(row + kPerfRowWave);
        for (uint32_t column = 0; column < 2; ++column)
        {
            read.operand[column] = rom.U8(row + kPerfRowEffects + column * 2);
            read.effect[column] = rom.U8(row + kPerfRowEffects + column * 2 + 1);
        }

        instrument.perf.push_back(read);
    }

    // The settings of the waves. The driver reads a slot's settings wherever a row names the slot.
    for (int slot = 0; slot < kWaveSlots; ++slot)
    {
        instrument.settings[size_t(slot)] = ReadWaveSettings(rom, address, uint32_t(slot), layout);
    }

    return true;
}

WaveSettings ReadWaveSettings(const Rom& rom, uint32_t instrument, uint32_t slot, Layout layout)
{
    const InstrumentLayout& at = InstrumentLayoutOf(layout);
    const uint32_t settings = instrument + at.settings + slot * at.settings_size;
    WaveSettings read;
    read.fine_tune = int16_t(rom.U16(settings + at.fine_tune));
    read.modulate = rom.U8(settings + at.modulate) != 0;
    read.ping_pong = rom.U8(settings + at.ping_pong) != 0;
    read.start = rom.U32(settings + at.start);
    read.loop_start = rom.U32(settings + at.loop_start);
    read.loop_end = rom.U32(settings + at.loop_end);
    read.window = rom.S32(settings + at.window);
    read.window_step = at.signed_window_step ? rom.S32(settings + at.window_step) : rom.U16(settings + at.window_step);
    read.window_frames = rom.U16(settings + at.window_frames);

    return read;
}

Wave ReadWave(const Rom& rom, uint32_t waves, uint32_t number)
{
    const uint32_t entry = waves + number * kWaveEntrySize;

    return {rom.U32(entry), rom.U32(entry + 4)};
}

std::string DescribeSong(const Rom& rom, const Song& song)
{
    std::string text = "Song at " + Hex(song.address) + ": \"" + song.title + "\" by " + song.author + "\n";
    text += std::to_string(song.channels) + " channels, " + std::to_string(song.length) + " patterns of " +
            std::to_string(song.steps) + " steps, restart " + std::to_string(song.restart) + ", volume " +
            std::to_string(song.volume) + ", " + std::to_string(song.rate) + " Hz\n";

    // The pattern tables, and the patterns that they name.
    std::set<uint16_t> patterns;
    for (uint32_t channel = 0; channel < song.tables.size(); ++channel)
    {
        text += "Channel " + std::to_string(channel) + ":";
        for (uint32_t place = 0; place < song.length; ++place)
        {
            const Order order = ReadOrder(rom, song.tables[channel], place);
            patterns.insert(order.pattern);
            text += " " + Hex(order.pattern).substr(6) +
                    (order.transpose != 0 ? "+" + std::to_string(order.transpose) : "");
        }

        text += "\n";
    }

    for (const uint16_t pattern : patterns)
    {
        std::vector<Step> steps;
        if (!DecodePattern(rom, song.patterns + pattern, song.steps, steps))
        {
            continue;
        }

        text += "Pattern " + Hex(pattern).substr(6) + ":\n";
        for (const Step& step : steps)
        {
            text += "  " + StepText(step) + "\n";
        }
    }

    return text;
}

} // namespace agblib::gax
