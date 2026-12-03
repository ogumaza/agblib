// SPDX-License-Identifier: MIT

// What the NES's APU keeps that decides whether its channels sound and what a program reads at $4015: the length
// counters, the envelopes, the sweeps, the triangle's linear counter and the DMC's bytes. It makes no samples. The
// frame counter runs a tick's clocks together after the tick's writes: 4 of the envelopes and the linear counter, and 2
// of the length counters and the sweeps.
//
// It follows the description of the APU in the NESdev wiki.

#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace agblib::classic_nes::internal
{

class Apu
{
public:
    void Write(uint16_t address, uint8_t value);

    // $4015: a bit for each channel that its length counter or its bytes keep on.
    uint8_t Status() const;

    // What Status() depends on from here on, as bytes: the length counters, the DMC's bytes, and what loads, counts and
    // stops them.
    std::vector<uint8_t> StatusState() const;

    // Runs a tick's clocks, after its writes.
    void Tick();

    // Whether a channel sounded in the tick that ran last.
    bool Sounds() const;

private:
    // The envelope of a pulse channel or the noise.
    struct Envelope
    {
        void Clock();
        uint8_t Volume() const;

        uint8_t control = 0; // the channel's first register: the length counter's halt, the constant volume, the level
        bool start = false;
        uint8_t divider = 0;
        uint8_t decay = 0;
    };

    struct Pulse
    {
        bool Sounds() const;
        int SweepTarget() const;
        void ClockSweep();

        Envelope envelope;
        bool first = false; // pulse 1, whose sweep subtracts one more
        uint8_t sweep = 0;
        bool sweep_reload = false;
        uint8_t sweep_divider = 0;
        uint16_t period = 0;
        uint8_t length = 0;
    };

    void ClockQuarter();
    void ClockHalf();
    bool SoundsNow() const;

    std::array<Pulse, 2> pulses_ = {{{.first = true}, {}}};

    uint8_t triangle_control_ = 0;
    uint16_t triangle_period_ = 0;
    uint8_t triangle_length_ = 0;
    uint8_t linear_ = 0;
    bool linear_reload_ = false;

    Envelope noise_;
    uint8_t noise_length_ = 0;

    uint8_t dmc_control_ = 0;
    uint8_t dmc_length_ = 0;
    uint32_t dmc_bytes_ = 0;
    uint32_t dmc_cycles_ = 0; // since the byte that plays started, or 0 without one

    uint8_t enabled_ = 0;
    bool sounds_ = false;
};

} // namespace agblib::classic_nes::internal
