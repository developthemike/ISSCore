#include "elements.hpp"

#include <cmath>
#include <cstdlib>
#include <map>
#include <sstream>
#include <stdexcept>

#include "time_utils.hpp"

namespace iss {

namespace {

std::string trim(const std::string& s)
{
    const size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

// The whole text must be a number; throws std::runtime_error otherwise.
double number(const std::string& text)
{
    const std::string t = trim(text);
    char* end = nullptr;
    const double value = std::strtod(t.c_str(), &end);
    if (t.empty() || *end != '\0' || !std::isfinite(value))
        throw std::runtime_error("not a number: " + text);
    return value;
}

// Catches damaged data before it gets as far as the orbit model.
void check_ranges(const Elements& e)
{
    if (!(e.eccentricity >= 0.0 && e.eccentricity < 1.0) || !(e.mean_motion > 0.0 && e.mean_motion < 20.0) ||
        !(e.inclination >= 0.0 && e.inclination <= 180.0))
        throw std::runtime_error("orbital elements out of range");
}

// --- Two-line element sets --------------------------------------------------------------

// The last column is the sum of all digits, counting each minus sign as 1, modulo 10.
bool checksum_ok(const std::string& line)
{
    int sum = 0;
    for (size_t i = 0; i < 68; ++i)
        sum += line[i] >= '0' && line[i] <= '9' ? line[i] - '0' : line[i] == '-' ? 1 : 0;
    return line[68] == static_cast<char>('0' + sum % 10);
}

bool is_tle_line(const std::string& line, char which)
{
    return line.size() >= 69 && line[0] == which && line[1] == ' ' && checksum_ok(line);
}

// Columns first to last, counted from 1 as in the format's documentation.
std::string columns(const std::string& line, size_t first, size_t last)
{
    return line.substr(first - 1, last - first + 1);
}

// " 73459-4" means 0.73459e-4.
double packed_exponent(const std::string& field)
{
    const std::string f = field.substr(0, 1) + "." + field.substr(1, 5) + "e" + field.substr(6);
    return number(f);
}

Elements from_tle(const std::string& name, const std::string& line1, const std::string& line2)
{
    Elements e;
    e.name           = name.rfind("0 ", 0) == 0 ? trim(name.substr(2)) : trim(name);
    e.catalog_number = static_cast<int>(number(columns(line1, 3, 7)));
    if (columns(line2, 3, 7) != columns(line1, 3, 7))
        throw std::runtime_error("the two lines are for different satellites");

    const int year = static_cast<int>(number(columns(line1, 19, 20)));
    e.epoch        = utc_from_date(year < 57 ? 2000 + year : 1900 + year, 1, number(columns(line1, 21, 32)));
    e.bstar        = packed_exponent(columns(line1, 54, 61));
    e.inclination  = number(columns(line2, 9, 16));
    e.raan         = number(columns(line2, 18, 25));
    e.eccentricity = number("0." + trim(columns(line2, 27, 33)));
    e.arg_perigee  = number(columns(line2, 35, 42));
    e.mean_anomaly = number(columns(line2, 44, 51));
    e.mean_motion  = number(columns(line2, 53, 63));
    check_ranges(e);
    return e;
}

// --- CSV --------------------------------------------------------------------------------

std::vector<std::string> split_csv(const std::string& line)
{
    std::vector<std::string> fields(1);
    bool quoted = false;
    for (const char c : line) {
        if (c == '"')
            quoted = !quoted;
        else if (c == ',' && !quoted)
            fields.emplace_back();
        else
            fields.back() += c;
    }
    return fields;
}

Elements from_csv(const std::map<std::string, size_t>& header, const std::vector<std::string>& fields)
{
    const auto field = [&](const char* name) -> const std::string& {
        const auto column = header.find(name);
        if (column == header.end() || column->second >= fields.size())
            throw std::runtime_error(std::string("no ") + name);
        return fields[column->second];
    };
    Elements e;
    e.name           = trim(field("OBJECT_NAME"));
    e.catalog_number = static_cast<int>(number(field("NORAD_CAT_ID")));
    if (!parse_utc(trim(field("EPOCH")), e.epoch))
        throw std::runtime_error("bad EPOCH");
    e.mean_motion  = number(field("MEAN_MOTION"));
    e.eccentricity = number(field("ECCENTRICITY"));
    e.inclination  = number(field("INCLINATION"));
    e.raan         = number(field("RA_OF_ASC_NODE"));
    e.arg_perigee  = number(field("ARG_OF_PERICENTER"));
    e.mean_anomaly = number(field("MEAN_ANOMALY"));
    e.bstar        = number(field("BSTAR"));
    check_ranges(e);
    return e;
}

}  // namespace

std::vector<Elements> parse_elements(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        if (!line.empty())
            lines.push_back(line);
    }

    std::vector<Elements> found;
    const auto keep = [&](auto&& read) {
        try {
            found.push_back(read());
        } catch (const std::runtime_error&) {
            // a damaged set: skip it
        }
    };

    if (!lines.empty() && lines[0].rfind("OBJECT_NAME,", 0) == 0) {
        std::map<std::string, size_t> header;
        const std::vector<std::string> names = split_csv(lines[0]);
        for (size_t i = 0; i < names.size(); ++i)
            header[trim(names[i])] = i;
        for (size_t i = 1; i < lines.size(); ++i)
            keep([&] { return from_csv(header, split_csv(lines[i])); });
        return found;
    }

    for (size_t i = 0; i + 1 < lines.size(); ++i) {
        if (!is_tle_line(lines[i], '1') || !is_tle_line(lines[i + 1], '2'))
            continue;
        const bool has_name = i > 0 && !is_tle_line(lines[i - 1], '2');
        keep([&] { return from_tle(has_name ? lines[i - 1] : "", lines[i], lines[i + 1]); });
        ++i;
    }
    return found;
}

Elements parse_iss_elements(const std::string& text)
{
    const std::vector<Elements> all = parse_elements(text);
    const Elements* newest = nullptr;
    for (const Elements& e : all)
        if (e.catalog_number == kIssCatalogNumber && (!newest || e.epoch > newest->epoch))
            newest = &e;
    if (newest)
        return *newest;
    if (all.empty())
        throw std::runtime_error("no valid orbital elements found (expected CelesTrak CSV or a TLE)");
    throw std::runtime_error("the ISS (catalog number 25544) is not among the " + std::to_string(all.size()) +
                             " element set(s) found");
}

}  // namespace iss
