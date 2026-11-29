// SPDX-License-Identifier: MIT

// The beat and the bars of a module's MIDI file, for the conversions of the drivers that play modules: the choice
// between 4/4 and 12/8, the bars that the patterns give, and the time signatures (ntdlib's steps).

#pragma once

#include "ntdlib/sequence_export/steps/module_bars.h"

namespace agblib::sequence_export::agb
{

using ntdlib::sequence_export::steps::BarStarts;
using ntdlib::sequence_export::steps::BarTicks;
using ntdlib::sequence_export::steps::ChooseMeter;
using ntdlib::sequence_export::steps::Meter;
using ntdlib::sequence_export::steps::ModuleStep;
using ntdlib::sequence_export::steps::OrderRun;
using ntdlib::sequence_export::steps::OrderRuns;
using ntdlib::sequence_export::steps::WriteBarSignatures;

} // namespace agblib::sequence_export::agb
