// SPDX-License-Identifier: MIT

// What the files of the model of the GBA's sound hardware share: the registers' offsets and bits, and the timers'
// periods and steps. apu.cpp and apu_output.cpp build as one translation
// unit, in that order. The definitions keep internal linkage. The functions then compile as they did in one file.

#pragma once

#include <cstdint>

#include "agblib/agb/apu.h"
#include "agblib/agb/gba.h"
#include "agblib/agb/noise.h"

namespace agblib::agb
{
namespace
{

// The registers' offsets from kRegSound1CntL.
constexpr uint32_t kNr10 = 0x00;
constexpr uint32_t kNr11 = 0x02;
constexpr uint32_t kNr12 = 0x03;
constexpr uint32_t kNr13 = 0x04;
constexpr uint32_t kNr14 = 0x05;
constexpr uint32_t kNr21 = 0x08;
constexpr uint32_t kNr22 = 0x09;
constexpr uint32_t kNr23 = 0x0C;
constexpr uint32_t kNr24 = 0x0D;
constexpr uint32_t kNr30 = 0x10;
constexpr uint32_t kNr31 = 0x12;
constexpr uint32_t kNr32 = 0x13;
constexpr uint32_t kNr33 = 0x14;
constexpr uint32_t kNr34 = 0x15;
constexpr uint32_t kNr41 = 0x18;
constexpr uint32_t kNr42 = 0x19;
constexpr uint32_t kNr43 = 0x1C;
constexpr uint32_t kNr44 = 0x1D;
constexpr uint32_t kNr50 = 0x20;
constexpr uint32_t kNr51 = 0x21;
constexpr uint32_t kSoundCntH = 0x22;
constexpr uint32_t kSoundCntX = 0x24;
constexpr uint32_t kSoundBias = 0x28;
constexpr uint32_t kWaveRam = 0x30;

// The registers that turning the sound off clears: NR10 to NR51. The Game Boy clears the same registers.
constexpr uint32_t kPsgRegisters = 0x22;

// The bits of the frequency registers' high bytes.
constexpr uint8_t kLengthEnable = 0x40;
constexpr uint8_t kRestart = 0x80;

// SOUNDCNT_X's bit that turns the sound on.
constexpr uint8_t kMasterEnable = 0x80;

// The squares' duties, the first step in bit 7: 12.5%, 25%, 50% and 75%.
constexpr uint8_t kDuties[4] = {0x01, 0x81, 0x87, 0x7E};

// The cycles of a step of the squares' and the wave's timers, for each step of 2048 less the frequency.
constexpr uint32_t kSquareStepCycles = 16;
constexpr uint32_t kWaveStepCycles = 8;

uint32_t SquarePeriod(uint16_t frequency)
{
    return (2048u - frequency) * kSquareStepCycles;
}

uint32_t WavePeriod(uint16_t frequency)
{
    return (2048u - frequency) * kWaveStepCycles;
}

// The cycles of a step of the noise's clock at NR43 setting `nr43` (NoiseDivisor()).
uint32_t NoisePeriod(uint8_t nr43)
{
    return uint32_t(kSecondCycles / kNoiseClock) * NoiseDivisor(nr43);
}

// Returns the noise's LFSR `lfsr` after a step of its clock, and sets `carry` to the bit that the step shifts out. A
// carry XORs the taps of NR43 setting `nr43` into the LFSR: 0x60 for the 7-bit sequence (bit 3), else 0x6000.
uint16_t StepNoise(uint16_t lfsr, uint8_t nr43, bool& carry)
{
    carry = (lfsr & 1) != 0;
    const auto shifted = uint16_t(lfsr >> 1);
    return carry ? uint16_t(shifted ^ ((nr43 & 8) ? 0x60u : 0x6000u)) : shifted;
}

} // namespace
} // namespace agblib::agb
