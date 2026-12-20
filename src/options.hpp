// The command line.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "geodesy.hpp"
#include "report.hpp"

namespace iss {

// The smallest window in which everything fits.
inline constexpr int kMinWidth = 1260, kMinHeight = 700;

struct Options {
    std::optional<Geodetic> place;
    Radio                   radio;
    int                     passes        = 12;
    double                  min_elevation = 0.0;         // degrees
    Zone                    zone          = Zone::Local;
    std::optional<double>   start;                       // use this time instead of now
    std::string             elements_file;               // empty: get them from CelesTrak

    bool   text_only = false;  // print a report instead of opening a window
    int    pass      = 1;      // which pass to print a tuning table for, from 1
    double step      = 30.0;   // seconds between the rows of that table

    std::string snapshot;  // save a picture of the window to this PNG file and exit
    int         width = 0, height = 0;

    bool help = false;
};

// `args` is the command line without the program's name. Throws std::invalid_argument, with a
// message for the user, if there is something wrong with it.
Options parse_options(const std::vector<std::string>& args);

extern const char* const kUsage;

// Parse what a person types for a position. They throw std::invalid_argument.
double parse_latitude(const std::string& text);   // "29.56", "-33.87", "33.87S"
double parse_longitude(const std::string& text);  // "-95.09", "95.09W", up to 360
double parse_altitude(const std::string& text);   // "14", "14m", "46ft"; returns km

}  // namespace iss
