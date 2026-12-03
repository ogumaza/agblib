// SPDX-License-Identifier: MIT

#include "agblib/classic_nes/player_patch.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "agblib/classic_nes/disk.h"
#include "agblib/classic_nes/program.h"

namespace agblib::classic_nes
{
namespace
{

uint8_t Low(uint16_t value)
{
    return static_cast<uint8_t>(value);
}

uint8_t High(uint16_t value)
{
    return static_cast<uint8_t>(value >> 8);
}

uint16_t DriverOf(const Game& game, const Request& request)
{
    return request.driver.value_or(game.driver);
}

std::vector<PatchBytes> CartridgePatchOf(const Game& game, const Request& request)
{
    // The last bank ends at the top of the NES's memory.
    const auto address_of = [&](uint16_t address)
    {
        return game.prg + game.prg_size - 0x10000 + address;
    };

    // LDA #value, STA variable
    std::vector<uint8_t> start = {0xA9, request.value, 0x8D, Low(request.address), High(request.address)};
    if (game.state_variable)
    {
        // LDA #state, STA state
        start.insert(start.end(), {0xA9, request.state, 0x8D, Low(*game.state_variable), High(*game.state_variable)});
    }

    // LDA #$A0, STA $2000: the NMI is on. BNE to itself: the wait
    start.insert(start.end(), {0xA9, 0xA0, 0x8D, 0x00, 0x20, 0xD0, 0xFE});

    const uint16_t driver = DriverOf(game, request);
    const std::vector<uint8_t> handler = {// LDA #bank, JSR switch_bank
                                          0xA9, game.driver_bank, 0x20, Low(game.switch_bank), High(game.switch_bank),
                                          // JSR driver, RTI
                                          0x20, Low(driver), High(driver), 0x40};

    return {{address_of(game.reset_end), start}, {address_of(game.nmi_handler), handler}};
}

std::vector<PatchBytes> DiskPatchOf(const Game& game, const Request& request)
{
    // The BIOS's routine that reads the two parameters after a call, and LoadFiles from its delays on. A is the count
    // of the delays.
    constexpr uint16_t kReadParameters = 0xE3E7;
    constexpr uint16_t kLoadFiles = 0xE207;

    if (request.address > 0xFF)
    {
        throw std::invalid_argument("the player of a disk stores requests in the zero page alone");
    }

    const DiskSystem& disk = *game.disk;
    const auto address_of = [&](uint16_t address)
    {
        return game.prg + disk.program_file + address - disk.program_address;
    };
    const DiskState& state = disk.states.at(request.state);
    const uint16_t files = state.files;

    // JSR load, with the disk's ID and the list of files as its parameters
    constexpr uint16_t kWaitOffset = 21;
    constexpr uint16_t kLoadOffset = 24;
    const auto wait = static_cast<uint16_t>(game.reset_end + kWaitOffset);
    const auto load = static_cast<uint16_t>(game.reset_end + kLoadOffset);
    std::vector<uint8_t> player = {0x20,       Low(load),  High(load), Low(disk.disk_id), High(disk.disk_id),
                                   Low(files), High(files)};

    // LDA #value, STA variable
    player.insert(player.end(), {0xA9, request.value, 0x85, Low(request.address)});

    // LDA #$40, STA $0100: the NMI's handler is the first one. LDA #$90, STA $2000: the NMI is on. JMP to itself
    player.insert(player.end(),
                  {0xA9, 0x40, 0x8D, 0x00, 0x01, 0xA9, 0x90, 0x8D, 0x00, 0x20, 0x4C, Low(wait), High(wait)});

    // The load: LoadFiles's code with one delay. LDA #0, STA $0E, LDA #$FF, JSR the parameters, LDA $0101, PHA, LDA #1
    player.insert(player.end(), {0xA9, 0x00, 0x85, 0x0E, 0xA9, 0xFF, 0x20, Low(kReadParameters), High(kReadParameters),
                                 0xAD, 0x01, 0x01, 0x48, 0xA9, 0x01, 0x4C, Low(kLoadFiles), High(kLoadFiles)});

    const uint16_t driver = DriverOf(game, request);

    return {{address_of(game.reset_end), player},
            {address_of(static_cast<uint16_t>(disk.driver_call + 1)), {Low(driver), High(driver)}},
            {address_of(static_cast<uint16_t>(disk.disk_id + kDiskIdSide)), {state.side}}};
}

} // namespace

std::vector<PatchBytes> PlayerPatchOf(const Game& game, const Request& request)
{
    return game.disk ? DiskPatchOf(game, request) : CartridgePatchOf(game, request);
}

std::vector<uint32_t> SongBytesOf(const Game& game)
{
    std::vector<std::vector<PatchBytes>> players;
    for (const Request& request : RequestsOf(game.requests))
    {
        players.push_back(PlayerPatchOf(game, request));
    }

    std::vector<uint32_t> addresses;
    if (players.empty())
    {
        return addresses;
    }

    for (size_t part = 0; part < players.front().size(); part++)
    {
        const PatchBytes& first = players.front()[part];
        for (size_t i = 0; i < first.bytes.size(); i++)
        {
            const auto differs = [&](const std::vector<PatchBytes>& player)
            {
                return player[part].bytes[i] != first.bytes[i];
            };
            if (std::any_of(players.begin(), players.end(), differs))
            {
                addresses.push_back(first.address + static_cast<uint32_t>(i));
            }
        }
    }

    return addresses;
}

std::vector<uint8_t> SongRecordOf(const Game& game, const Request& request, std::span<const uint32_t> song_bytes)
{
    const std::vector<PatchBytes> player = PlayerPatchOf(game, request);
    std::vector<uint8_t> record;
    for (const uint32_t address : song_bytes)
    {
        const auto part = std::find_if(player.begin(), player.end(),
                                       [&](const PatchBytes& p) { return address - p.address < p.bytes.size(); });
        if (part == player.end())
        {
            throw std::invalid_argument("a byte of the song's record isn't in the player");
        }

        record.push_back(part->bytes[address - part->address]);
    }

    return record;
}

void ApplyPlayerPatch(const Game& game, const Request& request, std::span<uint8_t> prg)
{
    if (prg.size() != game.prg_size)
    {
        throw std::invalid_argument("the NES program of " + game.code + " has another size");
    }

    for (const PatchBytes& part : PlayerPatchOf(game, request))
    {
        std::copy(part.bytes.begin(), part.bytes.end(), prg.begin() + static_cast<ptrdiff_t>(part.address - game.prg));
    }
}

} // namespace agblib::classic_nes
