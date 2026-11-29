// SPDX-License-Identifier: MIT

// The GBA's output of Krawall's mixer: the players of a module, the worker's frame, the records, the output table and
// the meters.

#include "agblib/krawall/player.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <vector>

#include "ntdlib/krawall/mixer.h"

#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"

namespace agblib::krawall
{

namespace
{

// The first 13 bytes of kramPlayExt()'s code. In IWRAM, the code follows the mixer's master volumes, quality and ramp.
// The bytes are the same in every build from 1.4 to 2005-04-21.
constexpr uint8_t kPlayExtStart[] = {0xF0, 0x47, 0x2D, 0xE9, 0x02, 0x50, 0xA0, 0xE1, 0xFF, 0x40, 0x05, 0xE2, 0x2C};

// The records of a mixer channel: from build 1.4 on, and before it. The builds before 1.4 have no ramp. The play's
// choice of interpolation, the sound effects' flag and the mixing routine follow the sides.
constexpr ntdlib::krawall::MixRecordLayout kMixRecord = {};
constexpr ntdlib::krawall::MixRecordLayout kOldMixRecord = {
    .size = 0x28, .mix = 0x23, .hq_sample = 0x21, .sfx = 0x22, .loop_from = 0x24};

} // namespace

Player::Player(const Rom& rom, const DriverInfo& info, uint32_t module, int mode, int song)
    : MixerPlayer(rom.View(), info, MixChannelsOf(info.build))
{
    Start(module, mode, song);
}

Player::Player(const Rom& rom, const DriverInfo& info, const ModuleSong& song)
    : MixerPlayer(rom.View(), info, MixChannelsOf(info.build))
{
    Start(song);
}

uint32_t Player::RampMaster(uint8_t sfx) const
{
    // The quality and the ramp follow the two master volumes, then the code of kramPlayExt().
    if (sfx == 2)
    {
        return hq_mode_;
    }

    if (sfx == 3)
    {
        return hq_ramp_;
    }

    return size_t(sfx - 4) < std::size(kPlayExtStart) ? kPlayExtStart[sfx - 4] : 0;
}

double Player::OutputScale() const
{
    // The mix adds each point times the side's volume, shifted down 3 bits, and its output shifts that down by the
    // master volume's shift and scales it by the master volume's level over 128. The builds before 1.4 take the whole
    // master volume as the level, and shift by 5.
    if (info_.build < Build::kV1_4)
    {
        return double(info_.master_volume) / double(1u << (3 + 5));
    }

    const uint32_t shift = (info_.master_volume >> 16) ? (info_.master_volume >> 16) : 5;
    return double(info_.master_volume & 0xFF) / double(1u << (3 + shift));
}

std::vector<uint8_t> Player::MixRecord(const MixChannel& m) const
{
    return MixRecordOf(m, info_.build < Build::kV1_4 ? kOldMixRecord : kMixRecord);
}

void Player::SkipFrame()
{
    output_[0].clear();
    output_[1].clear();
    enhanced_[0].clear();
    enhanced_[1].clear();
    peaks_ = {};
    FadeIn();
}

void Player::Frame()
{
    if (mix_output_)
    {
        output_[0].clear();
        output_[1].clear();
    }

    enhanced_[0].clear();
    enhanced_[1].clear();
    peaks_ = {};
    MixerPlayer::Frame();
}

void Player::MixOutput(bool on)
{
    // kramSetMasterVol() builds the output table: entry i of 0 to 0x3FF is i times the master volume's level, shifted
    // down 7 bits, up to 127. Entry -i of -1 to -0x400 is the same down to -128. The mixer shifts its sums down by the
    // master volume's shift before the table, or by 5 for a shift of 0. The builds before 1.4 take the whole master
    // volume as the level, and always shift by 5. They store entry -0x400 through an address with the top 4 bits set.
    // The GBA ignores those bits.
    mix_output_ = on;
    const bool old = info_.build < Build::kV1_4;
    const uint32_t level = old ? info_.master_volume : info_.master_volume & 0xFF;
    shift_ = (info_.master_volume >> 16) && !old ? int(info_.master_volume >> 16) : 5;
    for (uint32_t i = 0; i <= 0x400; i++)
    {
        const int32_t entry = int32_t(i * level) >> 7;
        if (i < 0x400)
        {
            table_[0x400 + i] = int8_t(std::min(entry, 127));
        }

        if (i > 0)
        {
            table_[0x400 - i] = int8_t(-std::min(entry, 128));
        }
    }

    output_[0].clear();
    output_[1].clear();
}

void Player::Convert(uint32_t amount)
{
    // Each half of a sum, less the side's volumes times the middle of 128 shifted down 3 bits, is shifted down and
    // goes through the output table. The builds before 1.4 take the halves as signed. Past the table's ends, the
    // game's mixer reads the bytes around it. The model takes the entry at the end instead.
    const bool old = info_.build < Build::kV1_4;
    for (int side = 0; side < 2; side++)
    {
        const int32_t middle = int32_t((volume_sums_[size_t(side)] << 7) >> 3);
        for (uint32_t i = 0; i < amount; i++)
        {
            const uint32_t word = sums_[(i & ~3u) + 2 * uint32_t(side) + ((i >> 1) & 1)];
            const uint32_t bits = (i & 1) ? word >> 16 : word & 0xFFFF;
            const int32_t half = old ? int32_t(int16_t(bits)) : int32_t(bits);
            const int32_t index = std::clamp((half - middle) >> shift_, -0x400, 0x3FF);
            output_[size_t(side)].push_back(table_[size_t(index + 0x400)]);
        }
    }
}

void Player::MeterChannels(bool on)
{
    metered_ = on;
    peaks_ = {};
}

void Player::Meter(const MixChannel& m, int side, uint32_t volume, int32_t low, int32_t high)
{
    // A point adds its product with the volume, shifted down 3 bits, and the mixer takes off the middle's. The output
    // shifts the rest down and scales it by the level over 128. A FIFO's point counts 256 times on the 16-bit scale.
    const int owner = OwnerOf(m);
    if (owner < 0)
    {
        return;
    }

    const auto part = [volume](int32_t point)
    {
        return std::abs(int64_t((uint32_t(std::clamp(point, 0, 255)) * volume) >> 3) - int64_t((volume << 7) >> 3));
    };

    const bool old = info_.build < Build::kV1_4;
    const int64_t level = old ? int64_t(info_.master_volume) : int64_t(info_.master_volume & 0xFF);
    const int64_t peak = (std::max(part(low), part(high)) * level * 2) >> shift_;
    int32_t& kept = peaks_[size_t(owner)][size_t(side)];
    kept = std::max(kept, int32_t(std::min<int64_t>(peak, INT32_MAX)));
}

} // namespace agblib::krawall
