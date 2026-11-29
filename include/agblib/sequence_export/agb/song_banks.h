// SPDX-License-Identifier: MIT

// The banks and programs of the presets in a SoundFont that a game's songs share.

#pragma once

#include <array>
#include <bitset>
#include <optional>
#include <vector>

#include "ntdlib/sequence_export/steps/channel_writer.h"

namespace agblib::sequence_export::agb
{

// A preset's bank and program.
using ntdlib::sequence_export::steps::BankProgram;

// Gives each song's presets their banks and programs. A song's presets go in the bank numbered after the song, from
// program 0. Each bank then contains the presets of one song. MIDI selects banks 0 to 127. The presets of a song
// numbered 128 or more, and a song's presets past the 128th, therefore take the first free programs of the other banks.
// A bank that a song has but that hasn't been given out yet stays free for that song. A SoundFont for one song numbers
// its presets from bank 0.
class SongBanks
{
public:
    // Starts with no program taken, for `songs` songs.
    explicit SongBanks(int songs) : songs_(songs)
    {
    }

    // Starts giving out `song`'s presets.
    void Begin(int song);

    // Returns the bank and program of the song's next preset, or nothing if no program is free.
    std::optional<BankProgram> Next();

    // Returns the banks and programs of `song`'s `count` presets, or an empty list, with nothing taken, if they don't
    // fit.
    std::vector<BankProgram> Place(int song, int count);

private:
    static constexpr int kBanks = 128;
    static constexpr int kPrograms = 128;

    // Takes the first free program of `bank`. Returns nothing if the bank is full.
    std::optional<BankProgram> Take(int bank);

    int songs_;
    int song_ = 0;
    std::array<std::bitset<kPrograms>, kBanks> taken_;
    std::bitset<kBanks> given_; // the songs' banks that have been given out
};

} // namespace agblib::sequence_export::agb
