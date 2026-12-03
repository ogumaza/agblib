// SPDX-License-Identifier: MIT

// The player that plays one song of a Classic NES Series game: the 6502 code and the bytes that a set writes over
// places of the NES program in the work memory.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "agblib/classic_nes/program.h"

namespace agblib::classic_nes
{

// Bytes of the player and where they go in the GBA's memory.
struct PatchBytes
{
    uint32_t address = 0;
    std::vector<uint8_t> bytes;
};

// The player of a game, for one request. The places and the sizes of a game's patches are the same for each request.
//
// For a cartridge, the first patch is the request at the end of the reset code, and the second the handler of the NMI.
//
// For a disk, the first patch takes the place of the game's reset code. It loads the files of the request's state with
// the BIOS: it enters the BIOS's LoadFiles at $E207, with one delay left. Then it stores the request, selects the NMI's
// vector in the RAM whose handler calls the driver alone, and turns the NMI on. The second patch is the address of the
// driver in that handler's call, and the third the side in the disk's ID that the game passes to the BIOS. The patches
// go into the program's file in the copy of the disk, from which the emulator loads it. The store is of a variable in
// the zero page: another one throws std::invalid_argument.
std::vector<PatchBytes> PlayerPatchOf(const Game& game, const Request& request);

// The addresses in the GBA's memory of the player's bytes that differ from song to song, in the order of the patches. A
// set's hook writes the rest of the player for every song alike, and takes these bytes from the song's record. A game
// without requests has none.
std::vector<uint32_t> SongBytesOf(const Game& game);

// The record of `request`: its player's byte at each of the addresses `song_bytes` (SongBytesOf()). Throws
// std::invalid_argument for an address that isn't in the player.
std::vector<uint8_t> SongRecordOf(const Game& game, const Request& request, std::span<const uint32_t> song_bytes);

// Writes the player into `prg`, the NES program of `game`. Throws std::invalid_argument when the size of `prg` isn't
// Game::prg_size.
void ApplyPlayerPatch(const Game& game, const Request& request, std::span<uint8_t> prg);

} // namespace agblib::classic_nes
