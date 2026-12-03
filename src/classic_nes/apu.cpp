// SPDX-License-Identifier: MIT

#include "classic_nes/apu.h"

#include <array>
#include <cstdint>
#include <vector>

#include "xsflib/bytes.h"

namespace agblib::classic_nes::internal
{
namespace
{

// The length that a channel's last register gives its length counter, by its top 5 bits.
constexpr std::array<uint8_t, 32> kLengths = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                              12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};

// The CPU cycles of a bit of the DMC's samples, by the rate, on an NTSC console.
constexpr std::array<uint32_t, 16> kDmcPeriods = {428, 380, 340, 320, 286, 254, 226, 214,
                                                  190, 160, 142, 128, 106, 84,  72,  54};

// The CPU cycles of a frame of an NTSC console, rounded down.
constexpr uint32_t kFrameCycles = 29780;

constexpr uint8_t kHalt = 0x20; // of a channel's first register: the length counter stops, and the envelope loops
constexpr uint8_t kConstantVolume = 0x10;
constexpr uint8_t kTriangleHalt = 0x80;
constexpr uint8_t kDmcLoop = 0x40;
constexpr uint8_t kDmcEnabled = 0x10;

constexpr uint16_t WithLow(uint16_t period, uint8_t value)
{
    return static_cast<uint16_t>((period & 0x700) | value);
}

constexpr uint16_t WithHigh(uint16_t period, uint8_t value)
{
    return static_cast<uint16_t>((period & 0xFF) | (value & 7) << 8);
}

void ClockLength(uint8_t& length, bool halt)
{
    if (length != 0 && !halt)
    {
        length--;
    }
}

} // namespace

void Apu::Envelope::Clock()
{
    if (start)
    {
        start = false;
        decay = 15;
        divider = control & 0xF;
        return;
    }

    if (divider != 0)
    {
        divider--;
        return;
    }

    divider = control & 0xF;
    if (decay != 0)
    {
        decay--;
    }
    else if (control & kHalt)
    {
        decay = 15;
    }
}

uint8_t Apu::Envelope::Volume() const
{
    if (control & kConstantVolume)
    {
        return control & 0xF;
    }

    return decay;
}

int Apu::Pulse::SweepTarget() const
{
    const int change = period >> (sweep & 7);
    if (!(sweep & 8))
    {
        return period + change;
    }

    return period - change - (first ? 1 : 0);
}

bool Apu::Pulse::Sounds() const
{
    // The sweep silences the channel where its target is too high, whether or not the sweep is on.
    return length != 0 && envelope.Volume() != 0 && period >= 8 && SweepTarget() <= 0x7FF;
}

void Apu::Pulse::ClockSweep()
{
    if (sweep_divider == 0 && (sweep & 0x80) && (sweep & 7) && period >= 8 && SweepTarget() <= 0x7FF)
    {
        const int target = SweepTarget();
        period = static_cast<uint16_t>(target < 0 ? 0 : target);
    }

    if (sweep_divider == 0 || sweep_reload)
    {
        sweep_divider = (sweep >> 4) & 7;
        sweep_reload = false;
    }
    else
    {
        sweep_divider--;
    }
}

void Apu::Write(uint16_t address, uint8_t value)
{
    const uint8_t length = kLengths[value >> 3];
    Pulse& pulse = pulses_[(address >> 2) & 1];
    switch (address)
    {
    case 0x4000:
    case 0x4004:
        pulse.envelope.control = value;
        break;

    case 0x4001:
    case 0x4005:
        pulse.sweep = value;
        pulse.sweep_reload = true;
        break;

    case 0x4002:
    case 0x4006:
        pulse.period = WithLow(pulse.period, value);
        break;

    case 0x4003:
    case 0x4007:
        pulse.period = WithHigh(pulse.period, value);
        pulse.envelope.start = true;
        if (enabled_ & (address == 0x4003 ? 1 : 2))
        {
            pulse.length = length;
        }

        break;

    case 0x4008:
        triangle_control_ = value;
        break;

    case 0x400A:
        triangle_period_ = WithLow(triangle_period_, value);
        break;

    case 0x400B:
        triangle_period_ = WithHigh(triangle_period_, value);
        linear_reload_ = true;
        if (enabled_ & 4)
        {
            triangle_length_ = length;
        }

        break;

    case 0x400C:
        noise_.control = value;
        break;

    case 0x400F:
        noise_.start = true;
        if (enabled_ & 8)
        {
            noise_length_ = length;
        }

        break;

    case 0x4010:
        dmc_control_ = value;
        break;

    case 0x4013:
        dmc_length_ = value;
        break;

    case 0x4015:
        enabled_ = value;
        pulses_[0].length = value & 1 ? pulses_[0].length : uint8_t{0};
        pulses_[1].length = value & 2 ? pulses_[1].length : uint8_t{0};
        triangle_length_ = value & 4 ? triangle_length_ : uint8_t{0};
        noise_length_ = value & 8 ? noise_length_ : uint8_t{0};
        if (!(value & kDmcEnabled))
        {
            dmc_bytes_ = 0;
            dmc_cycles_ = 0;
        }
        else if (dmc_bytes_ == 0)
        {
            dmc_bytes_ = 16u * dmc_length_ + 1;
        }

        break;

    default:
        break;
    }
}

uint8_t Apu::Status() const
{
    return static_cast<uint8_t>((pulses_[0].length ? 1 : 0) | (pulses_[1].length ? 2 : 0) | (triangle_length_ ? 4 : 0) |
                                (noise_length_ ? 8 : 0) | (dmc_bytes_ ? kDmcEnabled : 0));
}

std::vector<uint8_t> Apu::StatusState() const
{
    std::vector<uint8_t> state = {enabled_,      triangle_control_, triangle_length_, noise_.control,
                                  noise_length_, dmc_control_,      dmc_length_};
    for (const Pulse& pulse : pulses_)
    {
        state.push_back(pulse.envelope.control);
        state.push_back(pulse.length);
    }

    xsflib::AppendLe32(state, dmc_bytes_);
    xsflib::AppendLe32(state, dmc_cycles_);

    return state;
}

void Apu::ClockQuarter()
{
    pulses_[0].envelope.Clock();
    pulses_[1].envelope.Clock();
    noise_.Clock();

    if (linear_reload_)
    {
        linear_ = triangle_control_ & 0x7F;
    }
    else if (linear_ != 0)
    {
        linear_--;
    }

    if (!(triangle_control_ & kTriangleHalt))
    {
        linear_reload_ = false;
    }
}

void Apu::ClockHalf()
{
    for (Pulse& pulse : pulses_)
    {
        ClockLength(pulse.length, pulse.envelope.control & kHalt);
        pulse.ClockSweep();
    }

    ClockLength(triangle_length_, triangle_control_ & kTriangleHalt);
    ClockLength(noise_length_, noise_.control & kHalt);
}

bool Apu::SoundsNow() const
{
    // The triangle holds its level at the periods under 2, above what can be heard.
    const bool triangle = triangle_length_ != 0 && linear_ != 0 && triangle_period_ >= 2;
    const bool noise = noise_length_ != 0 && noise_.Volume() != 0;

    return pulses_[0].Sounds() || pulses_[1].Sounds() || triangle || noise || dmc_bytes_ != 0;
}

void Apu::Tick()
{
    sounds_ = false;
    for (int quarter = 0; quarter < 4; quarter++)
    {
        ClockQuarter();
        sounds_ = sounds_ || SoundsNow();
        if (quarter % 2 == 1)
        {
            ClockHalf();
        }
    }

    if (dmc_bytes_ == 0)
    {
        return;
    }

    const uint32_t byte_cycles = 8 * kDmcPeriods[dmc_control_ & 0xF];
    dmc_cycles_ += kFrameCycles;
    while (dmc_bytes_ != 0 && dmc_cycles_ >= byte_cycles)
    {
        dmc_cycles_ -= byte_cycles;
        dmc_bytes_--;
        if (dmc_bytes_ == 0 && (dmc_control_ & kDmcLoop))
        {
            dmc_bytes_ = 16u * dmc_length_ + 1;
        }
    }

    if (dmc_bytes_ == 0)
    {
        dmc_cycles_ = 0;
    }
}

bool Apu::Sounds() const
{
    return sounds_;
}

} // namespace agblib::classic_nes::internal
