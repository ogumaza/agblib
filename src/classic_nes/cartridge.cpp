// SPDX-License-Identifier: MIT

#include "classic_nes/cartridge.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace agblib::classic_nes::internal
{
namespace
{

constexpr uint32_t kBankSize = 0x4000;
constexpr uint32_t kMaxPrgSize = 0x40000;

// The address from which the second bank is.
constexpr uint16_t kHighBank = 0xC000;

} // namespace

void Mmc1::Write(uint16_t address, uint8_t value)
{
    if (value & 0x80)
    {
        shift_ = 0;
        count_ = 0;
        registers_[0] |= kFixLastBank;
        return;
    }

    shift_ = static_cast<uint8_t>(shift_ | (value & 1) << count_);
    count_++;
    if (count_ == kBits)
    {
        registers_[(address >> 13) & 3] = shift_;
        shift_ = 0;
        count_ = 0;
    }
}

uint32_t Mmc1::BankAt(uint16_t address, uint32_t banks) const
{
    const bool high = address >= kHighBank;
    const uint32_t bank = registers_[kPrgRegister] & 0xF;
    switch ((registers_[0] >> 2) & 3)
    {
    case 2: // the first bank at $8000
        return (high ? bank : 0) % banks;

    case 3: // the last bank at $C000
        return high ? banks - 1 : bank % banks;

    default: // both banks together
        return ((bank & ~1u) + (high ? 1 : 0)) % banks;
    }
}

std::array<uint8_t, 6> Mmc1::State() const
{
    return {registers_[0], registers_[1], registers_[2], registers_[3], shift_, count_};
}

Cartridge::Cartridge(std::span<const uint8_t> prg, uint8_t power_on_ram)
    : Machine(power_on_ram), prg_(prg.begin(), prg.end())
{
    if (prg.empty() || prg.size() > kMaxPrgSize || prg.size() % kBankSize != 0)
    {
        throw std::invalid_argument("the NES program isn't a whole number of banks of MMC1");
    }
}

void Cartridge::PowerOn()
{
    Cpu().Reset();
}

uint8_t Cartridge::ReadBoard(uint16_t address)
{
    if (address >= kRomStart)
    {
        const uint32_t banks = static_cast<uint32_t>(prg_.size()) / kBankSize;
        return prg_[mapper_.BankAt(address, banks) * kBankSize + address % kBankSize];
    }

    return address >= kRamStart ? ram_[address - kRamStart] : uint8_t{0};
}

void Cartridge::WriteBoard(uint16_t address, uint8_t value)
{
    if (address >= kRomStart)
    {
        mapper_.Write(address, value);
    }
    else if (address >= kRamStart)
    {
        const size_t offset = address - kRamStart;
        ram_[offset] = value;
        written_ = std::max(written_, offset + 1);
    }
}

std::vector<uint8_t> Cartridge::BoardState() const
{
    const auto mapper = mapper_.State();
    std::vector<uint8_t> state(mapper.begin(), mapper.end());
    state.insert(state.end(), ram_.begin(), ram_.begin() + static_cast<ptrdiff_t>(written_));

    return state;
}

} // namespace agblib::classic_nes::internal
