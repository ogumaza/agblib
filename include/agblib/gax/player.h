// SPDX-License-Identifier: MIT

// A model of the GAX Sound Engine's player, for the builds from 3.01 on and the builds before 3.0 that FindBuild() has:
// the steps of a song's patterns, the instruments' performance lists and envelopes, and the mixer. The model keeps the
// driver's variables and steps them as the driver's code does, a frame at a time, and mixes each frame's bytes for
// FIFO A as the driver's mixer does. The fields of Build give the differences of the builds.

#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <string>
#include <vector>

#include "xsflib/known_bugs.h"

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/song.h"

namespace agblib::gax
{

// The pitches of a semitone. A pitch counts from the note kFirstNote. The pitch kPitchC8 plays a wave at 16 times
// 8372.02 Hz, and a wave recorded at 8372.02 Hz sounds as recorded at the pitch four octaves below it.
constexpr int kSemitonePitches = 32;
constexpr int kOctavePitches = 12 * kSemitonePitches;
constexpr int kTopPitch = 0xEF1;

// The highest pitch of the builds before 3.0, which hold the pitch as an unsigned number: a pitch below 0 plays it.
constexpr uint32_t kTopUnsignedPitch = 0xEF3;

// The value of a channel's performance pitch while the channel plays nothing.
constexpr int16_t kNoPerfPitch = int16_t(0x8AD0);

// The bits of a place in a wave below a point: the mixer counts in 2048ths of a point.
constexpr int kPlaceShift = 11;

// The speed that a song starts with: the frames of a step.
constexpr uint16_t kStartSpeed = 6;

// The gain of the output stage of the builds before 3.0 at which the output is the sum: the gain is in 1024ths.
constexpr uint32_t kUnitGain = 0x400;

// The table of the mixer's rates of a wave for the pitches of the octave from 0xC00 on, in 2048ths of a hertz. The
// driver halves a rate for each octave below, and doubles it for the pitches above the octave.
uint32_t PitchRate(int index);

// The level of the vibrato's sine wave at `place`: the driver's table has 64 levels a turn, up to 127.
int8_t VibratoLevel(int place);

// Returns the address of the table of the rates of the pitches up to kTopUnsignedPitch, a word each in 2048ths of a
// hertz, that the builds before 3.0 keep in the image, or 0 if `rom` has none. The rates of the pitches below 0xD80
// are those of PitchRate(). Above them, the table keeps the bit that PitchRate() doubled away.
uint32_t FindPitchTable(const Rom& rom);

// Returns the gain of the output stage of the builds before 3.0 for `song` with `settings`, where the song's mixer runs
// `mixer_channels` channels: kUnitGain for a single channel in all, and (channels + 8) << 6 for more. The channels of
// the sound effects count where the game passes a set of them.
uint32_t OutputGainFor(uint32_t mixer_channels, const Song& song, const PlayerSettings& settings);

// Returns the volume at which the mixer of the builds before 3.0 plays a channel, in 256ths: the envelope's level
// `envelope`, where kFullVolume plays as 0x100, times each of `factors` that isn't kFullVolume, then times the song's
// volume `song_volume`. Each product drops its low 8 bits. The factors are the channel's volumes of the performance
// list, of the step and of the game, and the music's volume.
uint32_t SignedMixVolume(uint8_t envelope, const std::array<uint8_t, 4>& factors, uint16_t song_volume);

// A channel: the driver's record, at the record's offsets, and what a conversion follows of a note.
struct Channel
{
    bool empty_pattern = false;        // 0x02: the pattern has no step
    uint8_t rest = 0;                  // 0x03: the empty steps left of a run
    uint8_t wave_slot = 0;             // 0x04: from 0
    int8_t direction = 1;              // 0x05: of a loop that plays forwards and backwards, -1 or -2 backwards
    bool window_on = false;            // 0x06: a window moves through the wave
    int8_t window_direction = 1;       // 0x07
    uint8_t window_timer = 0;          // 0x08: the frames to the window's next move
    uint8_t vibrato_wait = 0;          // 0x09
    uint8_t envelope_level = 0;        // 0x0A
    uint8_t perf_volume = 0;           // 0x0B: the performance list's volume
    uint8_t volume = kFullVolume;      // 0x0C: the channel's volume, which a game can set
    int16_t perf_pitch = kNoPerfPitch; // 0x0E: the pitch of the list's row, or kNoPerfPitch
    int16_t vibrato = 0;               // 0x10: what the vibrato adds to the pitch
    uint8_t perf_speed = 0;            // 0x12: the frames of a row of the list, or 0 once the list has ended
    uint8_t fixed = 0;                 // 0x13: the row's pitch plays alone
    uint8_t step_volume = kFullVolume; // 0x14
    uint8_t perf_timer = 0;            // 0x15: the frames to the list's next row
    uint8_t jump_count = 0;            // 0x16: the jumps left of the list's counted jump
    bool released = false;             // 0x17: a note-off has passed
    int16_t volume_slide = 0;          // 0x18
    int16_t pitch_slide = 0;           // 0x1A
    int16_t perf_volume_slide = 0;     // 0x1C
    int16_t perf_pitch_slide = 0;      // 0x1E
    int16_t slide_target = 0;          // 0x20: the pitch that a slide to a note ends at
    int16_t slide_step = 0;            // 0x22: what a frame adds to the pitch on the way there
    int16_t delay = 0;                 // 0x24: the frames before a delayed note starts
    uint16_t perf_row = 0;             // 0x26: the list's next row
    uint16_t envelope_frame = 0;       // 0x28
    uint16_t vibrato_place = 0;        // 0x2A
    uint32_t instrument = 0;           // 0x2C: the instrument's address, or 0
    uint32_t next_step = 0;            // 0x30: the address of the pattern's next step
    uint32_t table = 0;                // 0x34: the channel's pattern table
    int32_t position = 0;              // 0x38: the place in the wave
    int32_t window_place = 0;          // 0x3C: the window's first point
    int16_t pitch = 0;                 // 0x44: the note's pitch with its slides
    uint8_t delayed_note = 0;          // 0x46
    uint8_t delayed_instrument = 0;    // 0x47

    // What the driver doesn't keep. `starts` counts the steps that started an instrument, and `wave_starts` the
    // rows of a performance list that started a wave. The other three are the last frame's: whether the mixer played
    // the channel, the mixer's step in 2048ths of a point a sample, and the volume that the mixer played the channel
    // at.
    uint32_t starts = 0;
    uint32_t wave_starts = 0;
    bool sounding = false;
    uint32_t step = 0;
    uint32_t mix_volume = 0;
};

// The player's variables for a song, at the offsets of the driver's record.
struct Sequencer
{
    bool active = true;   // 0x12
    int16_t place = -1;   // 0x0C: the place in the pattern tables
    int16_t step = 20000; // 0x0E: the step in the pattern. The start value makes the first frame start a pattern
    uint16_t speed = kStartSpeed; // 0x10: the frames of a step, and above them the speed that takes the next turn
    int8_t tick = 0;              // 0x14: the frames to the next step
    bool step_now = false;        // 0x15: this frame starts a step
    bool new_pattern = false;     // 0x16: this frame starts a pattern
    uint8_t volume = kFullVolume; // 0x17: the music's volume, which a game can set
    bool ended = false;           // 0x19: the frame went past the pattern tables' end, or the speed is 0
    bool pattern_break = false;   // 0x1A: the next step starts the next pattern
};

// The part of a wave that the mixer plays for a channel.
struct PlayedWave
{
    auto operator<=>(const PlayedWave&) const = default;

    uint32_t points = 0;     // the address of the wave's first point
    uint32_t size = 0;       // the wave's points
    uint32_t start = 0;      // the first point played
    uint32_t loop_start = 0; // the loop, up to loop_end. Both are 0 for a wave that plays once
    uint32_t loop_end = 0;
    bool ping_pong = false; // the loop plays forwards and backwards in turn
    bool window = false;    // a window moves through the wave. The loop is then the window's first place
    int16_t fine_tune = 0;  // in kSemitonePitches
};

// A window that moves through a wave: its first point, the way it moves (1 or -1) and the frames to its next move.
struct Window
{
    auto operator<=>(const Window&) const = default;

    int32_t place = 0;
    int8_t direction = 1;
    uint8_t timer = 0;
};

// Returns true if a wave with `settings` plays a moving window: the wave modulates, and has a loop to move in, a
// window's size, a step above 0 and a count of frames.
bool MovesWindow(const WaveSettings& settings);

// Returns the window that a wave with `settings` starts with, at the wave's start. MovesWindow() has to be true.
Window StartWindow(const WaveSettings& settings);

// Runs a frame of `window`, as the driver does in each frame of a channel before the mix: counts the timer down, and
// moves the window by its step when the timer runs out. The window turns round where its next move would leave the
// loop. `unsigned_timer` is Build::unsigned_countdowns. Returns true if the window moved.
bool StepWindow(const WaveSettings& settings, Window& window, bool unsigned_timer = false);

// Plays a song as the game's driver does, a frame at a time.
class Player
{
public:
    // Keeps a reference to `rom`. The ROM has to outlive this. `build` is the build of the game's copy of the library,
    // or null for NewestBuild(). `bugs` says which of the known bugs (gax/known_bugs.h) the mixer plays.
    Player(const Rom& rom, const Song& song, const PlayerSettings& settings = {}, const Build* build = nullptr,
           xsflib::KnownBugs bugs = {});

    // Returns false if the song has no channel or no pattern table.
    bool Valid() const;

    // Runs a frame: the driver's play routine does the same at each of the game's calls.
    void Frame();

    // Returns the bytes for FIFO A that the last frame mixed.
    const std::vector<int8_t>& Output() const;

    // Sets the music's volume for the frames from the next on, after any rise (PlayerSettings::volume_rise). The
    // driver takes the volume from the game's parameters at each call of its play routine.
    void SetVolume(uint8_t volume);

    // Returns the frames run so far.
    uint64_t Frames() const;

    // Returns the mixer's rate, and its samples a frame.
    MixerRate Rate() const;
    uint32_t FrameSamples() const;

    const Sequencer& State() const;
    const std::vector<Channel>& Channels() const;

    // Return the place in the pattern tables, the step in the pattern and the frames to the next step.
    int Order() const;
    int Row() const;
    int TickCount() const;

    // Returns the wave that the mixer played for `ch` in the last frame. The channel has to be `sounding`.
    PlayedWave Played(const Channel& ch) const;

    // Returns how often the song has gone past its pattern tables' end.
    uint32_t Passes() const;

    // Returns the count of channels that play into the song's echo, from the first, or 0 for a song without an echo.
    uint32_t EchoChannels() const;

    // Returns the bits that the driver drops from a channel's volume before the mixer: 0 for a song's volume up to
    // kSongVolume, 1 up to twice that, and 2 above. The builds before 3.0 drop none.
    int VolumeShift() const;

    // Returns the gain of the output stage of the builds before 3.0, in 1024ths: the output is a sum times the gain,
    // held to a signed byte. The other builds have no gain, and this returns 0.
    uint32_t OutputGain() const;

    // Returns the samples of the output, from the first frame, whose sum the output stage held to a byte.
    uint64_t HeldSamples() const;

    const std::vector<std::string>& Warnings() const;

    // Returns the frames in which the model met a path of the driver that it doesn't follow. Warnings() names each.
    uint32_t Unmodelled() const;

private:
    // The echo: its buffer of the mix, which the driver keeps as halfwords, and its taps, in halfwords back from the
    // place that the next sample writes.
    struct Echo
    {
        bool on = false;
        uint32_t channels = 0; // the channels that play into the echo
        std::vector<uint16_t> buffer;
        uint32_t place = 0;
        std::array<uint32_t, kEchoTaps> delays = {};
        std::array<int32_t, kEchoTaps> levels = {};
    };

    // The arguments of the driver's routines that mix a voice: the address that the place counts from, the place in
    // 2048ths of a point (negative before the end), the length that the place goes back by at the end, the volume and
    // the step.
    struct Voice
    {
        uint32_t base = 0;
        int32_t place = 0;
        int32_t length = 0;
        uint32_t volume = 0;
        int32_t step = 0;
    };

    // Moves the song on by a frame: counts the step's frames down, and starts the next step, pattern or pass.
    void SongStep();

    // Runs a channel's frame: a delayed note, the step, the performance list, the slides and the mixer.
    void ChannelFrame(Channel& ch);

    // Reads a channel's next step, or starts its delayed note.
    void ReadStep(Channel& ch, bool delayed);

    // Runs the effect of a step.
    void StepEffect(Channel& ch, uint8_t effect, uint8_t operand, uint8_t note);

    // Runs the next row of the channel's performance list.
    void PerfRow(Channel& ch);

    // Starts wave slot `slot`, from 0, of the channel's instrument.
    void StartWave(Channel& ch, uint8_t slot);

    // Runs one of a row's two effects.
    void PerfEffect(Channel& ch, uint8_t effect, uint8_t operand);

    // Runs a frame of the envelope, the vibrato, the window and the slides.
    void Update(Channel& ch);

    // Returns the envelope's level for the frame, and moves the envelope on.
    uint8_t EnvelopeLevel(Channel& ch, uint32_t envelope);

    // Moves the window of a channel's wave when its timer runs out.
    void MoveWindow(Channel& ch);

    // Mixes a channel's wave into the frame's mix: works out the mixer's step and volume, mixes the samples, and moves
    // the channel's place on.
    void Mix(Channel& ch);

    // Starts a channel's frame in the mixer. Returns false where the channel plays nothing. Otherwise reads its wave
    // and the wave's settings, and sets the mixer's step from the pitch: the list's row, the vibrato, the wave's fine
    // tune, and unless the row fixes the pitch, the note and the pattern's transposition.
    bool StartVoice(Channel& ch, Wave& wave, WaveSettings& settings);

    // The frame and the mixer of the builds before 3.0 (Mixer::kSignedPoints).
    void SignedFrame();
    void MixSigned(Channel& ch, const Wave& wave, const WaveSettings& settings);

    // Mixes the samples of a channel's wave from the frame's sample `done` on, forwards or backwards, as the driver's
    // routine in ARM code does. Stops at the end of the frame, or where the place passes `end` and `wrap` is 0.
    // Returns the next sample of the frame.
    uint32_t MixSignedRun(uint32_t points, int32_t& place, int32_t end, int32_t wrap, int32_t step, uint32_t volume,
                          bool backwards, bool add, uint32_t done);

    // Returns the length of the part from `base` back to the silent points that the driver reads past the end of a
    // wave without a loop.
    int32_t SilenceLength(uint32_t base);

    // Mix the samples of a voice into the frame's mix: forwards with a loop, or forwards and backwards in turn.
    // Leave `voice` as the driver's routines leave it.
    void MixForward(Voice& voice);
    void MixPingPong(Voice& voice);

    // Adds the two samples of `points`, the bytes of two points, at `volume` to the mix's word `word`.
    void MixPair(uint32_t word, uint32_t points, uint32_t volume);

    // Returns the byte at `address`, as the mixer reads it.
    uint32_t Point(uint32_t address);

    // Sets the echo up from the song's header, or from its list of handlers before 3.0.
    void SetUpEcho();
    void SetUpSignedEcho();

    // Runs the echo over the mix: adds the taps of the buffer, and stores the result in the buffer.
    void RunEcho();
    void RunSignedEcho();

    // Moves the echo's place to the next sample's, back to 0 at the buffer's end, and returns the sum of the taps
    // there: each tap reads the buffer where the place is less the tap's delay. The third tap plays without its level.
    int32_t NextEchoTaps();

    // Turns the mix into the frame's bytes. Without a channel mixed, the bytes are 0.
    void MixOutput(bool mixed);

    // Return and set the halfword `sample` of the mix.
    uint16_t MixSample(uint32_t sample) const;
    void SetMixSample(uint32_t sample, uint16_t value);

    // Returns the mixer's step for `pitch`.
    uint32_t MixerStep(int32_t pitch) const;

    // Stops the channel's sound, as the driver does at an envelope's end and at a wave's end.
    void EndSound(Channel& ch);

    void Warn(const std::string& text);

    // Warns of a path of the driver that the model doesn't follow, and counts the frame.
    void MarkUnmodelled(const std::string& text);

    const Rom& rom_;
    Song song_;
    PlayerSettings settings_;
    std::vector<uint32_t> rise_; // the music's volume at each frame of the game's rise after init
    Build build_;
    InstrumentLayout instruments_;
    uint32_t pitch_table_ = 0; // FindPitchTable()'s, for Mixer::kSignedPoints
    xsflib::KnownBugs bugs_;
    MixerRate rate_;
    uint32_t rate_reciprocal_ = 0;
    Sequencer state_;
    std::vector<Channel> channels_;
    uint64_t frames_ = 0;
    uint32_t passes_ = 0;
    std::vector<std::string> warnings_;
    uint32_t unmodelled_ = 0;
    uint64_t unmodelled_frame_ = UINT64_MAX;

    // The frame's mix: two samples a word, the even one in the low halfword, as the driver adds them. The sum of the
    // channels' volumes that the output takes off, and the frame's bytes.
    std::vector<uint32_t> mix_;
    uint16_t mix_volume_ = 0;
    std::vector<int8_t> output_;
    uint64_t held_samples_ = 0;
    Echo echo_;

    // Before 3.0: the channel that the frame mixes first writes the sums in place of adding to them. The count of
    // channels that the mixer runs, and the output's gain.
    bool first_writer_ = false;
    uint32_t mixer_channels_ = 0;
    uint32_t output_gain_ = 0;
};

} // namespace agblib::gax
