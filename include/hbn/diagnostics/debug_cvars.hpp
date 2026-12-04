#pragma once

#include <hbn/diagnostics/console.hpp>
#include <hbn/diagnostics/cvar.hpp>

#include <string>

namespace hbn::diagnostics {

struct FirstBatchCvarDefaults {
    bool consoleEnabled = false;
};

bool registerFirstBatchCvars(CvarRegistry& registry, const FirstBatchCvarDefaults& defaults,
                             std::string* error = nullptr);
bool registerCvarConsoleCommands(ConsoleService& console, CvarRegistry& registry);

} // namespace hbn::diagnostics
