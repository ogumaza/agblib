// SPDX-License-Identifier: MIT

// The GBA conversions' SoundFonts, on seqlib's SoundFont model.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ntdlib/sequence_export/steps/soundfont_parts.h"
#include "seqlib/sf2/presets.h"
#include "seqlib/sf2/samples.h"
#include "seqlib/sf2/soundfont.h"

#include "agblib/agb/rom.h"

namespace agblib::sequence_export::agb
{

namespace sf2 = seqlib::sf2;

// The shortest time a SoundFont envelope can give a phase, in timecents: 1 ms.
constexpr int kInstant = -12000;

// The greatest attenuation, in centibels.
constexpr int kSilent = 1440;

// The release that FluidSynth gives a note when a note of the same exclusive class starts on its MIDI channel, in
// timecents: 0.315 s for a fall of 96 dB. FluidSynth gives it in place of the zone's release, even a quicker one.
constexpr int kExclusiveRelease = -2000;

// The bank in which General MIDI players look for the drum channel's programs.
constexpr int kDrumBank = sf2::kChannel10Bank;

// Returns a time in timecents, the unit of SoundFont envelope times, from kInstant to 8000.
int Timecents(double seconds);

// Returns the attenuation of `level`, a fraction of the full level, in centibels from 0 to kSilent. A level of 0 or
// below gives kSilent.
int Centibels(double level);

// Returns the SoundFont pan, from -500 (left) to 500 (right), that gives the sides levels in the ratio of `left` to
// `right`. Both are 0 or more. Two levels of 0 give 0.
int SidesPan(double left, double right);

// Returns the SoundFont pan that a mixer that pans linearly, such as the DS's sound unit, plays at the balance of
// `left` and `right`: the position that ntdlib's LinearPanPosition() gives ntdlib's LinearPan(). Two levels of 0 give
// 0.
int LinearSidesPan(double left, double right);

// Returns the factor that lengthens a SoundFont fade to match a fade to silence over `frames` frames that falls in a
// straight line in level. Such a fade stays loud for most of its length. A SoundFont's level falls in a straight line
// in decibels and becomes quiet sooner. The longer SoundFont fade keeps their loudness close while the fade is audible.
// Short fades fall in larger steps and require less stretching.
double FadeStretch(double frames);

// Returns the length in seconds of the SoundFont fade for a fade to silence over `frames` frames. That fade falls in a
// straight line in level. FadeStretch() gives the factor that lengthens the SoundFont fade to match it.
double FadeSeconds(double frames);

// A SoundFont volume envelope: times in timecents and the sustain level in centibels of attenuation. The hold keeps the
// full level between the attack and the decay.
struct VolumeEnvelope
{
    int attack = kInstant;
    int hold = kInstant;
    int decay = kInstant;
    int sustain = 0;
    int release = kInstant;
};

// Adds the generators of `envelope` to `zone`: the attack, hold, decay and release, then the sustain. A phase at its
// default is left out.
void AddVolumeEnvelope(sf2::Zone& zone, const VolumeEnvelope& envelope);

// Adds the generators that tune `zone` by `cents` to it. The whole semitones go in the coarse tune, up to 120 either
// way, and the rest in the fine tune. The fine tune reaches only 99 cents. A part that is 0 is left out.
void AddTuning(sf2::Zone& zone, int cents);

// Returns a zone that plays `sample` on keys `lo` to `hi`, looping it if `loop` is set. It contains the key range, a
// fine tune of `cents` unless that's 0, the sample mode and the sample.
sf2::Zone SampleZone(int sample, bool loop, int lo = 0, int hi = 127, int cents = 0);

// Returns a zone that plays `sample` on keys `lo` to `hi`, with key `root` at the sample's pitch. The zone loops the
// sample if `loop` is set. It contains the key range, the root key, the sample mode and the sample.
sf2::Zone RootKeyZone(int sample, bool loop, int lo, int hi, int root);

// Returns the zones of an instrument that plays sample `first` for `frames` frames of each note, and then sample
// `second`. Both loop on keys `lo` to `hi` with a fine tune of `cents`. With no frames, the instrument plays `first`
// alone. The time of the switch isn't held to the range of Timecents().
std::vector<sf2::Zone> SwitchZones(int first, int frames, int second, int cents, int lo, int hi);

// An instrument's name and zones, before a SoundFont builder adds the instrument and its preset.
struct NamedZones
{
    std::string name;
    std::vector<sf2::Zone> zones;
};

// The loops of samples (ntdlib's steps).
using ntdlib::sequence_export::steps::Looped;

// Stores one waveform cycle as three copies looping over the middle one. Players then get lead-in and lead-out points
// around the loop.
void SetCycle(sf2::Sample& out, const std::vector<int16_t>& cycle);

// Returns a sample named `name` of the 16-bit points `data`. The sample plays at `rate` hertz on key `root`. With
// `loops`, its loop runs from point `loop_start` to the last point, unrolled by seqlib's sf2::UnrollLoop() to
// sf2::kMinLoop points or more, with sf2::kLoopPadding points after it. A sample without points gets one point of
// silence.
sf2::Sample PointsSample(std::vector<int16_t> data, const char* name, uint32_t rate, int root, bool loops,
                         uint32_t loop_start);

// Returns a sample named `name` of the `count` signed 8-bit points at `points` in `rom`. The sample plays at `rate`
// hertz on key `root`. With `loops`, its loop runs from point `loop_start` to the last point, unrolled by seqlib's
// sf2::UnrollLoop() to sf2::kMinLoop points or more, with sf2::kLoopPadding points after it. A sample without points
// gets one point of silence.
sf2::Sample Signed8Sample(const agblib::agb::Rom& rom, uint32_t points, uint32_t count, const char* name, uint32_t rate,
                          int root, bool loops, uint32_t loop_start);

// Returns a name made of `kind` and `address` in 8 hex digits, such as "Sample 08123456".
std::string AddressName(const char* kind, uint32_t address);

// The presets and instruments that every GBA conversion builds (ntdlib's steps).
using ntdlib::sequence_export::steps::MakeInstrument;
using ntdlib::sequence_export::steps::PresetInstrument;

// A SoundFont as the GBA conversions write it. Its INFO list contains the name, the program and then the comment. A
// sample without a loop gets the whole sample as its loop, and the presets are listed by bank and program.
struct Sf2File : sf2::SoundFont
{
    // Names the SoundFont `title` and gives it the comment "Instruments for <title>, extracted by <program>", with
    // `detail` after the title.
    void SetTitle(const std::string& title, const std::string& detail = "");

    // Writes the file. Returns false and sets `error` if it's too big for the format or can't be written.
    bool Write(const std::string& path, std::string& error) const;

    // The file's bytes as Write() writes them. Returns false and sets `error` if it's too big for the format.
    bool Encode(std::vector<uint8_t>& bytes, std::string& error) const;

    std::string name = "Untitled";
    std::string comment;
    std::string program; // the name of the program that writes the file, for the comment and ISFT
};

} // namespace agblib::sequence_export::agb
