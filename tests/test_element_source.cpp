// Runs against a stand-in for curl, so that no test touches the network.
#include "check.hpp"
#include "element_source.hpp"
#include "iss_sample.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#ifdef _WIN32
#include <process.h>
#define getpid                         _getpid
#define setenv(name, value, overwrite) _putenv_s(name, value)
#define unsetenv(name)                 _putenv_s(name, "")
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace iss;

namespace {

#ifdef _WIN32
const char* const kPathSeparator = ";";
const char* const kCacheVariable = "LOCALAPPDATA";
#else
const char* const kPathSeparator = ":";
const char* const kCacheVariable = "XDG_CACHE_HOME";
#endif

// A temporary directory with the fake curl at the front of PATH and an empty cache.
class FakeNetwork {
public:
    FakeNetwork() : root_(fs::temp_directory_path() / ("isscore-test-" + std::to_string(getpid())))
    {
        fs::remove_all(root_);
        fs::create_directories(root_ / "bin");
        old_path_ = std::getenv("PATH");
        setenv("PATH", ((root_ / "bin").string() + kPathSeparator + old_path_).c_str(), 1);
        setenv(kCacheVariable, (root_ / "cache").string().c_str(), 1);
    }
    ~FakeNetwork()
    {
        setenv("PATH", old_path_.c_str(), 1);
        unsetenv(kCacheVariable);
        fs::remove_all(root_);
    }

    // What curl will do from now on: print `body`, then the HTTP code as --write-out does.
    void answer(const std::string& body, const std::string& http_code, int exit_code = 0)
    {
        std::ofstream(root_ / "body") << body;
#ifdef _WIN32
        // A batch file with the same effect. The line break it adds to `calls` is 2 bytes too.
        std::ofstream(root_ / "bin" / "curl.cmd") << "@echo.>> \"%~dp0..\\calls\"\n@type \"%~dp0..\\body\"\n@echo.\n"
                                                  << "@<nul set /p \"=" << http_code << "\"\n@exit /b " << exit_code << "\n";
#else
        std::ofstream(root_ / "bin" / "curl") << "#!/bin/sh\necho x >> '" << (root_ / "calls").string() << "'\ncat '"
                                              << (root_ / "body").string() << "'\nprintf '\\n" << http_code
                                              << "'\nexit " << exit_code << "\n";
        fs::permissions(root_ / "bin" / "curl", fs::perms::owner_all);
#endif
    }
    int calls() const
    {
        std::error_code error;
        const auto      size = fs::file_size(root_ / "calls", error);
        return error ? 0 : static_cast<int>(size / 2);
    }
    fs::path cache() const { return root_ / "cache" / "isscore" / "iss.csv"; }
    void     age_cache(double hours) const
    {
        fs::last_write_time(cache(), fs::file_time_type::clock::now() -
                                         std::chrono::seconds(static_cast<long>(hours * 3600.0)));
    }

private:
    fs::path    root_;
    std::string old_path_;
};

std::string failure()
{
    try {
        load_current_elements();
        return "";
    } catch (const std::runtime_error& error) {
        return error.what();
    }
}

}  // namespace

TEST(elements_are_downloaded_once_per_two_hours)
{
    FakeNetwork network;
    network.answer(sample::kCsv, "200");
    const LoadedElements first = load_current_elements();
    CHECK(first.elements.catalog_number == 25544);
    CHECK(first.warning.empty());
    CHECK(network.calls() == 1);
    load_current_elements();
    network.age_cache(1.9);
    load_current_elements();
    CHECK(network.calls() == 1);  // still fresh
    network.age_cache(2.1);
    load_current_elements();
    CHECK(network.calls() == 2);
}

TEST(a_failed_update_falls_back_to_the_old_copy)
{
    FakeNetwork network;
    network.answer(sample::kCsv, "200");
    load_current_elements();
    network.age_cache(30.0);

    network.answer("<html>You are blocked</html>", "403");
    const LoadedElements blocked = load_current_elements();
    CHECK(blocked.elements.catalog_number == 25544);
    CHECK(blocked.warning.find("HTTP 403") != std::string::npos);
    CHECK(blocked.warning.find("30.0 h ago") != std::string::npos);
    CHECK(network.calls() == 2);  // one attempt, no retries

    network.answer("curl: (6) Could not resolve host: celestrak.org", "000", 6);
    CHECK(load_current_elements().warning.find("(6) Could not resolve host") != std::string::npos);

    // A reply that is not element data must not replace the copy.
    network.answer("No GP data found", "200");
    CHECK(!load_current_elements().warning.empty());
    network.age_cache(0.0);
    CHECK(load_current_elements().elements.catalog_number == 25544);
}

TEST(without_a_copy_a_failure_is_reported)
{
    FakeNetwork network;
    network.answer("", "301");
    CHECK(failure().find("HTTP 301") != std::string::npos);
    network.answer("curl: (28) Connection timed out", "000", 28);
    CHECK(failure().find("(28) Connection timed out") != std::string::npos);
    network.answer("", "", 127);  // as when the shell cannot find curl
    CHECK(failure().find("is it installed?") != std::string::npos);
    CHECK(!fs::exists(network.cache()));
}

TEST(a_damaged_copy_is_replaced)
{
    FakeNetwork network;
    network.answer(sample::kCsv, "200");
    load_current_elements();
    std::ofstream(network.cache()) << "garbage";
    CHECK(load_current_elements().warning.empty());
    CHECK(network.calls() == 2);
}

TEST(elements_are_read_from_a_file)
{
    const fs::path path = fs::temp_directory_path() / ("isscore-test-" + std::to_string(getpid()) + ".tle");
    std::ofstream(path) << sample::kTle;
    CHECK(load_elements_file(path.string()).elements.name == "ISS (ZARYA)");
    CHECK(load_elements_file(path.string()).origin == path.filename().string());
    fs::remove(path);
    bool missing = false;
    try {
        load_elements_file(path.string());
    } catch (const std::runtime_error&) {
        missing = true;
    }
    CHECK(missing);
}
