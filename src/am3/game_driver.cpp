// SPDX-License-Identifier: MIT

#include "agblib/am3/game_driver.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace agblib::am3
{
namespace
{

constexpr uint32_t kVram = 0x06000000;
constexpr uint32_t kSoundMono = 1;

// The words of the scratch: the picture's width and height, then the four words that sound_space stores for each
// channel, channel 0's first.
constexpr uint32_t kWidth = kPlayScratch;
constexpr uint32_t kHeight = kPlayScratch + 4;
constexpr uint32_t kRingWords = kPlayScratch + 8;
constexpr uint32_t kChannelWords = 4;

// Limits that end a run whose wait or next never ends it: a second of vertical blanks for one frame, and over four
// hours of frames at 60 a second.
constexpr uint32_t kMaxTicksPerFrame = 60;
constexpr uint32_t kMaxFrames = 1u << 20;

} // namespace

uint32_t PlayMovie(agb::System& gba, const PlayRoutines& r, uint32_t tick)
{
    const auto context = [&gba, &r]
    {
        return gba.Load(r.context, 4);
    };

    // The frame is drawn in the middle of the screen, in the bitmap of the video memory.
    gba.Call(r.size, std::array<uint32_t, 3>{context(), kWidth, kHeight});
    const auto left = int32_t(kScreenWidth - gba.Load(kWidth, 4)) >> 1;
    const auto top = int32_t(kScreenHeight - gba.Load(kHeight, 4)) >> 1;
    const uint32_t frame = kVram + uint32_t(top * int32_t(kScreenWidth) + left) * 2;

    gba.Call(r.draw, std::array<uint32_t, 2>{context(), frame});
    gba.Call(r.next, std::array<uint32_t, 1>{context()});
    gba.Call(r.start_sound);
    const uint32_t kind = gba.Call(r.sound_kind, std::array<uint32_t, 1>{context()});
    bool sound = kind != 0;
    const uint32_t channels = kind == kSoundMono ? 1 : 2;

    uint32_t frames = 1;
    for (;;)
    {
        uint32_t ticks = 0;
        while (gba.Call(r.wait, std::array<uint32_t, 1>{context()}) == 0)
        {
            if (++ticks > kMaxTicksPerFrame)
            {
                throw std::runtime_error("am3: the wait for frame " + std::to_string(frames + 1) + " never ends");
            }

            gba.Call(tick);
        }

        gba.Call(r.draw, std::array<uint32_t, 2>{context(), frame});
        if (++frames > kMaxFrames)
        {
            throw std::runtime_error("am3: the movie doesn't end after " + std::to_string(kMaxFrames) + " frames");
        }
        if (gba.Call(r.next, std::array<uint32_t, 1>{context()}) == 0)
        {
            break;
        }

        if (!sound)
        {
            continue;
        }

        // decode_sound takes the words in the order that sound_space stores them. For a mono movie, play passes
        // words of its stack that nothing stores in place of channel 1's: 0 here.
        std::array<uint32_t, 1 + 2 * kChannelWords> args = {context()};
        for (uint32_t channel = 0; channel < channels; channel++)
        {
            const uint32_t bytes = gba.Call(r.sound_bytes, std::array<uint32_t, 1>{context()});
            const uint32_t words = kRingWords + 4 * kChannelWords * channel;
            gba.Call(r.sound_space, std::array<uint32_t, 6>{channel, bytes, words, words + 4, words + 8, words + 12});
            for (uint32_t i = 0; i < kChannelWords; i++)
            {
                args[1 + kChannelWords * channel + i] = gba.Load(words + 4 * i, 4);
            }
        }

        gba.Call(r.decode_sound, args);
        for (uint32_t channel = 0; channel < channels; channel++)
        {
            gba.Call(r.commit, std::array<uint32_t, 1>{channel});
        }

        sound = gba.Call(r.more_sound, std::array<uint32_t, 1>{context()}) != 0;
    }

    return frames;
}

} // namespace agblib::am3
