// SPDX-License-Identifier: MIT

// The model's mixer, as the driver's code mixes: the voice routine works out a channel's step and volume and calls one
// of two routines in ARM code, which add a frame of the wave's samples to a mix of 16-bit sums. An echo can run over
// the sums of the first channels. The output stage then turns the sums into the frame's bytes for FIFO A. The builds
// before 3.0 mix signed points one at a time (Mixer::kSignedPoints), and the second half of this file models them.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/known_bugs.h"
#include "agblib/gax/player.h"
#include "agblib/gax/song.h"

namespace agblib::gax
{

using agblib::agb::Hex;

namespace
{

// The pitches of the octave that the table of rates covers: from kTablePitch up to kTableTop. The rates of the
// pitches above it are twice the table's.
constexpr int32_t kTablePitch = 0xC00;
constexpr int32_t kTableTop = 0xD7F;

// The mixer multiplies two unsigned 8-bit points at once, the odd one in the high halfword, and shifts the product by
// kMixShift less the song's volume shift. Before the shift it clears the bits of the odd product that a shift by
// kMixShift would move into the even one.
constexpr uint32_t kOddLowBits = 0x70000;
constexpr int kMixShift = 3;
constexpr int kHalfwordBits = 16;

// The output stage takes 16 times the sum of the channels' volumes off each sum: the level of points of 0x80. It holds
// the rest between -kOutputLimit - 1 and kOutputLimit, and keeps the byte above its 5 low bits.
constexpr int kVolumeBias = 4;
constexpr int32_t kOutputLimit = 0xFE0;
constexpr int kOutputShift = 5;

// The echo adds this to the sum of the volumes. The output then takes its bias off the echo's sums too.
constexpr uint16_t kEchoVolume = 0x100;
constexpr uint32_t kMillisecondsPerSecond = 1000;

// The bits of an address above a megabyte: the table of silent points has an entry for each megabyte.
constexpr int kMegabyteShift = 20;

// The builds before 3.0: the pitches of the table of rates, and the volume of an envelope at kFullVolume. The sums of
// the voices into 16-bit sums are the points times the volume, shifted right by kSignedMixShift. The output takes the
// sums times its gain, shifted right by kOutputGainShift and held to a signed byte.
constexpr uint32_t kPitchTableSize = kTopUnsignedPitch + 1;
constexpr uint32_t kEnvelopeTop = 0x100;
constexpr int kSignedMixShift = 8;
constexpr int kOutputGainShift = 10;
constexpr int32_t kByteLimit = 0x7F;

// The pitches of the table that FindPitchTable() matches: the octave of PitchRate()'s table.
constexpr uint32_t kMatchedRates = 16;

// The most calls of the routine in ARM code in a channel's frame that mix no sample, past which the model gives up.
// The driver would loop for ever: a loop that plays forwards and backwards turns round at once at both ends.
constexpr uint32_t kMostEmptyRuns = 64;

} // namespace

const std::vector<int8_t>& Player::Output() const
{
    return output_;
}

bool Player::StartVoice(Channel& ch, Wave& wave, WaveSettings& settings)
{
    ch.sounding = false;
    ch.step = 0;
    ch.mix_volume = 0;
    if (ch.instrument == 0 || ch.perf_pitch == kNoPerfPitch || ch.wave_slot >= kWaveSlots)
    {
        return false;
    }

    wave = ReadWave(rom_, song_.waves, rom_.U8(ch.instrument + kInstrumentWaves + ch.wave_slot));
    if (wave.points == 0)
    {
        return false;
    }

    settings = ReadWaveSettings(rom_, ch.instrument, ch.wave_slot, build_.layout);
    int32_t pitch = int32_t(ch.perf_pitch) + ch.vibrato + settings.fine_tune;
    if (ch.fixed == 0)
    {
        const gax::Order order = ReadOrder(rom_, ch.table, uint32_t(state_.place));
        pitch += ch.pitch + int32_t(order.transpose) * kSemitonePitches;
    }

    ch.step = MixerStep(pitch);

    return true;
}

void Player::Mix(Channel& ch)
{
    Wave wave;
    WaveSettings settings;
    if (!StartVoice(ch, wave, settings))
    {
        return;
    }

    if (build_.mixer == Mixer::kSignedPoints)
    {
        MixSigned(ch, wave, settings);
        return;
    }

    // The volume: each factor takes the high byte of the product. The mixer plays the volume without the bits that
    // the song's volume shifts out, and the output takes off the bias of what's left.
    uint32_t volume = (uint32_t(ch.envelope_level) * ch.perf_volume) >> 8;
    volume = (volume * ch.step_volume) >> 8;
    volume = (volume * ch.volume) >> 8;
    volume = (volume * state_.volume) >> 8;
    volume = (volume * song_.volume) >> 8;
    const int shift = VolumeShift();
    ch.mix_volume = (volume >> shift) << shift;
    mix_volume_ = uint16_t(mix_volume_ + ch.mix_volume);
    ch.sounding = true;

    // The part of the wave that the mixer plays: the wave up to its end, a loop, or the window. The mixer counts the
    // place from the end.
    const bool loops = !settings.modulate && int32_t(settings.loop_start) < int32_t(settings.loop_end);
    uint32_t end = wave.size << kPlaceShift;
    uint32_t length = 0;
    if (loops)
    {
        end = settings.loop_end << kPlaceShift;
        length = (settings.loop_end - settings.loop_start) << kPlaceShift;
    }

    if (ch.window_on)
    {
        end = (uint32_t(ch.window_place) + uint32_t(settings.window)) << kPlaceShift;
        length = uint32_t(settings.window) << kPlaceShift;
    }

    Voice voice;
    voice.base = wave.points + uint32_t(int32_t(end) >> kPlaceShift);
    voice.place = int32_t(uint32_t(ch.position) - end);
    voice.volume = volume >> shift;
    voice.step = int32_t(ch.step);
    if (!loops && !ch.window_on)
    {
        voice.length = SilenceLength(voice.base);
    }
    else
    {
        voice.length = int32_t(length);
    }

    // A loop that plays forwards and backwards turns round at each end. The place then counts from the loop's start
    // while the wave plays backwards.
    if (loops && !ch.window_on && settings.ping_pong)
    {
        voice.step *= ch.direction;
        MixPingPong(voice);
        ch.direction = voice.step < 0 ? -1 : 1;
        ch.position = int32_t(uint32_t(voice.place) + end - (voice.step < 0 ? uint32_t(voice.length) : 0));
        return;
    }

    // A wave without a loop ends where the place is still before the end after the length went back.
    MixForward(voice);
    ch.position = int32_t(uint32_t(voice.place) + end);
    if (ch.position < 0)
    {
        EndSound(ch);
    }
}

int32_t Player::SilenceLength(uint32_t base)
{
    // The first entry of the song's table of waves points at the silent points, or at a table of them by megabyte.
    const uint32_t first = ReadWave(rom_, song_.waves, 0).points;
    uint32_t silence = first;
    if (build_.silence == Silence::kByMegabyte)
    {
        const int32_t megabyte = int32_t(base - rom_.U32(first)) >> kMegabyteShift;
        silence = rom_.U32(first + uint32_t(megabyte) * 4);
    }

    return int32_t((base - silence) << kPlaceShift);
}

void Player::MixForward(Voice& voice)
{
    // A place at or past the end goes back by the length, after each point.
    const auto next = [&]()
    {
        const uint32_t point = Point(voice.base + uint32_t(voice.place >> kPlaceShift));
        voice.place = int32_t(uint32_t(voice.place) + uint32_t(voice.step));
        if (voice.place >= 0)
        {
            voice.place = int32_t(uint32_t(voice.place) - uint32_t(voice.length));
        }

        return point;
    };

    for (uint32_t word = 0; word < mix_.size(); ++word)
    {
        const uint32_t even = next();
        MixPair(word, even | (next() << kHalfwordBits), voice.volume);
    }
}

void Player::MixPingPong(Voice& voice)
{
    // While the wave plays backwards, the place counts from the loop's start, and the turn comes before it.
    if (voice.step < 0)
    {
        voice.place = int32_t(uint32_t(voice.place) + uint32_t(voice.length));
        voice.base -= uint32_t(voice.length) >> kPlaceShift;
    }

    // At a turn, the place goes back over the step that passed the end, then counts from the other end.
    const auto next = [&]()
    {
        const uint32_t point = Point(voice.base + uint32_t(voice.place >> kPlaceShift));
        const bool backwards = voice.step < 0;
        voice.place = int32_t(uint32_t(voice.place) + uint32_t(voice.step));
        if ((voice.place < 0) != backwards)
        {
            return point;
        }

        voice.step = int32_t(0 - uint32_t(voice.step));
        voice.place = int32_t(uint32_t(voice.place) + 2 * uint32_t(voice.step));
        if (voice.step >= 0)
        {
            voice.place = int32_t(uint32_t(voice.place) - uint32_t(voice.length));
            voice.base += uint32_t(voice.length) >> kPlaceShift;
        }
        else
        {
            voice.place = int32_t(uint32_t(voice.place) + uint32_t(voice.length));
            voice.base -= uint32_t(voice.length) >> kPlaceShift;
        }

        return point;
    };

    for (uint32_t word = 0; word < mix_.size(); ++word)
    {
        const uint32_t even = next();
        MixPair(word, even | (next() << kHalfwordBits), voice.volume);
    }
}

void Player::MixPair(uint32_t word, uint32_t points, uint32_t volume)
{
    // The fix clears only the bits of the odd product that the shift moves into the even sample.
    const int shift = kMixShift - VolumeShift();
    const uint32_t cleared = bugs_.Plays(kOddSampleBits) ? kOddLowBits : ((uint32_t(1) << shift) - 1) << kHalfwordBits;
    mix_[word] += ((points * volume) & ~cleared) >> shift;
}

uint32_t Player::Point(uint32_t address)
{
    if (!rom_.Contains(address))
    {
        MarkUnmodelled("the mixer reads points outside the ROM, at " + Hex(address));
    }

    return rom_.U8(address);
}

void Player::SetUpEcho()
{
    // The echo's buffer lasts its length at the mixer's rate. Without a length, there's no echo.
    const uint32_t header = song_.address;
    const bool other = rom_.U32(header + kHeaderEchoOther) != 0;
    const uint32_t length = rom_.U32(header + (other ? kHeaderEchoOtherLength : kHeaderEchoLength));
    echo_.settings.channels = rom_.U32(header + kHeaderEchoChannels);
    if (length == 0)
    {
        if (echo_.settings.channels != 0)
        {
            MarkUnmodelled("the song plays " + std::to_string(echo_.settings.channels) +
                           " channels into an echo without a buffer");
        }

        return;
    }

    if (echo_.settings.channels == 0)
    {
        return;
    }

    if (build_.echo_needs_sound)
    {
        MarkUnmodelled("the song has an echo, which the model plays only for the builds before 3.03A");
    }

    if (echo_.settings.channels > song_.channels)
    {
        MarkUnmodelled("the song plays more channels into the echo than it has");
    }

    // The driver sizes the buffer in signed 32-bit arithmetic. A product of the rate and the length past 2^31 - 1 turns
    // negative, and one past 2^32 keeps only its low 32 bits. Only a garbled header gives such a length, over 102 s at
    // 21,025 Hz. The model plays no echo for it rather than follow the wrapped size.
    if (uint64_t(rate_.rate) * length > uint64_t(std::numeric_limits<int32_t>::max()))
    {
        MarkUnmodelled("the song's echo buffer of " + std::to_string(length) + " ms is too long for the driver");
        return;
    }

    echo_.on = true;
    echo_.settings.size = uint32_t(int32_t(rate_.rate * length) / int32_t(kMillisecondsPerSecond));
    for (uint32_t tap = 0; tap < kEchoTaps; ++tap)
    {
        const uint32_t delay = rom_.U32(header + kHeaderEchoDelays + tap * 4);
        echo_.settings.delays[tap] = uint32_t(int32_t(delay * rate_.rate) / int32_t(kMillisecondsPerSecond));
        echo_.settings.levels[tap] = rom_.S32(header + kHeaderEchoLevels + tap * 4);
    }

    echo_.line = EchoLine(echo_.settings);
}

int32_t Player::NextEchoTaps()
{
    bool outside = false;
    const int32_t taps = echo_.line.NextTaps(outside);
    if (outside)
    {
        MarkUnmodelled("an echo's tap is longer than its buffer");
    }

    return taps;
}

void Player::RunEcho()
{
    // Each sum takes the taps of the buffer, and goes into the buffer without the bias of the volumes so far. The sum
    // gets the bias of the echo's volume on top.
    const int32_t bias = int32_t(mix_volume_) << kVolumeBias;
    const int32_t echo_bias = int32_t(uint16_t(mix_volume_ + kEchoVolume)) << kVolumeBias;
    for (uint32_t sample = 0; sample < 2 * mix_.size(); ++sample)
    {
        const int32_t taps = NextEchoTaps();
        const uint32_t sum = uint32_t(MixSample(sample)) - uint32_t(bias) + uint32_t(taps);
        echo_.line.Store(uint16_t(sum));
        SetMixSample(sample, uint16_t(sum + uint32_t(echo_bias)));
    }

    mix_volume_ = uint16_t(mix_volume_ + kEchoVolume);
}

void Player::MixOutput(bool mixed)
{
    std::fill(output_.begin(), output_.end(), 0);
    if (!mixed)
    {
        return;
    }

    const int32_t bias = int32_t(mix_volume_) << kVolumeBias;
    for (uint32_t sample = 0; sample < output_.size(); ++sample)
    {
        const int32_t sum = int32_t(MixSample(sample)) - bias;
        const int32_t level = std::clamp(sum, -kOutputLimit - 1, kOutputLimit);
        held_samples_ += level != sum ? 1 : 0;
        output_[sample] = int8_t(uint8_t(level >> kOutputShift));
    }
}

uint16_t Player::MixSample(uint32_t sample) const
{
    return uint16_t(mix_[sample / 2] >> (sample % 2 * kHalfwordBits));
}

void Player::SetMixSample(uint32_t sample, uint16_t value)
{
    const int shift = int(sample % 2) * kHalfwordBits;
    uint32_t& word = mix_[sample / 2];
    word = (word & ~(uint32_t(0xFFFF) << shift)) | (uint32_t(value) << shift);
}

uint32_t Player::MixerStep(int32_t pitch) const
{
    // The builds before 3.0 hold the pitch as an unsigned number, and read its rate from the image.
    if (build_.mixer == Mixer::kSignedPoints)
    {
        pitch = int32_t(std::min<uint32_t>(uint32_t(pitch), kTopUnsignedPitch));
        if (pitch_table_ != 0)
        {
            return uint32_t((uint64_t(rom_.U32(pitch_table_ + uint32_t(pitch) * 4)) * rate_reciprocal_) >> 32);
        }
    }

    pitch = std::clamp<int32_t>(pitch, 0, kTopPitch);
    uint32_t rate = 0;
    if (pitch > kTableTop)
    {
        rate = PitchRate(pitch - kTableTop - 1) << 1;
    }
    else
    {
        int32_t index = pitch - kTablePitch;
        int octaves = 0;
        while (index < 0)
        {
            index += kOctavePitches;
            ++octaves;
        }

        rate = PitchRate(index) >> octaves;
    }

    return uint32_t((uint64_t(rate) * rate_reciprocal_) >> 32);
}

uint32_t SignedMixVolume(uint8_t envelope, const std::array<uint8_t, 4>& factors, uint16_t song_volume)
{
    // A factor at kFullVolume leaves the volume as it is. The song's volume always counts.
    uint32_t volume = envelope == kFullVolume ? kEnvelopeTop : envelope;
    for (const uint8_t factor : factors)
    {
        if (factor != kFullVolume)
        {
            volume = (volume * factor) >> 8;
        }
    }

    return (volume * song_volume) >> 8;
}

uint32_t FindPitchTable(const Rom& rom)
{
    // The table's octave from kTablePitch on is PitchRate()'s table.
    const uint32_t first = PitchRate(0);
    for (uint32_t at = agblib::agb::kRomBase + kTablePitch * 4; rom.Contains(at, kMatchedRates * 4); at += 4)
    {
        if (rom.U32(at) != first)
        {
            continue;
        }

        uint32_t matched = 1;
        while (matched < kMatchedRates && rom.U32(at + matched * 4) == PitchRate(int(matched)))
        {
            ++matched;
        }

        const uint32_t table = at - kTablePitch * 4;
        if (matched == kMatchedRates && rom.Contains(table, kPitchTableSize * 4))
        {
            return table;
        }
    }

    return 0;
}

void Player::SignedFrame()
{
    // The channels that play into the echo come first, then the echo, then the other channels. The first channel
    // that sounds writes the sums, and the others add to them.
    bool mixed = false;
    const auto run = [&](size_t first, size_t last)
    {
        for (size_t i = first; i < last; ++i)
        {
            first_writer_ = !mixed;
            ChannelFrame(channels_[i]);
            mixed = mixed || channels_[i].sounding;
        }
    };
    const size_t before_echo = std::min<size_t>(echo_.settings.channels, channels_.size());
    run(0, before_echo);

    // An echo takes the sums as they are even where no channel sounded, and runs while the music has a volume and a
    // channel has one.
    if (echo_.on)
    {
        if (!mixed)
        {
            std::fill(mix_.begin(), mix_.end(), 0);
            mixed = true;
        }

        const auto has_volume = [](const Channel& ch)
        {
            return ch.volume != 0;
        };
        const size_t counted = std::min<size_t>(mixer_channels_, channels_.size());
        if (state_.volume != 0 && std::any_of(channels_.begin(), channels_.begin() + ptrdiff_t(counted), has_volume))
        {
            RunSignedEcho();
        }
    }

    run(before_echo, channels_.size());

    // The output stage, or silence where no channel sounded.
    std::fill(output_.begin(), output_.end(), 0);
    if (!mixed)
    {
        return;
    }

    for (uint32_t sample = 0; sample < output_.size(); ++sample)
    {
        const int32_t level = (int32_t(int16_t(MixSample(sample))) * int32_t(output_gain_)) >> kOutputGainShift;
        const int32_t held = std::clamp(level, -kByteLimit - 1, kByteLimit);
        held_samples_ += held != level ? 1 : 0;
        output_[sample] = int8_t(held);
    }
}

void Player::MixSigned(Channel& ch, const Wave& wave, const WaveSettings& settings)
{
    const uint32_t volume =
        SignedMixVolume(ch.envelope_level, {ch.perf_volume, ch.step_volume, ch.volume, state_.volume}, song_.volume);
    ch.mix_volume = volume;
    ch.sounding = true;

    // The routine in ARM code mixes up to the end of the part played: the loop, the window or the wave. After each
    // run that stops before the frame's end, the place goes back by the loop, or turns round, or the sound ends.
    const bool loops = !settings.modulate && int32_t(settings.loop_start) < int32_t(settings.loop_end);
    const int32_t wrap = ch.window_on ? int32_t(uint32_t(settings.window) << kPlaceShift) : 0;
    const uint32_t samples = FrameSamples();
    int32_t place = ch.position;
    uint32_t done = 0;
    uint32_t empty_runs = 0;
    while (done < samples)
    {
        const bool backwards = ch.direction <= 0;
        uint32_t end = wave.size;
        if (backwards)
        {
            end = settings.loop_start;
        }
        else if (loops)
        {
            end = settings.loop_end;
        }
        else if (ch.window_on)
        {
            end = uint32_t(ch.window_place) + uint32_t(settings.window);
        }

        const uint32_t before = done;
        done = MixSignedRun(wave.points, place, int32_t(end << kPlaceShift), wrap, int32_t(ch.step), volume, backwards,
                            !first_writer_, done);
        if (done == samples)
        {
            break;
        }

        if (done == before && ++empty_runs > kMostEmptyRuns)
        {
            MarkUnmodelled("a loop that plays forwards and backwards turns round at both ends without a sample");
            break;
        }

        if (loops && settings.ping_pong)
        {
            const uint32_t back = 2 * ch.step;
            place = int32_t(backwards ? uint32_t(place) + back : uint32_t(place) - back);
            ch.direction = int8_t(~ch.direction);
        }
        else if (loops)
        {
            // The driver takes the loop's length off as often as the place requires before it calls the mixer again.
            // A place at or past the loop's end comes back to the point inside the loop at once.
            const uint32_t loop_end = settings.loop_end << kPlaceShift;
            const uint32_t length = (settings.loop_end - settings.loop_start) << kPlaceShift;
            place = int32_t(loop_end - length + (uint32_t(place) - loop_end) % length);
        }
        else if (ch.window_on)
        {
            place = int32_t(uint32_t(place) - uint32_t(wrap));
        }
        else
        {
            // A wave that ends: the first channel fills the rest of the frame with silence.
            if (first_writer_)
            {
                for (uint32_t sample = done; sample < samples; ++sample)
                {
                    SetMixSample(sample, 0);
                }
            }

            EndSound(ch);
            break;
        }
    }

    ch.position = place;
}

uint32_t Player::MixSignedRun(uint32_t points, int32_t& place, int32_t end, int32_t wrap, int32_t step, uint32_t volume,
                              bool backwards, bool add, uint32_t done)
{
    // Before each sample, a place at or past the end goes back by `wrap` once, or stops the run.
    const uint32_t samples = FrameSamples();
    for (; done < samples; ++done)
    {
        const bool before_end = backwards ? place > end : place < end;
        if (!before_end)
        {
            if (wrap == 0)
            {
                break;
            }

            place = int32_t(uint32_t(place) - uint32_t(wrap));
        }

        const int32_t point = int8_t(uint8_t(Point(points + uint32_t(place >> kPlaceShift))));
        const int32_t sample = (point * int32_t(volume)) >> kSignedMixShift;
        SetMixSample(done, uint16_t((add ? MixSample(done) : 0) + uint32_t(sample)));
        place = int32_t(backwards ? uint32_t(place) - uint32_t(step) : uint32_t(place) + uint32_t(step));
    }

    return done;
}

void Player::SetUpSignedEcho()
{
    // The mixer's handler gives the echo's channels and taps. The buffer lasts the longest tap.
    const uint32_t data = rom_.U32(rom_.U32(song_.entry + kListMixerHandler) + kHandlerData);
    echo_.settings.channels = rom_.U32(data + kMixerEchoChannels);
    echo_.on = rom_.U32(data + kMixerEchoTaps) != 0;
    if (!echo_.on)
    {
        return;
    }

    if (echo_.settings.channels > song_.channels)
    {
        MarkUnmodelled("the song plays more channels into the echo than it has");
    }

    uint32_t longest = 1;
    for (uint32_t tap = 0; tap < kEchoTaps; ++tap)
    {
        const uint32_t at = data + kMixerEchoTaps + tap * kMixerEchoTapSize;
        echo_.settings.delays[tap] = rom_.U32(at) * rate_.rate / kMillisecondsPerSecond;
        echo_.settings.levels[tap] = rom_.S32(at + 4);
        longest = std::max(longest, echo_.settings.delays[tap]);
    }

    echo_.settings.size = longest;
    echo_.line = EchoLine(echo_.settings);
}

void Player::RunSignedEcho()
{
    // Each sum takes the taps of the buffer, and goes into the buffer.
    for (uint32_t sample = 0; sample < output_.size(); ++sample)
    {
        const int32_t taps = NextEchoTaps();
        const uint16_t sum = uint16_t(uint32_t(int32_t(int16_t(MixSample(sample)))) + uint32_t(taps));
        SetMixSample(sample, sum);
        echo_.line.Store(sum);
    }
}

} // namespace agblib::gax
