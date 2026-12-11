// SPDX-License-Identifier: MIT

#include "agblib/sequence_export/gax/convert.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ntdlib/held_notes.h"

#include "agblib/agb/rom.h"
#include "agblib/agb/song_plan.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/player.h"
#include "agblib/gax/song.h"
#include "agblib/sequence_export/agb/module_conversion.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/gax/soundfont.h"

namespace agblib::sequence_export::gax
{

using agblib::agb::LoopStart;
using agblib::gax::Build;
using agblib::gax::Channel;
using agblib::gax::InstrumentLayout;
using agblib::gax::InstrumentLayoutOf;
using agblib::gax::kEnvelopeLoopEnd;
using agblib::gax::kEnvelopeLoopStart;
using agblib::gax::kEnvelopePoints;
using agblib::gax::kEnvelopePointSize;
using agblib::gax::kFullVolume;
using agblib::gax::kInstrumentWaves;
using agblib::gax::kNoPoint;
using agblib::gax::kPlaceShift;
using agblib::gax::kPointFrame;
using agblib::gax::kUnitGain;
using agblib::gax::Mixer;
using agblib::gax::ModelsPlayer;
using agblib::gax::OutputGainFor;
using agblib::gax::PlayedWave;
using agblib::gax::Player;
using agblib::gax::PlayerSettings;
using agblib::gax::RisingVolumes;
using agblib::gax::Sequencer;
using agblib::gax::SignedMixVolume;
using agblib::gax::Song;
using agblib::sequence_export::agb::AddModuleStep;
using agblib::sequence_export::agb::FinishModuleSimulation;
using agblib::sequence_export::agb::kModuleFullLevel;
using agblib::sequence_export::agb::kModuleMaxSeconds;
using agblib::sequence_export::agb::MissingSongReport;
using agblib::sequence_export::agb::ModuleEcho;
using agblib::sequence_export::agb::ModuleRecorder;
using agblib::sequence_export::agb::ModuleSimulation;
using agblib::sequence_export::agb::ModuleVoice;
using agblib::sequence_export::agb::RunModuleConversion;

namespace
{

// The level of the mixer that plays a wave at unity gain: the mixer adds a point times the level, shifted down by 8
// bits in all.
constexpr double kUnityLevel = 0x100;

// A channel after a frame. Its number is the wave's in its song's table of waves.
using VoiceState = ModuleVoice<PlayedSample>;

using Simulation = ModuleSimulation<VoiceState>;

// What the conversion lists of a run: the notes of the channels that the track mask picks, and those of them whose wave
// moves a window. Then the output's samples, and those of them that the output stage held to a byte. Then the song's
// echo, if it has one, and the mixer's rate.
struct RunNotes
{
    uint32_t notes = 0;
    uint32_t window_notes = 0;
    uint64_t samples = 0;
    uint64_t held_samples = 0;
    std::optional<agblib::gax::EchoSettings> echo;
    uint32_t rate = 0;
};

// Returns the first point inside its loop that the mixer reads of a looped wave that starts at `start`, at the mixer's
// step `step` (in 2048ths of a point a sample). The mixer reads a point, adds the step, and goes back by the loop's
// length wherever the place is then at or past the loop's end. A wave that starts past the loop's end therefore plays
// a few points from there, a loop's length less a step apart, and then the loop. A start before the loop's end is the
// first point. Where the step is a loop's length or more, the place never comes back, and the loop's start stands in.
// The mixer of the builds before 3.0 (`signed_points`) takes the place back before it reads a point, until the place is
// before the loop's end: the first point read is inside the loop.
uint32_t LoopEntry(uint32_t start, uint32_t loop_start, uint32_t loop_end, uint32_t step, bool signed_points)
{
    if (start < loop_end)
    {
        return start;
    }

    if (signed_points)
    {
        return loop_start + (start - loop_end) % (loop_end - loop_start);
    }

    const uint64_t length = uint64_t(loop_end - loop_start) << kPlaceShift;
    if (step >= length)
    {
        return loop_start;
    }

    // The place counts from the loop's end. Each point read past it takes the place back by `back`, and the first
    // place before the end is inside the loop.
    const uint64_t back = length - step;
    const uint64_t over = uint64_t(start - loop_end) << kPlaceShift;
    const uint64_t inside = back - over % back;

    return loop_end - uint32_t((inside + (1u << kPlaceShift) - 1) >> kPlaceShift);
}

// Returns true if the envelope of channel `ch` repeats its loop: the envelope has a loop, the note hasn't been
// released, and the envelope has reached the loop's first point. `instruments` places the instrument's fields.
bool EnvelopeInLoop(const Rom& rom, const InstrumentLayout& instruments, const Channel& ch)
{
    const uint32_t envelope = rom.U32(ch.instrument + instruments.envelope);
    const uint8_t loop_start = rom.U8(envelope + kEnvelopeLoopStart);
    if (ch.released || loop_start == kNoPoint || rom.U8(envelope + kEnvelopeLoopEnd) == kNoPoint)
    {
        return false;
    }

    const uint32_t point = envelope + kEnvelopePoints + uint32_t(loop_start) * kEnvelopePointSize;

    return ch.envelope_frame >= rom.U16(point + kPointFrame);
}

// Tells when a channel's sound last changed, for the hold of a sound after the steps stop (ntdlib::kHoldSeconds). A
// change counts in what the channel's notes and their effects set: the sound, the instrument and its starts, the
// release, the volumes, the pitch and their slides, and a delayed note. The envelope counts until it reaches its loop,
// and the performance list until it goes back to a row that it has read since the instrument started. A vibrato, the
// loop of an envelope or of a list and a moving window repeat without end, and they don't count.
class HeldSound
{
public:
    // Returns true if channel `ch` changed in the frame. `instruments` places the instrument's fields.
    bool Changed(const Rom& rom, const InstrumentLayout& instruments, const Channel& ch)
    {
        // The list goes back to a row that it has read: its loop, until it reads a row past the furthest.
        if (ch.starts != state_.starts)
        {
            furthest_row_ = 0;
            last_row_ = 0;
            list_loops_ = false;
        }

        list_loops_ = ch.perf_row > furthest_row_ ? false : list_loops_ || ch.perf_row < last_row_;
        furthest_row_ = std::max(furthest_row_, ch.perf_row);
        last_row_ = ch.perf_row;

        State now{.sounding = ch.sounding,
                  .instrument = ch.instrument,
                  .starts = ch.starts,
                  .released = ch.released,
                  .volume = ch.volume,
                  .step_volume = ch.step_volume,
                  .pitch = ch.pitch,
                  .volume_slide = ch.volume_slide,
                  .pitch_slide = ch.pitch_slide,
                  .slide_step = ch.slide_step,
                  .delay = ch.delay};
        const bool envelope_counts = ch.instrument != 0 && !EnvelopeInLoop(rom, instruments, ch);
        now.envelope_level = envelope_counts ? ch.envelope_level : state_.envelope_level;
        now.perf_volume = list_loops_ ? state_.perf_volume : ch.perf_volume;
        now.perf_pitch = list_loops_ ? state_.perf_pitch : ch.perf_pitch;
        now.wave_slot = list_loops_ ? state_.wave_slot : ch.wave_slot;
        now.wave_starts = list_loops_ ? state_.wave_starts : ch.wave_starts;

        const bool changed = now != state_;
        state_ = now;

        return changed;
    }

private:
    struct State
    {
        bool operator==(const State&) const = default;

        bool sounding = false;
        uint32_t instrument = 0;
        uint32_t starts = 0;
        bool released = false;
        uint8_t volume = 0;
        uint8_t step_volume = 0;
        int16_t pitch = 0;
        int16_t volume_slide = 0;
        int16_t pitch_slide = 0;
        int16_t slide_step = 0;
        int16_t delay = 0;
        uint8_t envelope_level = 0;
        uint8_t perf_volume = 0;
        int16_t perf_pitch = 0;
        uint8_t wave_slot = 0;
        uint32_t wave_starts = 0;
    };

    State state_;
    uint16_t furthest_row_ = 0;
    uint16_t last_row_ = 0;
    bool list_loops_ = false;
};

// Returns channel `ch` as the player of the build `build` has it after a frame. `full` is the level that plays at full
// scale.
VoiceState VoiceOf(const Rom& rom, const Player& player, const Build& build, const Channel& ch, double full)
{
    VoiceState s;
    s.starts = ch.wave_starts;
    s.playing = ch.sounding && ch.step != 0 && ch.instrument != 0;
    if (!s.playing)
    {
        return s;
    }

    // A moving window has no loop of the wave: the window's frames give the sample (UnrollWindow()).
    const PlayedWave wave = player.Played(ch);
    s.sample.points = wave.points;
    s.sample.size = wave.size;
    s.sample.fine_tune = wave.fine_tune;
    s.sample.rate = SampleRate(wave.fine_tune);
    s.sample.signed_points = build.mixer == Mixer::kSignedPoints;
    if (wave.window)
    {
        s.sample.window = {
            ch.instrument, ch.wave_slot, ch.step, player.FrameSamples(), 0, build.layout, build.unsigned_countdowns};
    }
    else
    {
        s.sample.loop_start = wave.loop_start;
        s.sample.loop_end = std::min(wave.loop_end, wave.size);
        s.sample.loop_end = s.sample.loop_end > s.sample.loop_start ? s.sample.loop_end : 0;
        s.sample.loop_start = s.sample.loop_end != 0 ? s.sample.loop_start : 0;
        s.sample.ping_pong = wave.ping_pong && s.sample.loop_end != 0;
        s.sample.offset = wave.start;
        if (s.sample.loop_end != 0 && !s.sample.ping_pong)
        {
            s.sample.offset =
                LoopEntry(wave.start, s.sample.loop_start, s.sample.loop_end, ch.step, s.sample.signed_points);
        }
    }

    s.number = rom.U8(ch.instrument + kInstrumentWaves + ch.wave_slot);
    s.rate = double(ch.step) * player.Rate().rate / double(1u << kPlaceShift);

    // Mono: both sides at the channel's level. The output stage of the builds before 3.0 adds its gain.
    double level = ch.mix_volume;
    if (s.sample.signed_points)
    {
        level = level * player.OutputGain() / kUnitGain;
    }

    s.left = std::min(level / full, 1.0) * kModuleFullLevel;
    s.right = s.left;

    return s;
}

// Sets the window of each note with a moving window to the one of the note's first frame, with the points of the
// longest note of the run at that step, and counts the notes of the chosen tracks that the files play in `counted`. A
// note is a stretch of a channel's frames that starts a wave and plays it.
void SetNoteWindows(Simulation& sim, uint32_t track_mask, RunNotes& counted)
{
    struct Note
    {
        uint32_t channel = 0;
        size_t first = 0;
        size_t last = 0; // the step after the note
        double points = 0;
    };

    // The notes, and the points that each note with a moving window plays: a frame's samples at the channel's rate
    // over the mixer's.
    std::vector<Note> notes;
    for (uint32_t c = 0; c < sim.channels; c++)
    {
        bool open = false;
        for (size_t i = 0; i < sim.steps.size(); i++)
        {
            const VoiceState& v = sim.VoiceAt(i, c);
            const bool starts =
                v.playing && (i == 0 || !sim.VoiceAt(i - 1, c).playing || sim.VoiceAt(i - 1, c).starts != v.starts);
            if (open && (!v.playing || starts))
            {
                notes.back().last = i;
                open = false;
            }

            if (starts)
            {
                notes.push_back({c, i, sim.steps.size(), 0});
                open = true;
            }

            if (open && v.sample.window.step != 0)
            {
                notes.back().points += v.rate * v.sample.window.frame_samples / sim.rate;
            }
        }
    }

    // The longest note at each step of each window.
    const auto key_of = [&](const Note& n)
    {
        NoteWindow key = sim.VoiceAt(n.first, n.channel).sample.window;
        key.points = 0;
        return key;
    };
    std::map<NoteWindow, uint64_t> longest;
    for (const Note& n : notes)
    {
        // The run's last row starts where the files end.
        const bool picked =
            n.channel < 32 && ((track_mask >> n.channel) & 1) != 0 && sim.steps[n.first].row < sim.plan.end;
        counted.notes += picked ? 1 : 0;
        if (sim.VoiceAt(n.first, n.channel).sample.window.step == 0)
        {
            continue;
        }

        counted.window_notes += picked ? 1 : 0;
        uint64_t& most = longest[key_of(n)];
        most = std::max(most, uint64_t(std::ceil(n.points)) + 1);
    }

    for (const Note& n : notes)
    {
        if (sim.VoiceAt(n.first, n.channel).sample.window.step == 0)
        {
            continue;
        }

        NoteWindow window = key_of(n);
        window.points = longest[window];
        for (size_t i = n.first; i < n.last; i++)
        {
            sim.voices[i * sim.channels + n.channel].sample.window = window;
        }
    }
}

// Runs the model until a step comes back to an earlier step's place in the song with the same speeds, and the song has
// played the loop between them `loops` times in all (ModuleRecorder). Each frame is a step of the run, read after the
// frame's mix. The first frame starts the song's first step. In a search from the first pass, a step that starts during
// the game's rise of the music's volume (RisingVolumes()) doesn't count for the loop: the loop then starts at the first
// step after the rise, which plays as the later passes do. A speed of 0 stops the song's steps: the song then ends
// without a loop, with the first frame in which no channel sounds, or ntdlib::kHoldSeconds after the last frame in
// which a channel changed (HeldSound).
Simulation Simulate(const Rom& rom, const DriverInfo& info, const Song& song, int loops, LoopStart start_pass,
                    uint32_t track_mask, RunNotes& counted)
{
    Simulation sim;
    const PlayerSettings settings = info.SettingsOf(song.address);
    const Build& build = info.PlayerBuild();
    Player player(rom, song, settings, &build);
    if (!player.Valid())
    {
        sim.warnings.push_back("the song has no channels or no patterns");
        return sim;
    }

    sim.channels = uint32_t(player.Channels().size());
    sim.rate = player.Rate().rate;
    const uint32_t frame = player.FrameSamples();
    const double full = FullScaleLevel(song, settings, &build);
    const auto voice_of = [&](uint32_t c)
    {
        return VoiceOf(rom, player, build, player.Channels()[c], full);
    };

    ModuleRecorder recorder(sim, loops, start_pass);
    const uint64_t rise_frames = start_pass == LoopStart::kFirstPass ? RisingVolumes(settings).size() : 0;
    const uint64_t most = kModuleMaxSeconds * uint64_t(sim.rate) / frame;
    const uint64_t hold = uint64_t(std::llround(ntdlib::kHoldSeconds * sim.rate / frame));
    bool stopped = false;
    const InstrumentLayout& instruments = InstrumentLayoutOf(build.layout);
    std::vector<HeldSound> held(sim.channels);
    uint64_t last_change = 0;
    while (recorder.Wants() && !stopped && player.Frames() < most)
    {
        player.Frame();

        // Whether a channel sounds after the frame, and the last frame that changed a channel.
        bool sounds = false;
        for (uint32_t c = 0; c < sim.channels; c++)
        {
            sounds = sounds || agblib::sequence_export::agb::Sounding(voice_of(c));
            if (held[c].Changed(rom, instruments, player.Channels()[c]))
            {
                last_change = player.Frames();
            }
        }

        const Sequencer& state = player.State();
        const uint32_t speed = state.speed & 0xFF;
        if (state.step_now)
        {
            // The step counts for the loop if its first frame, Frames() - 1, comes after the rise.
            if (player.Frames() > rise_frames)
            {
                recorder.Visit({state.place, state.step, {state.speed}});
            }

            recorder.AddRow(state.place, state.step, std::max<uint32_t>(speed, 1) * frame);
        }

        if (sim.rows.empty())
        {
            break;
        }

        // Stopped steps: the song ends with the frame after its last sound, or kHoldSeconds after the last change of a
        // sound that holds. That frame starts a row of its own.
        if (speed == 0 && !recorder.Ended() && (!sounds || player.Frames() - last_change >= hold))
        {
            recorder.AddRow(state.place, state.step, frame);
            recorder.EndAt(sim.rows.size() - 1);
            stopped = true;
        }

        AddModuleStep(sim, recorder, (player.Frames() - 1) * frame, voice_of);
    }

    sim.warnings = player.Warnings();
    FinishModuleSimulation(sim, recorder, !stopped, player.Unmodelled());
    if (!sim.rows.empty())
    {
        counted = {};
        counted.echo = player.Echo();
        counted.rate = player.Rate().rate;
        counted.samples = player.Frames() * player.FrameSamples();
        counted.held_samples = player.HeldSamples();
        SetNoteWindows(sim, track_mask, counted);
    }

    return sim;
}

// Converts a song, writing its files if `write` is set. With `files`, the files' bytes go there instead of to files,
// and the report names no paths.
SongReport Run(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings, InstrumentSet* shared,
               bool write, SongFiles* files = nullptr)
{
    if (song < 0 || size_t(song) >= info.songs.size())
    {
        return MissingSongReport(song);
    }

    const Song& entry = info.songs[size_t(song)];
    if (!ModelsPlayer(info.version))
    {
        SongReport report;
        report.address = entry.address;
        report.warnings.push_back("the songs of the library's build " + info.version.text + " don't convert yet");
        return report;
    }

    // The notes that the last run of `settings.loops` passes counted: that run is the one that the files take.
    RunNotes counted;
    const auto simulate = [&](int loops, LoopStart start_pass)
    {
        RunNotes run;
        Simulation sim = Simulate(rom, info, entry, loops, start_pass, settings.track_mask, run);
        if (loops == settings.loops)
        {
            counted = run;
        }

        return sim;
    };

    char source[160];
    std::snprintf(source, sizeof source, "%s at 0x%08X",
                  entry.title.empty() ? "song" : ("\"" + entry.title.substr(0, 80) + "\"").c_str(),
                  unsigned(entry.address));

    // The channels that play into the echo send to it, at the time of its float form.
    const auto echo = [&counted]() -> std::optional<ModuleEcho>
    {
        if (!counted.echo)
        {
            return std::nullopt;
        }

        const uint32_t channels = counted.echo->channels;
        ModuleEcho sent;
        sent.name =
            "the echo of " + (channels == 1 ? std::string("channel 1") : "channels 1 to " + std::to_string(channels));
        sent.sends.assign(channels, EchoSend(*counted.echo));
        sent.seconds = EchoSeconds(*counted.echo, counted.rate);
        sent.rounds_to_bytes = false; // the buffer keeps the mixer's 16-bit sums

        return sent;
    };
    SongReport report = RunModuleConversion(rom, song, int(info.songs.size()), source, kRootKey, simulate, settings,
                                            shared, write, files, echo);
    report.address = entry.address;
    report.title = entry.title;
    report.author = entry.author;

    // What the files play other than the game.
    // The builds before 3.0 multiply the song's volume by the output stage's gain.
    const Build& build = info.PlayerBuild();
    const double full = FullScaleLevel(entry, info.SettingsOf(entry.address), &build);
    if (full > kUnityLevel && counted.notes != 0)
    {
        const char* cause = build.mixer == Mixer::kSignedPoints ? "the song's volume and the output stage's gain play"
                                                                : "the song's volume plays";
        char text[200];
        std::snprintf(text, sizeof text,
                      "every level %.2f dB below the game's: %s its loudest voice above a sample's full scale",
                      20 * std::log10(full / kUnityLevel), cause);
        report.approximations[text] = counted.notes;
    }

    if (counted.held_samples != 0)
    {
        char text[200];
        std::snprintf(text, sizeof text,
                      "the game's output stage holds %llu of %llu samples to a byte: the files play them unclipped",
                      static_cast<unsigned long long>(counted.held_samples),
                      static_cast<unsigned long long>(counted.samples));
        report.approximations[text] = counted.notes;
    }

    if (counted.window_notes != 0)
    {
        report.approximations
            ["a moving window keeps its pace at the note's first pitch: a slide, a vibrato or a bend "
             "changes its pace, where the game moves it by frames"] = counted.window_notes;
    }

    return report;
}

} // namespace

double FullScaleLevel(const Song& song, const PlayerSettings& settings, const Build* build)
{
    // The builds before 3.0 skip the factors at kFullVolume, and their output stage multiplies by a gain.
    const uint32_t channel = std::min<uint32_t>(settings.channel_volume, kFullVolume);
    if (build != nullptr && build->mixer == Mixer::kSignedPoints)
    {
        const uint32_t volume =
            SignedMixVolume(kFullVolume, {kFullVolume, kFullVolume, uint8_t(channel), settings.volume}, song.volume);
        const uint32_t gain = OutputGainFor(song.channels, song, settings);

        return std::max(double(volume) * gain / kUnitGain, kUnityLevel);
    }

    // The driver's product of the levels, each step taking the product's high bits.
    uint32_t level = kFullVolume;
    for (const uint32_t factor :
         {uint32_t(kFullVolume), uint32_t(kFullVolume), channel, uint32_t(settings.volume), uint32_t(song.volume)})
    {
        level = (level * factor) >> 8;
    }

    return std::max(double(level), kUnityLevel);
}

SongReport InspectSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings)
{
    return Run(rom, info, song, settings, nullptr, false);
}

SongReport ConvertSong(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings,
                       InstrumentSet* shared)
{
    return Run(rom, info, song, settings, shared, true);
}

SongFiles ConvertSongFiles(const Rom& rom, const DriverInfo& info, int song, const ConvertSettings& settings)
{
    SongFiles files;
    files.report = Run(rom, info, song, settings, nullptr, true, &files);
    return files;
}

} // namespace agblib::sequence_export::gax
