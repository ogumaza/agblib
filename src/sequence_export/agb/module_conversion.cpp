// SPDX-License-Identifier: MIT

#include "agblib/sequence_export/agb/module_conversion.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "seqlib/midi/encoder.h"

#include "agblib/agb/files.h"
#include "agblib/agb/song_plan.h"
#include "agblib/sequence_export/agb/midi.h"
#include "agblib/sequence_export/agb/module_bars.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/agb/sf2.h"

namespace agblib::sequence_export::agb
{

using agblib::agb::WriteFile;

namespace
{

// Returns whether a channel sounds in the rows from `first` up to `last`.
bool Sounds(const ModuleRun& run, size_t first, size_t last)
{
    for (size_t i = run.rows[first].step; i < run.rows[last].step; i++)
    {
        if (run.steps[i].sounds)
        {
            return true;
        }
    }

    return false;
}

} // namespace

ModuleRecorder::ModuleRecorder(ModuleRun& run, int loops, LoopStart start_pass) : run_(run), search_(loops, start_pass)
{
}

bool ModuleRecorder::Wants() const
{
    return run_.rows.empty() || run_.rows.size() <= end_;
}

bool ModuleRecorder::Full() const
{
    return !run_.rows.empty() && run_.rows.size() > end_;
}

bool ModuleRecorder::Ended() const
{
    return end_ != SIZE_MAX;
}

void ModuleRecorder::EndAt(size_t row)
{
    end_ = row;
}

void ModuleRecorder::Visit(const Place& place)
{
    if (Ended())
    {
        return;
    }

    if (const std::optional<size_t> end = search_.Visit(place, run_.rows.size(), run_.plan))
    {
        end_ = *end;
    }
}

void ModuleRecorder::AddRow(int order, int pattern_row, uint32_t samples)
{
    run_.rows.push_back({run_.steps.size(), order, pattern_row, samples});
}

void ModuleRecorder::AddStep(uint64_t time, bool sounds)
{
    run_.steps.push_back({time, run_.rows.size() - 1, sounds});
}

void ModuleRecorder::Finish(bool playing, const std::string& cut_off)
{
    if (run_.rows.empty())
    {
        return;
    }

    // A loop whose first pass doesn't end within the limit doesn't count. The passes after one that does end there.
    if (end_ != SIZE_MAX && run_.rows.size() <= end_)
    {
        if (run_.plan.loops && run_.plan.loop_end >= run_.rows.size())
        {
            run_.plan = {};
            end_ = SIZE_MAX;
        }
        else
        {
            end_ = run_.rows.size() - 1;
        }
    }

    // A module that the player can't play on ends where it stops, and one that doesn't loop within the limit is cut
    // off.
    if (end_ == SIZE_MAX)
    {
        end_ = run_.rows.size() - 1;
        if (playing)
        {
            run_.warnings.push_back(cut_off);
            run_.truncated = true;
        }
    }

    run_.rows.resize(std::min(run_.rows.size(), end_ + 1));
    if (run_.plan.loops && !Sounds(run_, run_.plan.loop_start, std::min(run_.plan.loop_end, run_.rows.size() - 1)))
    {
        run_.plan.loops = false;
        run_.rows.resize(run_.plan.loop_start + 1);
    }
    run_.plan.end = run_.rows.size() - 1;
    run_.steps.resize(run_.rows.back().step + 1);
}

ModuleTiming MakeModuleTiming(const ModuleRun& run)
{
    // The rows, and the row of the commonest length.
    ModuleTiming t;
    std::vector<ModuleStep> rows;
    std::map<uint32_t, size_t> lengths;
    for (size_t r = 0; r < run.rows.size(); r++)
    {
        t.rows.push_back(uint32_t(r) * kModuleRowTicks);
        rows.push_back({true, run.rows[r].order, run.rows[r].pattern_row, kModuleRowTicks});
        lengths[run.rows[r].samples]++;
    }
    t.rows.push_back(uint32_t(run.rows.size()) * kModuleRowTicks);

    const auto fewer = [](const auto& a, const auto& b)
    {
        return a.second < b.second;
    };
    const uint32_t usual = std::max_element(lengths.begin(), lengths.end(), fewer)->first;

    // The beat, from the commonest length of row.
    const std::vector<OrderRun> runs = OrderRuns(rows);
    t.meter = ChooseMeter(t.rows, runs, kModuleRowTicks, double(usual) / run.rate / kModuleRowTicks);

    // A tempo that sets the length of each row. A row too slow for a tempo event gets twice the MIDI ticks, as often as
    // it takes. The rows' MIDI ticks follow, and the bars.
    std::vector<uint32_t> row_micros;
    for (size_t r = 0; r < run.rows.size(); r++)
    {
        double micros = double(run.rows[r].samples) / run.rate * t.meter.quarter_ticks / kModuleRowTicks * 1e6;
        while (micros >= seqlib::midi::meta::kMaxMicrosPerQuarter + 0.5)
        {
            micros /= 2;
            rows[r].row_ticks *= 2;
        }

        row_micros.push_back(uint32_t(std::lround(micros)));
        t.rows[r + 1] = t.rows[r] + rows[r].row_ticks;
    }

    t.bars = BarStarts(rows, t.rows, runs, BarTicks(t.meter));

    uint32_t tempo = 0;
    for (size_t r = 0; r < run.rows.size(); r++)
    {
        if (row_micros[r] != tempo)
        {
            t.tempos.push_back({t.rows[r], row_micros[r]});
            tempo = row_micros[r];
        }
    }

    // Each step's MIDI tick: its row's, plus its share of the row.
    for (const ModuleRunStep& d : run.steps)
    {
        const ModuleRow& row = run.rows[d.row];
        const uint32_t row_ticks = rows[d.row].row_ticks;
        const uint64_t within = d.time - run.steps[row.step].time;
        const uint64_t ticks = row.samples ? (within * row_ticks + row.samples / 2) / row.samples : 0;
        t.steps.push_back(t.rows[d.row] + uint32_t(std::min<uint64_t>(ticks, row_ticks)));
    }

    return t;
}

bool PassesAlike(const ModuleRun& run, const std::vector<std::vector<ModuleNote>>& notes)
{
    const ModuleTiming timing = MakeModuleTiming(run);
    const ModulePlan& plan = run.plan;
    const auto time_of = [&](size_t step)
    {
        return timing.steps[step];
    };
    const auto length_of = [&](size_t step)
    {
        return run.rows[run.steps[step].row].samples;
    };
    const uint32_t start = timing.rows[plan.loop_start];
    return ntdlib::sequence_export::steps::PassesAlike(start, timing.rows[plan.loop_end] - start, notes, time_of,
                                                       length_of);
}

void ReportModuleTimes(const ModuleRun& run, const ModuleTiming& timing, SongReport& report)
{
    const auto seconds = [&](size_t row)
    {
        return double(run.steps[run.rows[row].step].time) / run.rate;
    };
    report.seconds = seconds(run.plan.end);
    if (run.plan.loops)
    {
        report.loop_start = seconds(run.plan.loop_start);
        report.loop_end = seconds(run.plan.loop_end);
    }
    report.bpm = 60e6 / timing.tempos.front().second;
}

std::vector<uint8_t> ModuleMidiBytes(const std::string& title, const std::string& about, const ModuleRun& run,
                                     const ModuleTiming& timing, const std::vector<std::vector<ModuleNote>>& notes,
                                     const ModuleReverb& reverb)
{
    // Each channel has a MIDI channel of its own.
    std::vector<int> channels(notes.size());
    for (size_t c = 0; c < notes.size(); c++)
    {
        channels[c] = MelodicChannel(int(c));
    }

    return ntdlib::sequence_export::steps::ModuleMidiBytes(title, about, run.plan, timing, timing.rows, timing.steps,
                                                           notes, channels, {}, nullptr, reverb);
}

ModuleReverb EchoReverb(const ModuleEcho& echo, const ModuleRun& run, const ModuleTiming& timing,
                        const std::vector<std::vector<ModuleNote>>& notes, SongReport& report)
{
    // The notes that the MIDI file writes, on the channels that send.
    ntdlib::sequence_export::steps::ReverbSends sends;
    for (size_t c = 0; c < notes.size() && c < echo.sends.size(); c++)
    {
        if (echo.sends[c] <= 0)
        {
            continue;
        }

        for (const ModuleNote& n : notes[c])
        {
            if (timing.steps[n.on] < timing.steps[n.off])
            {
                sends.sum += echo.sends[c];
                sends.notes++;
            }
        }
    }

    std::vector<ReverbTime> times;
    if (echo.seconds)
    {
        times.push_back({.seconds = *echo.seconds});
    }

    ModuleReverb reverb;
    reverb.sends = echo.sends;
    reverb.times =
        EchoTimes(echo.name, sends, std::move(times), timing.rows[run.plan.end], report, echo.rounds_to_bytes);

    return reverb;
}

bool WriteModuleFiles(const std::string& stem, std::vector<uint8_t> midi, const Sf2File* soundfont, SongReport& report,
                      std::vector<uint8_t>* midi_bytes, std::vector<uint8_t>* sf2_bytes)
{
    std::string error;
    if (midi_bytes)
    {
        *midi_bytes = std::move(midi);
    }
    else
    {
        report.midi_path = stem + ".mid";
        if (!WriteFile(report.midi_path, midi, error))
        {
            report.warnings.push_back(error);
            return false;
        }
    }

    // The song's SoundFont, unless the instruments go in a shared one.
    if (soundfont)
    {
        if (!midi_bytes)
        {
            report.sf2_path = stem + ".sf2";
        }
        if (midi_bytes ? !soundfont->Encode(*sf2_bytes, error) : !soundfont->Write(report.sf2_path, error))
        {
            report.warnings.push_back(error);
            return false;
        }
    }

    return true;
}

} // namespace agblib::sequence_export::agb
