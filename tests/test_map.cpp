#include "check.hpp"
#include "map_raster.hpp"

#include <cstdlib>

using namespace iss;

namespace {

constexpr MapColors kColors{0x000001, 0x000002, 0x000003, 0x000004, 0x000005, 0x000006, 0x000007};

// What the map shows at a place: a colour from kColors.
uint32_t at(double latitude, double longitude)
{
    const Image image = draw_map(MapView::around({latitude, longitude, 0.0}, 2.0, 9, 9), kColors, false, 1.0f);
    const uint8_t* p  = &image.rgba[(4 * 9 + 4) * 4];
    return static_cast<uint32_t>(p[0] << 16 | p[1] << 8 | p[2]);
}

}  // namespace

TEST(the_built_in_map_decodes)
{
    const MapData& map = map_data();
    for (const std::vector<MapPath>& layer : map.layers) {
        CHECK(layer.size() > 400);
        for (const MapPath& path : layer)
            CHECK(path.count >= 2 && path.first + path.count <= map.points.size() && path.west >= -180.0f &&
                  path.east <= 180.0f && path.south >= -90.0f && path.north <= 90.0f);
    }
    CHECK(map.cities.size() > 7000);
    CHECK(map.cities.front().name == "Tokyo");
    for (const City& city : map.cities)
        CHECK(!city.name.empty() && std::abs(city.latitude) <= 90.0f && std::abs(city.longitude) <= 180.0f);
}

TEST(land_sea_and_lakes_are_where_they_belong)
{
    CHECK(at(29.5593, -95.0900) == kColors.land);    // Houston
    CHECK(at(26.0, -92.0) == kColors.sea);           // Gulf of Mexico
    CHECK(at(47.7, -87.5) == kColors.lake);          // Lake Superior
    CHECK(at(42.0, 51.0) != kColors.land);           // Caspian Sea
    CHECK(at(-25.0, 134.0) == kColors.land);         // Australia
    CHECK(at(-29.6, 28.2) == kColors.land);          // Lesotho
    CHECK(at(-80.0, 0.0) == kColors.land);           // Antarctica
    CHECK(at(0.0, -150.0) == kColors.sea);           // Pacific
}

TEST(the_map_continues_across_the_date_line)
{
    // Chukotka is land on both sides of 180 degrees, so a view from either side must show all of it.
    for (const double centre : {179.9, -179.9}) {
        const MapView view  = MapView::around({68.0, centre, 0.0}, 60.0, 101, 101);
        const Image   image = draw_map(view, kColors, false, 1.0f);
        for (const double longitude : {179.0, 179.95, -179.95, -179.0}) {
            const auto x = static_cast<size_t>(view.x(longitude)), y = static_cast<size_t>(view.y(68.0));
            CHECK(x < 101 && y < 101);
            CHECK(image.rgba[(y * 101 + x) * 4 + 2] == kColors.land);
        }
    }
}

TEST(views_are_to_scale)
{
    const MapView view = MapView::around({60.0, 10.0, 0.0}, 100.0, 400, 300);
    CHECK_NEAR(view.x(10.0), 200.0, 1e-9);
    CHECK_NEAR(view.y(60.0), 150.0, 1e-9);
    const Geodetic north = travel({60.0, 10.0, 0.0}, 0.0, 100.0), east = travel({60.0, 10.0, 0.0}, 90.0, 100.0);
    CHECK_NEAR(view.y(north.latitude), 0.0, 0.1);      // 100 km up is the top edge
    CHECK_NEAR(view.x(east.longitude), 350.0, 0.5);    // and 100 km right as many pixels
    const MapView world = MapView::world(720, 360);
    CHECK_NEAR(world.x(-180.0), 0.0, 1e-9);
    CHECK_NEAR(world.y(90.0), 0.0, 1e-9);
    CHECK_NEAR(world.x(90.0), 540.0, 1e-9);
}

TEST(the_poles_can_be_drawn)
{
    for (const double latitude : {-90.0, 90.0}) {
        const Image image = draw_map(MapView::around({latitude, 0.0, 0.0}, 300.0, 200, 200), kColors, true, 1.0f);
        CHECK(image.rgba.size() == 200 * 200 * 4);
    }
}
