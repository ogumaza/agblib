// SPDX-License-Identifier: MIT

// The sound channel of the Disk System as the emulator of the Classic NES Series has it. The emulator has no synthesis.
// A write of the channel's volume starts a recorded clip of the cartridge, which the emulator looks up by the last byte
// of the wavetable, the frequency and the volume. The clip plays once on FIFO B, at 32,768 Hz. The channel only finds
// out how long it sounds. The facts come from the emulator's code (by disassembly).

#pragma once

#include <cstdint>
#include <span>

namespace agblib::classic_nes::internal
{

// The registers of the channel, with its wavetable.
constexpr uint16_t kExtraStart = 0x4040;
constexpr uint16_t kExtraEnd = 0x408A;

class ExtraChannel
{
public:
    // A channel with the bank `clips`, which it keeps a view of.
    explicit ExtraChannel(std::span<const uint8_t> clips);

    // A write to a register. Throws std::runtime_error when a lookup goes past the bank.
    void Write(uint16_t address, uint8_t value);

    // Runs one tick. The emulator's mixer starts the last clip that a write found.
    void Tick();

    // Whether a clip sounds in the tick that ran last.
    bool Sounds() const;

private:
    // Looks up the clip of the registers. Without one, the clip that plays goes on.
    void Find();

    // Whether the entry at `entry` of a list, whose second word is `flags`, is the one of the registers' volumes.
    bool Matches(uint32_t entry, uint32_t flags) const;

    // The word at `offset` of the bank.
    uint32_t Word(uint32_t offset) const;

    std::span<const uint8_t> clips_;
    uint8_t wave_ = 0; // the last byte written to the wavetable
    uint8_t low_ = 0;  // the frequency, in two bytes
    uint8_t high_ = 0;
    uint8_t volume_ = 0;
    uint8_t last_volume_ = 0; // the volume before the last write
    uint32_t found_ = 0;      // the cycles of the clip that the mixer starts next, or 0
    uint32_t left_ = 0;       // the cycles that are left of the clip that plays
    bool sounds_ = false;
};

} // namespace agblib::classic_nes::internal
