// The window with the maps, the pass list and the charts.
#pragma once

#include "options.hpp"

namespace iss {

// Shows the window until it is closed or, if options.snapshot is set, saves a picture of it.
// Returns the program's exit code. Throws std::runtime_error if no window can be opened.
int run_gui(const Options& options);

}  // namespace iss
