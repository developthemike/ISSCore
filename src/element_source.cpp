#include "element_source.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>

#include "time_utils.hpp"

#ifdef _WIN32
#define popen  _popen
#define pclose _pclose
#endif

namespace fs = std::filesystem;

namespace iss {

namespace {

const std::string kUrl = "https://celestrak.org/NORAD/elements/gp.php?CATNR=25544&FORMAT=CSV";

std::string read_file(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("cannot read the file");
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

// Where the last download is kept. Empty if the system does not say where such files belong.
fs::path cache_path()
{
    const auto directory = [](const char* variable) {
        const char* value = std::getenv(variable);
        return value ? fs::path(value) : fs::path();
    };
#ifdef _WIN32
    const fs::path base = directory("LOCALAPPDATA");
#else
    fs::path base = directory("XDG_CACHE_HOME");
    if (base.empty() && !directory("HOME").empty())
        base = directory("HOME") / ".cache";
#endif
    return base.empty() ? fs::path() : base / "isscore" / "iss.csv";
}

// Failing to save only means downloading again next time, so errors are ignored. Writing to a
// second file first means an interrupted write cannot damage the copy.
void save(const fs::path& path, const std::string& text)
{
    if (path.empty())
        return;
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    const fs::path part = path.string() + ".part";
    {
        std::ofstream file(part, std::ios::binary | std::ios::trunc);
        file << text;
        if (!file.flush())
            return;
    }
    fs::rename(part, path, error);
}

// Runs the curl program, which comes with macOS, Windows and most Linux systems, so that no HTTP
// and TLS library is needed. Anything but a plain success is an error: CelesTrak wants programs
// to stop and tell a person rather than to follow redirects or try again.
std::string download(const std::string& url)
{
    const std::string command =
        "curl --silent --show-error --max-time 20 --write-out \"\\n%{http_code}\" \"" + url + "\" 2>&1";
    FILE* pipe = popen(command.c_str(), "r");
    if (!pipe)
        throw std::runtime_error("could not run curl");
    std::string           text;
    std::array<char, 4096> buffer;
    while (const size_t n = std::fread(buffer.data(), 1, buffer.size(), pipe))
        text.append(buffer.data(), n);
    const bool ok = pclose(pipe) == 0;

    const size_t      last_line = text.rfind('\n');
    const std::string http_code = last_line == std::string::npos ? "" : text.substr(last_line + 1);
    if (!ok) {
        const size_t message = text.find("curl: ");
        throw std::runtime_error(message == std::string::npos
                                     ? "could not run curl (is it installed?)"
                                     : text.substr(message, text.find('\n', message) - message));
    }
    if (http_code != "200")
        throw std::runtime_error("CelesTrak answered HTTP " + http_code + "; open " + url + " to see why");
    return text.substr(0, last_line);
}

}  // namespace

LoadedElements load_current_elements()
{
    const fs::path cache = cache_path();

    std::optional<Elements> old;
    double                  old_age = 0.0;
    try {
        const std::chrono::duration<double> age = fs::file_time_type::clock::now() - fs::last_write_time(cache);
        old     = parse_iss_elements(read_file(cache));
        old_age = age.count();
    } catch (const std::runtime_error&) {
        // There is no usable copy. (fs::filesystem_error is a runtime_error too.)
    }
    if (old && old_age >= 0.0 && old_age < kRefreshInterval)
        return {*old, "CelesTrak", ""};

    try {
        const std::string text = download(kUrl);
        const Elements    elements = parse_iss_elements(text);  // throws before a bad reply is saved
        save(cache, text);
        return {elements, "CelesTrak", ""};
    } catch (const std::runtime_error& error) {
        if (!old)
            throw;
        return {*old, "CelesTrak", "Using the orbital elements from " + format_age(old_age) + " ago: " + error.what()};
    }
}

LoadedElements load_elements_file(const std::string& path)
{
    try {
        return {parse_iss_elements(read_file(path)), fs::path(path).filename().string(), ""};
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(path + ": " + error.what());
    }
}

}  // namespace iss
