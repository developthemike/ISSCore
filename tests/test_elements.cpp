#include "check.hpp"
#include "elements.hpp"
#include "iss_sample.hpp"
#include "time_utils.hpp"

#include <stdexcept>

using namespace iss;

namespace {

bool iss_is_missing(const std::string& text)
{
    try {
        parse_iss_elements(text);
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

}  // namespace

TEST(tle_and_csv_agree)
{
    const Elements tle = parse_iss_elements(sample::kTle);
    const Elements csv = parse_iss_elements(sample::kCsv);
    for (const Elements& e : {tle, csv}) {
        CHECK(e.name == "ISS (ZARYA)");
        CHECK(e.catalog_number == 25544);
        CHECK_NEAR(e.epoch, utc_from_date(2026, 12, 20.0) + 9 * 3600 + 58 * 60 + 30.321408, 1e-5);
        CHECK_NEAR(e.inclination, 51.6318, 1e-12);
        CHECK_NEAR(e.raan, 98.3758, 1e-12);
        CHECK_NEAR(e.eccentricity, 0.0006892, 1e-15);
        CHECK_NEAR(e.arg_perigee, 148.4938, 1e-12);
        CHECK_NEAR(e.mean_anomaly, 211.6465, 1e-12);
        CHECK_NEAR(e.mean_motion, 15.49931469, 1e-12);
        CHECK_NEAR(e.bstar, 0.73459e-4, 1e-15);
    }
}

TEST(tle_works_without_a_name_and_with_a_numbered_one)
{
    const std::string lines = std::string(sample::kTle).substr(std::string(sample::kTle).find("1 25544"));
    CHECK(parse_iss_elements(lines).name.empty());
    CHECK(parse_iss_elements("0 ISS (ZARYA)\n" + lines).name == "ISS (ZARYA)");
}

TEST(csv_columns_can_come_in_any_order)
{
    const Elements e = parse_iss_elements(
        "OBJECT_NAME,NORAD_CAT_ID,BSTAR,EPOCH,MEAN_ANOMALY,ARG_OF_PERICENTER,RA_OF_ASC_NODE,INCLINATION,"
        "ECCENTRICITY,MEAN_MOTION\n"
        "\"ISS, all of it\",25544,-1e-5,2026-12-20T00:00:00,4,3,2,51.6,0.001,15.5\n");
    CHECK(e.name == "ISS, all of it");
    CHECK_NEAR(e.bstar, -1e-5, 0.0);
    CHECK_NEAR(e.raan, 2.0, 0.0);
    CHECK_NEAR(e.arg_perigee, 3.0, 0.0);
    CHECK_NEAR(e.mean_anomaly, 4.0, 0.0);
}

TEST(damaged_elements_are_not_used)
{
    std::string tle = sample::kTle;
    CHECK(!iss_is_missing(tle));
    tle.replace(tle.find("51.6318"), 7, "51.6319");  // one digit wrong: the checksum catches it
    CHECK(iss_is_missing(tle));

    std::string csv = sample::kCsv;
    csv.replace(csv.find("15.49931469"), 11, "x");
    CHECK(iss_is_missing(csv));

    CHECK(iss_is_missing(""));
    CHECK(iss_is_missing("No GP data found"));
    CHECK(iss_is_missing("<!DOCTYPE html><html><body>403 Forbidden</body></html>"));
}

TEST(the_iss_is_picked_out_of_a_list)
{
    const std::string other = "1 06251U 62025E   06176.82412014  .00008885  00000-0  12808-3 0  3985\n"
                              "2 06251  58.0579  54.0425 0030035 139.1568 221.1854 15.56387291  6774\n";
    CHECK(iss_is_missing(other));
    CHECK(parse_iss_elements(other + sample::kTle).catalog_number == 25544);
    CHECK(parse_elements(other + sample::kTle + other).size() == 3);
}

TEST(the_newest_set_is_used)
{
    const std::string csv = sample::kCsv;
    const std::string row = csv.substr(csv.find("ISS (ZARYA)"));
    std::string       later = row;
    later.replace(later.find("2026-12-20"), 10, "2026-12-21");
    CHECK_NEAR(parse_iss_elements(csv + later + row).epoch - parse_iss_elements(csv).epoch, 86400.0, 1e-5);
}
