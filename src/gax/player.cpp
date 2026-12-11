// SPDX-License-Identifier: MIT

#include "agblib/gax/player.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/song.h"

namespace agblib::gax
{

using agblib::agb::Hex;

namespace
{

// The song volumes above which the driver drops one bit and two bits of a channel's volume.
constexpr uint16_t kOneBitVolume = 0x100;
constexpr uint16_t kTwoBitVolume = 0x200;

// The most points of an envelope that the search for a frame's point passes. An envelope's count is a byte.
constexpr uint32_t kMostPoints = 256;

// The output stage of the builds before 3.0 multiplies each sum by a gain in 1024ths: (channels + kGainChannels) <<
// kGainShift, or kUnitGain for a single channel.
constexpr uint32_t kGainChannels = 8;
constexpr int kGainShift = 6;

// Returns `points` as a place in a wave. The driver shifts in 32 bits.
int32_t Place(uint32_t points)
{
    return int32_t(points << kPlaceShift);
}

// Returns `value` held between 0 and kFullVolume.
uint8_t HeldVolume(int32_t value)
{
    return uint8_t(std::clamp<int32_t>(value, 0, kFullVolume));
}

// Returns the pitch of `note`.
int16_t NotePitch(uint8_t note)
{
    return int16_t((int32_t(note) - kFirstNote) * kSemitonePitches);
}

} // namespace

bool MovesWindow(const WaveSettings& settings)
{
    return settings.modulate && int32_t(settings.loop_start) < int32_t(settings.loop_end) && settings.window > 0 &&
           settings.window_frames != 0 && settings.window_step > 0;
}

Window StartWindow(const WaveSettings& settings)
{
    Window window;
    window.place = int32_t(settings.start);
    window.timer = uint8_t(settings.window_frames);
    window.direction = int32_t(settings.start + uint32_t(settings.window)) > int32_t(settings.loop_end) ? -1 : 1;

    return window;
}

bool StepWindow(const WaveSettings& settings, Window& window, bool unsigned_timer)
{
    window.timer = uint8_t(window.timer - 1);
    if (unsigned_timer ? window.timer != 0 : int8_t(window.timer) > 0)
    {
        return false;
    }

    // The window turns round where its next move would leave the loop.
    const int32_t step = settings.window_step;
    window.timer = uint8_t(settings.window_frames);
    if (window.direction > 0)
    {
        window.place += step;
        if (window.place + settings.window > int32_t(settings.loop_end))
        {
            window.place -= 2 * step;
            window.direction = -1;
        }
    }
    else
    {
        window.place -= step;
        if (window.place < int32_t(settings.loop_start))
        {
            window.place += 2 * step;
            window.direction = 1;
        }
    }

    return true;
}

uint32_t OutputGainFor(uint32_t mixer_channels, const Song& song, const PlayerSettings& settings)
{
    const uint32_t fx_channels =
        settings.fx_set == 0 ? 0
                             : (settings.fx_channels == kFxChannelsOfHeader ? song.fx_channels : settings.fx_channels);
    const uint32_t mixed = mixer_channels + fx_channels;

    return mixed == 1 ? kUnitGain : (mixed + kGainChannels) << kGainShift;
}

Player::Player(const Rom& rom, const Song& song, const PlayerSettings& settings, const Build* build,
               xsflib::KnownBugs bugs)
    : rom_(rom),
      song_(song),
      settings_(settings),
      build_(build != nullptr ? *build : NewestBuild()),
      instruments_(InstrumentLayoutOf(build_.layout)),
      bugs_(bugs),
      rate_(MixerRateFor(settings.rate != 0 ? settings.rate : song.rate, &build_))
{
    rate_reciprocal_ = uint32_t((uint64_t(1) << 32) / rate_.rate);
    if (build_.params_speed_offset == 0)
    {
        settings_.speed_offset = 0;
    }

    // The game's rise of the music's volume starts at 0 (RisingVolumes()).
    rise_ = RisingVolumes(settings);
    state_.volume = rise_.empty() ? settings.volume : 0;

    // Init gives each channel the full volume, and the game's call of channel_volume then the level of the settings.
    channels_.resize(song_.tables.size());
    for (size_t i = 0; i < channels_.size(); ++i)
    {
        channels_[i].table = song_.tables[i];
        channels_[i].volume = uint8_t(std::min<uint16_t>(settings.channel_volume, kFullVolume));
    }

    const uint32_t samples = FrameSamples();
    mix_.resize(samples / 2);
    output_.resize(samples);
    if (!Valid())
    {
        return;
    }

    if (build_.mixer == Mixer::kUnsignedPairs)
    {
        SetUpEcho();
        return;
    }

    // The builds before 3.0 read the rates of the pitches from the image. The output's gain counts the channels that
    // the mixer runs: the music's, and the sound effects' where the game passes a set.
    pitch_table_ = FindPitchTable(rom_);
    if (pitch_table_ == 0)
    {
        MarkUnmodelled("the image has no table of the rates of the pitches");
    }

    mixer_channels_ = rom_.U32(rom_.U32(song_.entry + kListMixerHandler) + kHandlerDependencies);
    if (mixer_channels_ != song_.channels)
    {
        MarkUnmodelled("the song's mixer runs " + std::to_string(mixer_channels_) + " channels of " +
                       std::to_string(song_.channels));
    }

    output_gain_ = OutputGainFor(mixer_channels_, song_, settings);
    SetUpSignedEcho();
}

bool Player::Valid() const
{
    return song_.channels != 0 && song_.tables.size() == song_.channels && song_.steps != 0 && song_.length != 0;
}

void Player::Frame()
{
    if (!Valid())
    {
        return;
    }

    // The music's volume that the game passes: a step of its rise, which play holds to kFullVolume, or the settings'.
    // The channels that play into the echo come first, then the echo, then the other channels.
    state_.volume =
        frames_ < rise_.size() ? uint8_t(std::min<uint32_t>(rise_[size_t(frames_)], kFullVolume)) : settings_.volume;
    SongStep();
    if (build_.mixer == Mixer::kSignedPoints)
    {
        SignedFrame();
        ++frames_;
        return;
    }

    std::fill(mix_.begin(), mix_.end(), 0);
    mix_volume_ = 0;
    bool mixed = false;
    for (size_t i = 0; i < channels_.size(); ++i)
    {
        if (echo_.on && i == echo_.settings.channels)
        {
            RunEcho();
        }

        ChannelFrame(channels_[i]);
        mixed = mixed || channels_[i].sounding;
    }

    if (echo_.on && echo_.settings.channels >= channels_.size())
    {
        RunEcho();
    }

    MixOutput(mixed);
    ++frames_;
}

void Player::SetVolume(uint8_t volume)
{
    settings_.volume = volume;
}

uint64_t Player::Frames() const
{
    return frames_;
}

MixerRate Player::Rate() const
{
    return rate_;
}

uint32_t Player::FrameSamples() const
{
    return agblib::gax::FrameSamples(rate_);
}

const Sequencer& Player::State() const
{
    return state_;
}

const std::vector<Channel>& Player::Channels() const
{
    return channels_;
}

PlayedWave Player::Played(const Channel& ch) const
{
    const Wave wave = ReadWave(rom_, song_.waves, rom_.U8(ch.instrument + kInstrumentWaves + ch.wave_slot));
    const WaveSettings settings = ReadWaveSettings(rom_, ch.instrument, ch.wave_slot, build_.layout);
    PlayedWave played;
    played.points = wave.points;
    played.size = wave.size;
    played.start = settings.start;
    played.fine_tune = settings.fine_tune;
    if (ch.window_on)
    {
        played.window = true;
        played.loop_start = played.start;
        played.loop_end = played.start + uint32_t(settings.window);
    }
    else if (!settings.modulate && int32_t(settings.loop_start) < int32_t(settings.loop_end))
    {
        played.loop_start = settings.loop_start;
        played.loop_end = settings.loop_end;
        played.ping_pong = settings.ping_pong;
    }

    return played;
}

uint32_t Player::Passes() const
{
    return passes_;
}

uint32_t Player::EchoChannels() const
{
    return echo_.on ? echo_.settings.channels : 0;
}

std::optional<EchoSettings> Player::Echo() const
{
    if (!echo_.on)
    {
        return std::nullopt;
    }

    return echo_.settings;
}

int Player::VolumeShift() const
{
    if (build_.mixer == Mixer::kSignedPoints)
    {
        return 0;
    }

    if (song_.volume > kTwoBitVolume)
    {
        return 2;
    }

    return song_.volume > kOneBitVolume ? 1 : 0;
}

uint32_t Player::OutputGain() const
{
    return output_gain_;
}

int Player::Order() const
{
    return state_.place;
}

int Player::Row() const
{
    return state_.step;
}

int Player::TickCount() const
{
    return state_.tick;
}

uint64_t Player::HeldSamples() const
{
    return held_samples_;
}

const std::vector<std::string>& Player::Warnings() const
{
    return warnings_;
}

uint32_t Player::Unmodelled() const
{
    return unmodelled_;
}

void Player::SongStep()
{
    if (!state_.active)
    {
        return;
    }

    // A step's frames count down. A speed of 0 stops the steps.
    const bool counting = (state_.speed & 0xFF) != 0;
    if (counting && build_.clears_ended)
    {
        state_.ended = false;
    }

    const bool waits = build_.unsigned_countdowns ? state_.tick != 0 : state_.tick > 0;
    if (!counting || waits)
    {
        state_.tick = int8_t(uint8_t(state_.tick) - 1);
        state_.step_now = false;
        state_.ended = state_.ended || !counting;
        return;
    }

    // The next step. After a pattern break it's the first of the next pattern.
    if (state_.pattern_break)
    {
        state_.pattern_break = false;
        state_.step = int16_t(song_.steps);
    }
    else
    {
        state_.step = int16_t(state_.step + 1);
    }

    // Two speeds take turns.
    if ((state_.speed >> 8) != 0)
    {
        state_.speed = uint16_t((state_.speed >> 8) | ((state_.speed & 0xFF) << 8));
    }

    const int32_t tick = int32_t(settings_.speed_offset) - 1 + int32_t(state_.speed & 0xFF);
    state_.tick = int8_t(uint8_t(std::max<int32_t>(tick, 0)));

    // The next pattern, and at the tables' end the song's restart.
    state_.new_pattern = state_.step >= int32_t(song_.steps);
    if (state_.new_pattern)
    {
        state_.step = 0;
        state_.place = int16_t(state_.place + 1);
        if (state_.place >= int32_t(song_.length))
        {
            state_.ended = true;
            state_.place = int16_t(song_.restart);
            ++passes_;
        }
    }

    state_.step_now = true;
    state_.ended = state_.ended || (state_.speed & 0xFF) == 0;
}

void Player::ChannelFrame(Channel& ch)
{
    // A delayed note starts once its frames have passed. Then the step, if the frame starts one.
    if (state_.active)
    {
        if (ch.delay != 0)
        {
            ch.delay = int16_t(ch.delay - 1);
            if (ch.delay == 0)
            {
                ReadStep(ch, true);
            }
        }

        if (state_.speed != 0 && state_.step_now)
        {
            ReadStep(ch, false);
        }
    }

    // The performance list: a row every perf_speed frames, until the list's end clears the speed.
    if (ch.instrument != 0 && ch.perf_timer == 0)
    {
        if (ch.perf_speed != 0)
        {
            PerfRow(ch);
            ch.perf_timer = uint8_t(ch.perf_speed - 1);
        }
    }
    else
    {
        ch.perf_timer = uint8_t(ch.perf_timer - 1);
    }

    Update(ch);
    Mix(ch);
}

void Player::ReadStep(Channel& ch, bool delayed)
{
    ch.volume_slide = 0;
    ch.pitch_slide = 0;
    ch.delay = 0;

    Step step;
    if (delayed)
    {
        step.note = ch.delayed_note;
        step.instrument = ch.delayed_instrument;
    }
    else
    {
        // A new pattern starts at the address that the channel's table gives.
        if (state_.new_pattern)
        {
            const gax::Order order = ReadOrder(rom_, ch.table, uint32_t(state_.place));
            const uint32_t pattern = song_.patterns + order.pattern;
            ch.rest = 0;
            ch.empty_pattern = rom_.U8(pattern) != 0;
            ch.next_step = pattern + 1;
        }

        if (ch.empty_pattern)
        {
            return;
        }

        if (ch.rest != 0)
        {
            --ch.rest;
            return;
        }

        // The step's bytes, in one of five forms.
        const uint32_t at = ch.next_step;
        const uint8_t first = rom_.U8(at);
        if (first == kStepRest)
        {
            ch.rest = uint8_t(rom_.U8(at + 1) - 1);
            ch.next_step = at + 2;
            return;
        }

        if (first == kStepEmpty)
        {
            ch.next_step = at + 1;
            return;
        }

        if ((first & kStepShort) != 0 && (first & 0x7F) <= kLastShortNote)
        {
            step = {uint8_t(first & 0x7F), rom_.U8(at + 1), 0, 0};
            ch.next_step = at + 2;
        }
        else if ((first & kStepShort) != 0)
        {
            step = {kNoNote, 0, rom_.U8(at + 1), rom_.U8(at + 2)};
            ch.next_step = at + 3;
        }
        else
        {
            step = {first, rom_.U8(at + 1), rom_.U8(at + 2), rom_.U8(at + 3)};
            ch.next_step = at + 4;
        }

        // A delayed note waits with its instrument. The step's effect is the delay alone.
        if (step.effect == kStepExtended && (step.operand >> 4) == kExtendedDelay)
        {
            ch.delay = int16_t(step.operand & 0xF);
            ch.delayed_note = step.note;
            ch.delayed_instrument = step.instrument;
            return;
        }
    }

    // The note. A slide to a note keeps the pitch and the release as they are.
    if (step.effect != kStepSlideToNote)
    {
        if (step.note == kNoteOff)
        {
            // An instrument whose envelope has no sustain point stops at once.
            if (ch.instrument != 0 &&
                rom_.U8(rom_.U32(ch.instrument + instruments_.envelope) + kEnvelopeSustain) == kNoPoint)
            {
                EndSound(ch);
                if (!build_.release_keeps_instrument)
                {
                    ch.instrument = 0;
                }
            }

            ch.released = true;
        }
        else if (step.note >= kFirstNote)
        {
            ch.pitch = NotePitch(step.note);
            ch.released = false;
        }
    }

    // The instrument starts its envelope, its vibrato and its performance list.
    if (step.instrument != 0)
    {
        const uint32_t instrument = rom_.U32(song_.instruments + uint32_t(step.instrument) * 4);
        ch.instrument = instrument;
        ch.envelope_frame = 0;
        ch.vibrato_place = 0;
        ch.vibrato_wait = rom_.U8(instrument + kInstrumentVibratoWait);
        ch.perf_row = 0;
        ch.perf_timer = 0;
        ch.jump_count = 0;
        ch.step_volume = kFullVolume;
        ch.released = false;
        ch.slide_step = 0;
        ch.slide_target = 0;
        ch.perf_speed = rom_.U8(instrument + instruments_.perf_speed);
        if (rom_.U8(instrument + kInstrumentEmpty) != 0)
        {
            ch.instrument = 0;
        }

        ++ch.starts;
    }

    StepEffect(ch, step.effect, step.operand, step.note);
}

void Player::StepEffect(Channel& ch, uint8_t effect, uint8_t operand, uint8_t note)
{
    switch (effect)
    {
    case kStepSlideUp:
        ch.pitch_slide = int16_t(operand);
        break;
    case kStepSlideDown:
        ch.pitch_slide = int16_t(-int32_t(operand));
        break;
    case kStepSlideToNote:
        // The driver takes the target from the step's note even where the step has none.
        if (operand != 0)
        {
            ch.slide_target = NotePitch(note);
            ch.slide_step = int16_t((int32_t(ch.slide_target) - int32_t(ch.pitch)) / int32_t(operand));
        }

        break;
    case kStepTwoSpeeds:
        state_.speed = uint16_t((operand >> 4) | ((operand & 0xF) << 8));
        state_.tick = int8_t(uint8_t((operand >> 4) - 1));
        break;
    case kStepVolumeUp:
        ch.volume_slide = int16_t(operand);
        break;
    case kStepVolumeDown:
        ch.volume_slide = int16_t(-int32_t(operand));
        break;
    case kStepVolume:
        ch.step_volume = operand;
        break;
    case kStepBreak:
        state_.pattern_break = true;
        break;
    case kStepSpeed:
        state_.speed = operand;
        state_.tick = int8_t(uint8_t(operand - 1));
        break;
    default:
        break;
    }
}

void Player::PerfRow(Channel& ch)
{
    // The list's end stops the rows. The channel plays on as the last row left it.
    if (ch.perf_row >= rom_.U8(ch.instrument + instruments_.perf_rows))
    {
        ch.perf_speed = 0;
        return;
    }

    const uint32_t row = rom_.U32(ch.instrument + instruments_.perf_list) + uint32_t(ch.perf_row) * kPerfRowSize;
    ++ch.perf_row;

    // A row with a note sets the pitch, and with a wave slot it starts the wave too.
    const uint8_t note = rom_.U8(row);
    if (note != 0)
    {
        ch.perf_pitch = NotePitch(note);
        ch.fixed = rom_.U8(row + kPerfRowFixed);
        const uint8_t slot = rom_.U8(row + kPerfRowWave);
        if (slot != 0)
        {
            StartWave(ch, uint8_t(slot - 1));
        }
    }

    // The row's slides last until the next row.
    ch.perf_volume_slide = 0;
    ch.perf_pitch_slide = 0;
    for (uint32_t column = 0; column < 2; ++column)
    {
        const uint32_t effect = row + kPerfRowEffects + column * 2;
        PerfEffect(ch, rom_.U8(effect + 1), rom_.U8(effect));
    }
}

void Player::StartWave(Channel& ch, uint8_t slot)
{
    const WaveSettings settings = ReadWaveSettings(rom_, ch.instrument, slot, build_.layout);
    const uint32_t start = settings.start;
    ch.wave_slot = slot;
    ++ch.wave_starts;
    ch.direction = 1;
    ch.perf_volume = kFullVolume;
    ch.window_on = false;
    ch.position = Place(start);
    if (MovesWindow(settings))
    {
        const Window window = StartWindow(settings);
        ch.window_on = true;
        ch.window_place = window.place;
        ch.window_timer = window.timer;
        ch.window_direction = window.direction;
    }
}

void Player::PerfEffect(Channel& ch, uint8_t effect, uint8_t operand)
{
    switch (effect)
    {
    case kPerfSlideUp:
        ch.perf_pitch_slide = int16_t(operand);
        break;
    case kPerfSlideDown:
        ch.perf_pitch_slide = int16_t(-int32_t(operand));
        break;
    case kPerfJump:
        // A counted jump is taken until its count runs out. Without a count, a jump is always taken.
        if (ch.jump_count != 0)
        {
            --ch.jump_count;
            if (ch.jump_count == 0)
            {
                break;
            }
        }

        ch.perf_row = operand;
        break;
    case kPerfJumpCount:
        if (ch.jump_count == 0)
        {
            ch.jump_count = operand != 0 ? uint8_t(operand + 1) : uint8_t(0);
        }

        break;
    case kPerfVolumeUp:
        ch.perf_volume_slide = int16_t(operand);
        break;
    case kPerfVolumeDown:
        ch.perf_volume_slide = int16_t(-int32_t(operand));
        break;
    case kPerfVolume:
        ch.perf_volume = operand;
        break;
    case kPerfSpeed:
        ch.perf_speed = operand;
        break;
    default:
        break;
    }
}

void Player::Update(Channel& ch)
{
    if (ch.instrument != 0)
    {
        ch.envelope_level = EnvelopeLevel(ch, rom_.U32(ch.instrument + instruments_.envelope));

        // The vibrato waits, then turns through the sine wave.
        const uint8_t depth = rom_.U8(ch.instrument + kInstrumentVibratoDepth);
        ch.vibrato = 0;
        if (depth != 0)
        {
            const bool waits = build_.unsigned_countdowns ? ch.vibrato_wait != 0 : int8_t(ch.vibrato_wait) > 0;
            if (waits)
            {
                --ch.vibrato_wait;
            }
            else
            {
                ch.vibrato_place =
                    uint16_t((ch.vibrato_place + rom_.U8(ch.instrument + kInstrumentVibratoSpeed)) & 0x3F);
            }

            ch.vibrato = int16_t((int32_t(VibratoLevel(ch.vibrato_place)) * int32_t(depth)) >> 8);
        }

        if (ch.window_on)
        {
            MoveWindow(ch);
        }
    }

    // The slides of the two volumes and the two pitches.
    ch.step_volume = HeldVolume(int32_t(ch.volume_slide) + ch.step_volume);
    ch.perf_volume = HeldVolume(int32_t(ch.perf_volume_slide) + ch.perf_volume);
    ch.pitch = int16_t(ch.pitch + ch.pitch_slide);
    ch.perf_pitch = int16_t(ch.perf_pitch + ch.perf_pitch_slide);

    // The slide to a note ends once the pitch is on the target's other side. A pitch that comes from below stops a
    // frame after it reaches the target.
    if (ch.slide_step != 0)
    {
        const bool below_before = int32_t(ch.slide_target) - int32_t(ch.pitch) < 0;
        ch.pitch = int16_t(ch.pitch + ch.slide_step);
        const bool below_after = int32_t(ch.slide_target) - int32_t(ch.pitch) < 0;
        if (below_before != below_after)
        {
            ch.slide_step = 0;
            ch.pitch = ch.slide_target;
            ch.slide_target = 0;
        }
    }
}

uint8_t Player::EnvelopeLevel(Channel& ch, uint32_t envelope)
{
    const auto point = [envelope](uint32_t index)
    {
        return envelope + kEnvelopePoints + index * kEnvelopePointSize;
    };
    const auto frame_of = [this, &point](uint32_t index)
    {
        return rom_.U16(point(index));
    };
    const uint16_t frame = ch.envelope_frame;
    ch.envelope_frame = uint16_t(frame + 1);

    // The sustain point holds the envelope until the note's release.
    const uint8_t sustain = rom_.U8(envelope + kEnvelopeSustain);
    if (sustain != kNoPoint && !ch.released && frame == frame_of(sustain))
    {
        ch.envelope_frame = frame;
    }

    // The last point holds the envelope too. At a level of 0 it ends the sound, unless a loop ends there or later.
    const uint32_t last = uint32_t(rom_.U8(envelope + kEnvelopeCount)) - 1;
    const uint8_t loop_start = rom_.U8(envelope + kEnvelopeLoopStart);
    const uint8_t loop_end = rom_.U8(envelope + kEnvelopeLoopEnd);
    if (frame >= frame_of(last))
    {
        if (rom_.U8(point(last) + kPointLevel) == 0 && (loop_end == kNoPoint || int32_t(loop_end) < int32_t(last)))
        {
            EndSound(ch);
        }

        ch.envelope_frame = frame;
    }

    // The loop runs until the release.
    if (!ch.released && loop_start != kNoPoint && loop_end != kNoPoint && frame == frame_of(loop_end))
    {
        ch.envelope_frame = frame_of(loop_start);
    }

    // The level at the frame: a point's, or the level before it plus the slope's share.
    uint32_t index = 0;
    while (frame_of(index) < frame && index < kMostPoints)
    {
        ++index;
    }

    if (frame == frame_of(index))
    {
        return rom_.U8(point(index) + kPointLevel);
    }

    const int32_t slope = int16_t(rom_.U16(point(index) + kPointSlope));
    const uint32_t before = point(index - 1);

    return uint8_t((((int32_t(frame) - int32_t(rom_.U16(before))) * slope) >> 8) + rom_.U8(before + kPointLevel));
}

void Player::MoveWindow(Channel& ch)
{
    // The place in the wave moves with the window.
    Window window{ch.window_place, ch.window_direction, ch.window_timer};
    const int32_t before = window.place;
    const bool moved = StepWindow(ReadWaveSettings(rom_, ch.instrument, ch.wave_slot, build_.layout), window,
                                  build_.unsigned_countdowns);
    ch.window_place = window.place;
    ch.window_direction = window.direction;
    ch.window_timer = window.timer;
    if (moved)
    {
        ch.position = int32_t(uint32_t(ch.position) - uint32_t(Place(uint32_t(before))) +
                              uint32_t(Place(uint32_t(ch.window_place))));
    }
}

void Player::EndSound(Channel& ch)
{
    ch.perf_pitch = kNoPerfPitch;
    ch.perf_pitch_slide = 0;
}

void Player::MarkUnmodelled(const std::string& text)
{
    Warn(text);
    if (unmodelled_frame_ != frames_)
    {
        unmodelled_frame_ = frames_;
        ++unmodelled_;
    }
}

void Player::Warn(const std::string& text)
{
    if (std::find(warnings_.begin(), warnings_.end(), text) == warnings_.end())
    {
        warnings_.push_back(text);
    }
}

} // namespace agblib::gax
