// SPDX-License-Identifier: MIT

// A model of Krawall playing a module on the GBA: ntdlib's player with Krawall's mixer (ntdlib::krawall::MixerPlayer)
// and the GBA's output. The player runs a tick of the module each time the sound timer runs out, and the mixer's
// channels play the samples. The game calls the mixer's worker once a frame to mix the frame's samples, and the worker
// runs the player's ticks at the samples where they fall due.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ntdlib/krawall/mixer.h"
#include "ntdlib/krawall/module.h"
#include "ntdlib/krawall/player.h"

#include "agblib/agb/gba.h"
#include "agblib/agb/rom.h"
#include "agblib/krawall/driver.h"

namespace agblib::krawall
{

using agblib::agb::Rom;
using ntdlib::krawall::Build;
using ntdlib::krawall::Channel;
using ntdlib::krawall::kMixChannels;
using ntdlib::krawall::kModeLoop;
using ntdlib::krawall::kPlayerChannels;
using ntdlib::krawall::MixChannel;
using ntdlib::krawall::MixVoice;
using ntdlib::krawall::ModuleSong;

// The mixer's channels of the builds before 1.4 and of the modified build. The later builds have
// ntdlib::krawall::kMixChannels.
constexpr int kOldMixChannels = 24;
constexpr int kModifiedMixChannels = 14;

// Returns the mixer channels that `build` has: 32 from build 1.4 on, 24 before it, and 14 in the modified build.
constexpr int MixChannelsOf(Build build)
{
    if (build == Build::kModified)
    {
        return kModifiedMixChannels;
    }

    return build >= Build::kV1_4 ? kMixChannels : kOldMixChannels;
}

// A model of Krawall that plays a module a frame at a time as the game's call to the mixer's worker does: ntdlib's
// mixer with the GBA's output.
class Player : public ntdlib::krawall::MixerPlayer
{
public:
    // Starts module `module` as krapPlay() does in `mode`, from song `song`. Keeps references to `rom` and `info`. Both
    // have to outlive the player.
    Player(const Rom& rom, const DriverInfo& info, uint32_t module, int mode = kModeLoop, int song = 0);

    // Starts a piece that the conversion numbers. A whole module plays in loop mode, or in the jingle mode if the game
    // plays it once. A song of a module plays in loop and song mode.
    Player(const Rom& rom, const DriverInfo& info, const ModuleSong& song);

    // Runs one call of the mixer's worker: mixes a frame's samples, running the player's ticks as they fall due.
    void Frame() override;

    // Runs a frame in which the worker finds no buffer to mix into, and returns at once. A game that fades its music in
    // still raises the music volume. The frame mixes nothing and runs no tick.
    void SkipFrame();

    // Returns the level of the mix's output for a channel volume of 1, where 128 is full scale: the game's master
    // volume and the mixer's shift.
    double OutputScale() const override;

    // A mixer channel's record, laid out as the game's build keeps it.
    std::vector<uint8_t> MixRecord(const MixChannel& m) const;

    // From the next frame on, keeps each module channel's largest part of the output on each side when `on`.
    // ChannelPeaks() gives the last frame's peaks, on the scale of 16-bit samples at a FIFO's full volume: 256 times
    // the output's points. A note that ramps down after its stop stays its channel's.
    void MeterChannels(bool on);
    const std::array<std::array<int32_t, 2>, kPlayerChannels>& ChannelPeaks() const
    {
        return peaks_;
    }

    // From the next frame on, mixes the output as the mixer's worker does when `on`: Frame() then leaves the frame's
    // points, signed 8-bit, in LeftOutput() and RightOutput(). In mono, the worker mixes every channel into the left
    // buffer alone.
    void MixOutput(bool on);
    const std::vector<int8_t>& LeftOutput() const
    {
        return output_[0];
    }

    const std::vector<int8_t>& RightOutput() const
    {
        return output_[1];
    }

    // From the next frame on, mixes the output in floating point as well when `on`: Frame() then leaves the frame's
    // samples at agb::kEnhancedRate in EnhancedOutput(0) for the left side and EnhancedOutput(1) for the right. Each
    // mixer channel's points play interpolated between them, at the channel's volumes and the master volume, without
    // the sums' wrap, the table and the 8 bits. A ramp at a stop falls as the mixer's does. The samples are on the
    // scale of the output's 8-bit points. In mono, the left side contains the mix.
    void MixEnhanced(bool on);
    const std::vector<float>& EnhancedOutput(int side) const
    {
        return enhanced_[size_t(side)];
    }

private:
    // In IWRAM, the code of kramPlayExt() follows the master volumes, the quality and the ramp. The mixer reads the
    // master volume of a ramping channel from those bytes.
    uint32_t RampMaster(uint8_t sfx) const override;

    // The enhanced mix. BeginMix() sets out the enhanced samples whose times fall in the amount, and MixedPoints()
    // mixes a channel's points, or its ramp, into them in floating point.
    void BeginMix(uint32_t amount) override;
    void MixedPoints(const MixChannel& m, uint32_t at, uint32_t samples) override;

    // The point at `at` of `m`'s sample in the enhanced mix, within its loop.
    double EnhancedPoint(const MixChannel& m, int64_t at) const;

    // Keeps the part of the output of a mixer channel that has `volume` on a side, for points from `low` to `high`, as
    // its channel's peak on that side.
    void Meter(const MixChannel& m, int side, uint32_t volume, int32_t low, int32_t high) override;

    // Turns the sums into the output's 8-bit points through the output table.
    void Convert(uint32_t amount) override;

    // The meters' peaks.
    std::array<std::array<int32_t, 2>, kPlayerChannels> peaks_ = {};

    // The output: the output table from -0x400 on, the shift of the sums before they go through the table, and the
    // frame's points.
    std::array<int8_t, 0x800> table_ = {};
    int shift_ = 5;
    std::array<std::vector<int8_t>, 2> output_;

    // The enhanced mix: whether Frame() mixes it, the frame's samples on each side, and the first enhanced sample of
    // the amount that Mix() mixes, with its index in the frame's samples.
    bool mix_enhanced_ = false;
    std::array<std::vector<float>, 2> enhanced_;
    uint64_t enhanced_first_ = 0;
    size_t enhanced_at_ = 0;
};

} // namespace agblib::krawall
