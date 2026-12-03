// SPDX-License-Identifier: MIT

// The NES with a cartridge of the mapper MMC1, for the games whose NES program is a cartridge's.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "classic_nes/machine.h"

namespace agblib::classic_nes::internal
{

// The mapper MMC1: a register takes 5 writes of one bit, the lowest first, at any address of its 8 KiB. A write with
// bit 7 set starts again and fixes the last bank at $C000. By the NESdev wiki.
class Mmc1
{
public:
    void Write(uint16_t address, uint8_t value);

    // The bank at `address`, $8000 or above, of `banks` banks.
    uint32_t BankAt(uint16_t address, uint32_t banks) const;

    // The state, as bytes.
    std::array<uint8_t, 6> State() const;

private:
    static constexpr uint8_t kFixLastBank = 0x0C;
    static constexpr uint8_t kBits = 5;
    static constexpr size_t kPrgRegister = 3;

    std::array<uint8_t, 4> registers_ = {kFixLastBank, 0, 0, 0};
    uint8_t shift_ = 0;
    uint8_t count_ = 0;
};

class Cartridge final : public Machine
{
public:
    // A cartridge with the program `prg`, a whole number of 16 KiB banks. Throws std::invalid_argument for a size that
    // the mapper doesn't have.
    Cartridge(std::span<const uint8_t> prg, uint8_t power_on_ram);

protected:
    void PowerOn() override;
    uint8_t ReadBoard(uint16_t address) override;
    void WriteBoard(uint16_t address, uint8_t value) override;
    std::vector<uint8_t> BoardState() const override;

private:
    static constexpr uint16_t kRamStart = 0x6000;
    static constexpr uint16_t kRomStart = 0x8000;

    std::vector<uint8_t> prg_;
    std::array<uint8_t, kRomStart - kRamStart> ram_ = {};
    size_t written_ = 0; // up to the last written byte of the RAM
    Mmc1 mapper_;
};

} // namespace agblib::classic_nes::internal
