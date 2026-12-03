// SPDX-License-Identifier: MIT

// What the tests of the Classic NES Series share.

#pragma once

#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace agblib::testing::classic_nes_tests
{

// Stores of a 6502 program: each address with its value.
using Stores = std::initializer_list<std::pair<uint16_t, uint8_t>>;

// Adds LDA #value, STA address for each pair to `code`.
inline void AppendStores(std::vector<uint8_t>& code, Stores stores)
{
    for (const auto& [address, value] : stores)
    {
        code.insert(code.end(), {0xA9, value, 0x8D, static_cast<uint8_t>(address), static_cast<uint8_t>(address >> 8)});
    }
}

// The code of `stores`, then LDA #$80, STA $2000, which turns the NMI on.
inline std::vector<uint8_t> StoresAndNmi(Stores stores)
{
    std::vector<uint8_t> code;
    AppendStores(code, stores);
    AppendStores(code, {{0x2000, 0x80}});

    return code;
}

} // namespace agblib::testing::classic_nes_tests
