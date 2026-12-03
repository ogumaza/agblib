// SPDX-License-Identifier: MIT

#include "classic_nes/extra_channel.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>

#include "xsflib/bytes.h"

#include "agblib/agb/gba.h"

namespace agblib::classic_nes::internal
{
namespace
{

// The channel's registers that the emulator uses: the volume, and the frequency in two bytes.
constexpr uint16_t kWavetableEnd = 0x4080;
constexpr uint16_t kVolume = 0x4080;
constexpr uint16_t kFrequencyLow = 0x4082;
constexpr uint16_t kFrequencyHigh = 0x4083;
constexpr uint8_t kStopVolume = 0x80;
constexpr uint8_t kStopFrequency = 0x80;

// The bank starts with a row of 16 offsets of lists for each byte of the wavetable, by the low bits of the frequency's
// high byte. 0 is no list. An entry of a list has two words, and a third with some flags: the offset of the clip from
// the entry, then the frequency's low byte in the top byte, the flags, and the clip's size in units of 16 bytes.
constexpr uint32_t kRowSize = 0x40;
constexpr uint32_t kWordSize = 4;
constexpr uint32_t kEntrySize = 8;
constexpr uint8_t kRowMask = 0x0F;
constexpr uint32_t kLastEntry = 0x00010000;
constexpr uint32_t kLastVolume = 0x00400000; // the third word's second byte is the volume before the last write
constexpr uint32_t kHasVolume = 0x00800000;  // the third word's first byte is the volume
constexpr uint32_t kThirdWord = 0x00FA0000;
constexpr uint32_t kSizeMask = 0x0000FFFF;

// The CPU's cycles of a sample at 32,768 Hz, and of a frame. A byte of a clip is a sample.
constexpr auto kCyclesPerSample = static_cast<uint32_t>(agb::kSecondCycles / 32768);
constexpr uint32_t kCyclesPerUnit = 16 * kCyclesPerSample;
constexpr auto kCyclesPerTick = static_cast<uint32_t>(agb::kFrameCycles);

} // namespace

ExtraChannel::ExtraChannel(std::span<const uint8_t> clips) : clips_(clips)
{
}

void ExtraChannel::Write(uint16_t address, uint8_t value)
{
    if (address >= kExtraStart && address < kWavetableEnd)
    {
        wave_ = value;
        return;
    }

    switch (address)
    {
    case kVolume:
        last_volume_ = volume_;
        volume_ = value;
        if (value == kStopVolume)
        {
            left_ = 0;
        }
        else
        {
            Find();
        }

        break;

    case kFrequencyLow:
        low_ = value;
        break;

    case kFrequencyHigh:
        high_ = value;
        if (value & kStopFrequency)
        {
            left_ = 0;
        }

        break;

    default:
        break;
    }
}

void ExtraChannel::Tick()
{
    if (found_ != 0)
    {
        left_ = found_;
        found_ = 0;
    }

    sounds_ = left_ != 0;
    left_ -= std::min(left_, kCyclesPerTick);
}

bool ExtraChannel::Sounds() const
{
    return sounds_;
}

void ExtraChannel::Find()
{
    if ((low_ | high_) == 0 || (high_ & kStopFrequency))
    {
        left_ = 0;
        return;
    }

    uint32_t entry = Word(wave_ * kRowSize + (high_ & kRowMask) * kWordSize);
    if (entry == 0)
    {
        return;
    }

    for (;;)
    {
        const uint32_t flags = Word(entry + kWordSize);
        if (flags >> 24 == low_ && Matches(entry, flags))
        {
            found_ = (flags & kSizeMask) * kCyclesPerUnit;
            return;
        }

        if (flags & kLastEntry)
        {
            return;
        }

        entry += kEntrySize + (flags & kThirdWord ? kWordSize : 0);
    }
}

bool ExtraChannel::Matches(uint32_t entry, uint32_t flags) const
{
    // Some clips are in the bank ten times, in entries that a counter of the emulator's frames selects. The lookup here
    // has the first of them. All ten are as long.
    if (!(flags & kHasVolume))
    {
        return true;
    }

    const uint32_t volumes = Word(entry + kEntrySize);

    return (volumes & 0xFF) == volume_ && (!(flags & kLastVolume) || (volumes >> 8 & 0xFF) == last_volume_);
}

uint32_t ExtraChannel::Word(uint32_t offset) const
{
    const std::optional<uint32_t> word = xsflib::Le32At(clips_, 0, offset);
    if (!word)
    {
        throw std::runtime_error("a lookup goes past the bank of the Disk System's clips");
    }

    return *word;
}

} // namespace agblib::classic_nes::internal
