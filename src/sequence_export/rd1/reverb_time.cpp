// SPDX-License-Identifier: MIT

#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "ntdlib/sequence_export/steps/reverb_times.h"

#include "agblib/agb/gba.h"
#include "agblib/rd1/echo.h"
#include "agblib/rd1/game_driver.h"
#include "agblib/sequence_export/agb/echo_times.h"
#include "agblib/sequence_export/rd1/convert.h"

namespace agblib::sequence_export::rd1
{

namespace
{

using agblib::agb::kEnhancedRate;
using agblib::rd1::EchoResponse;
using agblib::rd1::FindGameRoutines;
using agblib::rd1::GameDriver;
using agblib::sequence_export::agb::kEchoImpulse;

// The game, by its title and code, and the code that sets up its echo.
using Key = std::tuple<std::string, std::string, uint32_t, uint32_t, std::array<int, 4>>;

} // namespace

std::optional<double> EchoSeconds(const Rom& rom, const DriverInfo& info)
{
    // The game's code sets up the mixer: its init, its call that sets the echo, and the voices' routine of a frame.
    const auto respond = [&rom, &info](double seconds)
    {
        const std::optional<agblib::rd1::GameRoutines> routines = FindGameRoutines(rom, info);
        if (!routines)
        {
            return std::vector<std::vector<double>>();
        }

        try
        {
            GameDriver driver(rom, *routines);
            driver.Frame();

            return EchoResponse(driver.Settings(), driver.TimerPeriod(), seconds, float(kEchoImpulse));
        }
        catch (const std::exception&)
        {
            return std::vector<std::vector<double>>();
        }
    };

    static ntdlib::sequence_export::steps::EffectTimes<Key> times;
    const Key key = {rom.Title(), rom.GameCode(), info.echo_routine, info.echo_call, info.echo};

    return times.Time(key, respond, double(kEnhancedRate));
}

} // namespace agblib::sequence_export::rd1
