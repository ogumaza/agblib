// SPDX-License-Identifier: MIT

// The readers of a GAX song's data: the pattern tables, the patterns' steps, the instruments with their envelopes,
// performance lists and wave settings, and the table of waves.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"

namespace agblib::gax
{

// An entry of a channel's pattern table.
struct Order
{
    uint16_t pattern = 0; // the pattern's offset from the song's address for patterns
    int8_t transpose = 0; // the semitones that the pattern's notes play higher
};

// Returns entry `place` of the pattern table at `table`.
Order ReadOrder(const Rom& rom, uint32_t table, uint32_t place);

// The notes of a step. A note from kFirstNote on plays the pitch of that many semitones.
constexpr uint8_t kNoNote = 0;
constexpr uint8_t kNoteOff = 1;
constexpr uint8_t kFirstNote = 2;

// The effects of a step. The driver ignores the other numbers.
constexpr uint8_t kStepSlideUp = 0x1;     // raises the pitch by the operand each frame, in kSemitonePitches
constexpr uint8_t kStepSlideDown = 0x2;   // lowers the pitch by the operand each frame
constexpr uint8_t kStepSlideToNote = 0x3; // moves the pitch to the step's note over the operand's frames
constexpr uint8_t kStepTwoSpeeds = 0x7;   // sets two speeds that take turns: the high 4 bits first
constexpr uint8_t kStepVolumeUp = 0xA;    // raises the step volume by the operand each frame
constexpr uint8_t kStepVolumeDown = 0xB;  // lowers the step volume by the operand each frame
constexpr uint8_t kStepVolume = 0xC;      // sets the step volume
constexpr uint8_t kStepBreak = 0xD;       // ends the pattern after this step, on every channel
constexpr uint8_t kStepExtended = 0xE;    // with kExtendedDelay in the operand's high 4 bits: the note's delay
constexpr uint8_t kStepSpeed = 0xF;       // sets the frames of a step
constexpr uint8_t kExtendedDelay = 0xD;

// A step of a pattern.
struct Step
{
    auto operator<=>(const Step&) const = default;

    uint8_t note = kNoNote;
    uint8_t instrument = 0; // from 1, or 0 for none
    uint8_t effect = 0;
    uint8_t operand = 0;
};

// The bytes of a pattern. A pattern starts with a byte that is not 0 if the pattern is empty: nothing follows it.
// Then each step is one of these:
//   0x80              an empty step
//   0xFF count        `count` empty steps
//   0x80 | note, instrument            for a note up to kLastShortNote
//   0x80 | above kLastShortNote, effect, operand
//   note, instrument, effect, operand  with the first byte below 0x80
constexpr uint8_t kStepEmpty = 0x80;
constexpr uint8_t kStepRest = 0xFF;
constexpr uint8_t kStepShort = 0x80;
constexpr uint8_t kLastShortNote = 0x79;

// Decodes the pattern at `address` into `count` steps. Returns false if the pattern leaves the ROM. A run of empty
// steps with a length of 0 plays as 256 steps, as the driver plays it. A run that passes the pattern's end is cut there,
// as the driver cuts it.
bool DecodePattern(const Rom& rom, uint32_t address, uint32_t count, std::vector<Step>& steps);

// A point of a volume envelope, 8 bytes: the frame, the slope from the point before in 256ths of a level a frame,
// and the level.
struct EnvelopePoint
{
    uint16_t frame = 0;
    int16_t slope = 0;
    uint8_t level = 0;
};

// The value of an envelope's sustain point or loop point that stands for none.
constexpr uint8_t kNoPoint = 0xFF;

// The offsets in an envelope: the count of points, the sustain point, the loop's points, then kEnvelopePointSize bytes
// a point. The offsets in a point.
constexpr uint32_t kEnvelopeCount = 0;
constexpr uint32_t kEnvelopeSustain = 1;
constexpr uint32_t kEnvelopeLoopStart = 2;
constexpr uint32_t kEnvelopeLoopEnd = 3;
constexpr uint32_t kEnvelopePoints = 4;
constexpr uint32_t kEnvelopePointSize = 8;
constexpr uint32_t kPointFrame = 0;
constexpr uint32_t kPointSlope = 2;
constexpr uint32_t kPointLevel = 4;

// A volume envelope: a count of points, the sustain point, the loop's first and last points, then the points.
struct Envelope
{
    uint8_t sustain = kNoPoint;
    uint8_t loop_start = kNoPoint;
    uint8_t loop_end = kNoPoint;
    std::vector<EnvelopePoint> points;
};

// The effects of a row of a performance list. The driver ignores the other numbers.
constexpr uint8_t kPerfSlideUp = 0x1;    // raises the row's pitch by the operand each frame
constexpr uint8_t kPerfSlideDown = 0x2;  // lowers the row's pitch by the operand each frame
constexpr uint8_t kPerfJump = 0x5;       // goes to row `operand`
constexpr uint8_t kPerfJumpCount = 0x6;  // sets how often the next jumps are taken
constexpr uint8_t kPerfVolumeUp = 0xA;   // raises the list's volume by the operand each frame
constexpr uint8_t kPerfVolumeDown = 0xB; // lowers the list's volume by the operand each frame
constexpr uint8_t kPerfVolume = 0xC;     // sets the list's volume
constexpr uint8_t kPerfSpeed = 0xF;      // sets the frames of a row

// The offsets in a row of a performance list, kPerfRowSize bytes. Each effect takes two bytes: the operand, then the
// effect's number.
constexpr uint32_t kPerfRowSize = 8;
constexpr uint32_t kPerfRowNote = 0;
constexpr uint32_t kPerfRowFixed = 1;
constexpr uint32_t kPerfRowWave = 2;
constexpr uint32_t kPerfRowEffects = 4;

// A row of an instrument's performance list, 8 bytes: the note, a byte that fixes the pitch, the wave slot, a byte
// of padding, and two effects of an operand and a number each.
struct PerfRow
{
    uint8_t note = 0;      // from kFirstNote, or 0 for no change
    bool fixed = false;    // the row's note is the pitch: the step's note and the transposition don't count
    uint8_t wave_slot = 0; // from 1, or 0 for no change
    std::array<uint8_t, 2> effect = {};
    std::array<uint8_t, 2> operand = {};
};

// The settings of one of an instrument's waves, 24 bytes in the later layout. The offsets are those of the later
// layout (InstrumentLayout gives both).
struct WaveSettings
{
    int16_t fine_tune = 0;      // 0x00: in kSemitonePitches
    bool modulate = false;      // 0x02: a window moves through the wave, and the mixer loops the window
    bool ping_pong = false;     // 0x03: the loop plays forwards and backwards in turn
    uint32_t start = 0;         // 0x04: the first point played
    uint32_t loop_start = 0;    // 0x08
    uint32_t loop_end = 0;      // 0x0C: the point after the loop's last. No loop unless it's above loop_start
    int32_t window = 0;         // 0x10: the points of the window
    int32_t window_step = 0;    // 0x14: the points that the window moves, an unsigned halfword in the later layout
    uint16_t window_frames = 0; // 0x16: the frames between two moves
};

// The offsets in an instrument's header, and its size without the wave settings. The settings of each of the
// instrument's kWaveSlots waves follow the header.
constexpr uint32_t kInstrumentEmpty = 0x00;       // a byte: not 0 for an instrument that plays nothing
constexpr uint32_t kInstrumentWaves = 0x01;       // a byte a slot: the wave's number in the table of waves
constexpr uint32_t kInstrumentVibratoWait = 0x08; // a byte: the frames before the vibrato starts
constexpr uint32_t kInstrumentVibratoDepth = 0x09;
constexpr uint32_t kInstrumentVibratoSpeed = 0x0A;
constexpr uint32_t kInstrumentEnvelope = 0x0C;  // a word: the envelope's address
constexpr uint32_t kInstrumentPerfSpeed = 0x10; // a byte: the frames of a row of the performance list
constexpr uint32_t kInstrumentPerfRows = 0x11;  // a byte: the rows of the list
constexpr uint32_t kInstrumentPerfList = 0x14;  // a word: the list's address
constexpr uint32_t kInstrumentSettings = 0x18;
constexpr uint32_t kWaveSettingsSize = 24;
constexpr int kWaveSlots = 4;

// Where the two layouts of a song place an instrument's fields: the offsets of those that move, the instrument's bytes
// without the settings of its last three slots, and the offsets in a slot's settings. The other fields of the
// header are at the same offsets in both.
struct InstrumentLayout
{
    uint32_t envelope = kInstrumentEnvelope;
    uint32_t perf_speed = kInstrumentPerfSpeed;
    uint32_t perf_rows = kInstrumentPerfRows;
    uint32_t perf_list = kInstrumentPerfList;
    uint32_t settings = kInstrumentSettings; // the first slot's settings
    uint32_t settings_size = kWaveSettingsSize;
    uint32_t size = kInstrumentSettings + kWaveSettingsSize;
    uint32_t fine_tune = 0x00;
    uint32_t modulate = 0x02;
    uint32_t ping_pong = 0x03;
    uint32_t start = 0x04;
    uint32_t loop_start = 0x08;
    uint32_t loop_end = 0x0C;
    uint32_t window = 0x10;
    uint32_t window_step = 0x14;
    uint32_t window_frames = 0x16;
    bool signed_window_step = false; // a signed word, or else an unsigned halfword
};

// Returns where the songs of `layout` place an instrument's fields. In the earlier layout, an instrument has 0x8C
// bytes: the header up to the vibrato, four slots of 28 bytes from 0x0C, then the envelope at 0x7C and the
// performance list's speed, rows and address at 0x84, 0x85 and 0x88.
const InstrumentLayout& InstrumentLayoutOf(Layout layout);

// An instrument.
struct Instrument
{
    uint32_t address = 0;
    bool empty = true;
    std::array<uint8_t, kWaveSlots> waves = {};
    uint8_t vibrato_wait = 0;
    uint8_t vibrato_depth = 0;
    uint8_t vibrato_speed = 0;
    uint8_t perf_speed = 0;
    Envelope envelope;
    std::vector<PerfRow> perf;
    std::array<WaveSettings, kWaveSlots> settings = {};
};

// Reads instrument `number` of the table at `instruments`, in the songs' `layout`. Returns false if the instrument
// isn't whole in the ROM. An instrument that plays nothing reads as `empty`, without an envelope or a list.
bool ReadInstrument(const Rom& rom, uint32_t instruments, uint32_t number, Instrument& instrument,
                    Layout layout = Layout::kHeader);

// Reads the settings of wave slot `slot`, from 0, of the instrument at `instrument`, in the songs' `layout`.
WaveSettings ReadWaveSettings(const Rom& rom, uint32_t instrument, uint32_t slot, Layout layout = Layout::kHeader);

// A wave: the address of its first point and its points.
struct Wave
{
    uint32_t points = 0;
    uint32_t size = 0;
};

// Returns wave `number` of the table at `waves`. A wave without points has the address 0.
Wave ReadWave(const Rom& rom, uint32_t waves, uint32_t number);

// Returns a listing of a song: its header, each channel's pattern table and each pattern's steps.
std::string DescribeSong(const Rom& rom, const Song& song);

} // namespace agblib::gax
