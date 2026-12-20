// isscore: ISS passes over a place, with Doppler-corrected frequencies and maps.

#include <cmath>
#include <cstdio>
#include <exception>
#include <stdexcept>
#include <string>

#include "element_source.hpp"
#include "options.hpp"
#include "passes.hpp"
#include "report.hpp"
#ifdef ISSCORE_GUI
#include "gui.hpp"
#endif

namespace {

using namespace iss;

LoadedElements get_elements(const Options& options)
{
    try {
        return options.elements_file.empty() ? load_current_elements() : load_elements_file(options.elements_file);
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(std::string("cannot get the orbital elements: ") + error.what());
    }
}

int print_report(const Options& options)
{
    const LoadedElements source = get_elements(options);
    if (!source.warning.empty())
        std::fprintf(stderr, "Warning: %s\n", source.warning.c_str());

    const Sgp4     orbit(source.elements);
    const Observer observer(*options.place);
    const double   now = options.start.value_or(now_utc());
    if (!orbit.propagate(now))
        throw std::runtime_error("these orbital elements cannot predict that far from their epoch, " +
                                 format_time(source.elements.epoch, Zone::Utc, "%d %b %Y"));

    std::printf("%s\n", status_report(source, orbit, observer, now, options.zone).c_str());
    if (std::abs(now - source.elements.epoch) > kStaleAge)
        std::fprintf(stderr, "Warning: the elements are %s away from that time, so pass times may be off by "
                             "minutes.\n",
                     format_age(std::abs(now - source.elements.epoch)).c_str());

    const std::vector<Pass> passes = find_passes(orbit, observer, now, options.passes, options.min_elevation);
    if (passes.empty()) {
        std::printf("No passes above %g degrees in the next 10 days. The ISS is never seen from latitudes\n"
                    "beyond about 72 degrees.\n",
                    options.min_elevation);
        return 0;
    }
    std::printf("Passes above %g degrees, times in %s\n\n%s\n", options.min_elevation,
                zone_name(now, options.zone).c_str(), pass_list(passes, options.zone).c_str());
    if (options.pass > static_cast<int>(passes.size()))
        throw std::runtime_error("there are only " + std::to_string(passes.size()) + " passes in the next 10 days");
    std::printf("%s", tuning_table(passes[static_cast<size_t>(options.pass) - 1], options.pass, orbit, observer,
                                   options.radio, options.step, options.zone)
                          .c_str());
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    try {
        const Options options = parse_options({argv + 1, argv + argc});
        if (options.help) {
            std::fputs(kUsage, stdout);
            return 0;
        }
#ifdef ISSCORE_GUI
        if (!options.text_only)
            return run_gui(options);
#else
        if (!options.place)
            throw std::invalid_argument("give --lat and --lon");
#endif
        return print_report(options);
    } catch (const std::invalid_argument& error) {
        std::fprintf(stderr, "isscore: %s (see --help)\n", error.what());
        return 2;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "isscore: %s\n", error.what());
        return 1;
    }
}
