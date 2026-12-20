#!/usr/bin/env python3
"""Builds data/map.bin, the world map that is compiled into isscore.

The source is Natural Earth (https://www.naturalearthdata.com), 1:10m scale, which is in the
public domain. The outlines are thinned to a few hundred metres and stored on a 0.001 degree
grid, which turns about 80 MB of GeoJSON into under 2 MB.

    tools/make_map_data.py                  download the layers, write data/map.bin
    tools/make_map_data.py --source DIR     use *.geojson files that are already in DIR

Needs only the Python standard library. map.bin is checked in, so building isscore does not
need this script.

File format (all integers are LEB128 varints unless noted; src/map_data.cpp reads it):

    "ISSMAP1\\n"                              8 bytes
    layer count
    per layer:   path count
      per path:  rank, point count, then zigzag (dlon, dlat) in 0.001 degrees from the previous
                 point. The first point is relative to 0, 0. Polygons are not closed explicitly;
                 outer rings run counter-clockwise and holes clockwise.
    city count
    per city:    zigzag lon, zigzag lat (0.001 degrees), rank, population in thousands,
                 name length, name (ASCII)

`rank` is Natural Earth's min_zoom rounded down: the lower, the more important.
"""

import argparse
import json
import math
import pathlib
import sys
import urllib.request

RELEASE = "v5.1.2"
BASE_URL = f"https://raw.githubusercontent.com/nvkelso/natural-earth-vector/{RELEASE}/geojson"

SCALE = 1000  # grid steps per degree

# name, Natural Earth file, is it polygons?, tolerance in degrees, highest min_zoom to keep,
# smallest polygon to keep in square degrees. The order is the Layer enum in src/map_data.hpp.
LAYERS = [
    ("land", "ne_10m_land", True, 0.004, 99, 0.0),
    ("urban", "ne_10m_urban_areas", True, 0.006, 99, 0.002),
    ("lakes", "ne_10m_lakes", True, 0.005, 99, 0.0005),
    ("rivers", "ne_10m_rivers_lake_centerlines", False, 0.006, 7, 0.0),
    ("states", "ne_10m_admin_1_states_provinces_lines", False, 0.005, 8, 0.0),
    ("countries", "ne_10m_admin_0_boundary_lines_land", False, 0.004, 99, 0.0),
]
CITIES = "ne_10m_populated_places_simple"


def load(source, name):
    if source:
        return json.loads((source / f"{name}.geojson").read_text(encoding="utf-8"))["features"]
    url = f"{BASE_URL}/{name}.geojson"
    print(f"downloading {url}", file=sys.stderr)
    with urllib.request.urlopen(url, timeout=120) as response:
        return json.load(response)["features"]


def prop(feature, name, default=None):
    """Property lookup that ignores case: the layers disagree on it."""
    for key, value in feature["properties"].items():
        if key.lower() == name:
            return default if value is None else value
    return default


def simplify(points, tolerance):
    """Douglas-Peucker. Keeps the first and the last point."""
    if len(points) < 3:
        return points
    keep = [False] * len(points)
    keep[0] = keep[-1] = True
    stack = [(0, len(points) - 1)]
    while stack:
        first, last = stack.pop()
        ax, ay = points[first]
        bx, by = points[last]
        k = math.cos(math.radians(min(89.0, abs(ay + by) / 2)))  # a degree of longitude shrinks
        dx, dy = (bx - ax) * k, by - ay
        length2 = dx * dx + dy * dy
        worst, index = tolerance * tolerance, -1
        for i in range(first + 1, last):
            px, py = (points[i][0] - ax) * k, points[i][1] - ay
            t = 0.0 if length2 == 0 else max(0.0, min(1.0, (px * dx + py * dy) / length2))
            ex, ey = px - t * dx, py - t * dy
            distance2 = ex * ex + ey * ey
            if distance2 > worst:
                worst, index = distance2, i
        if index >= 0:
            keep[index] = True
            stack.append((first, index))
            stack.append((index, last))
    return [p for p, k in zip(points, keep) if k]


def to_grid(points):
    """Rounds to the grid and drops points that fall on their predecessor."""
    out = []
    for lon, lat in points:
        p = (round(lon * SCALE), round(lat * SCALE))
        if not out or out[-1] != p:
            out.append(p)
    return out


def signed_area(ring):
    """Twice the area of a ring in grid steps, positive if it runs counter-clockwise."""
    return sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(ring, ring[1:] + ring[:1]))


def polygon_paths(geometry, tolerance, min_area):
    polygons = geometry["coordinates"]
    if geometry["type"] == "Polygon":
        polygons = [polygons]
    for polygon in polygons:
        for number, ring in enumerate(polygon):
            path = to_grid(simplify([tuple(p[:2]) for p in ring], tolerance))
            if len(path) > 1 and path[0] == path[-1]:
                path.pop()
            area = signed_area(path) if len(path) >= 3 else 0
            if abs(area) / 2 <= min_area * SCALE * SCALE:
                if number == 0:
                    break  # the outline is too small, so its holes go too
                continue
            if (area > 0) != (number == 0):
                path.reverse()
            yield path


def join_lines(lines):
    """Chains lines that meet end to end. Many borders come cut into very short pieces, which
    would neither simplify nor compress well."""
    ends = {}
    for index, line in enumerate(lines):
        for point in (line[0], line[-1]):
            ends.setdefault(point, []).append(index)
    used = [False] * len(lines)
    for index, line in enumerate(lines):
        if used[index]:
            continue
        used[index] = True
        chain = list(line)
        for _ in range(2):  # grow at one end, then turn round and grow at the other
            while len(ends[chain[-1]]) == 2:
                following = [i for i in ends[chain[-1]] if not used[i]]
                if not following:
                    break
                used[following[0]] = True
                piece = lines[following[0]]
                chain += piece[1:] if piece[0] == chain[-1] else piece[-2::-1]
            chain.reverse()
        yield chain


def line_paths(geometry, tolerance):
    lines = geometry["coordinates"]
    if geometry["type"] == "LineString":
        lines = [lines]
    lines = [[tuple(p[:2]) for p in line] for line in lines if len(line) >= 2]
    for line in join_lines(lines):
        path = to_grid(simplify(line, tolerance))
        if len(path) >= 2:
            yield path


def varint(out, value):
    while value >= 0x80:
        out.append(value & 0x7F | 0x80)
        value >>= 7
    out.append(value)


def zigzag(out, value):
    varint(out, value * 2 if value >= 0 else -value * 2 - 1)


def main():
    root = pathlib.Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="Build data/map.bin from Natural Earth.")
    parser.add_argument("--source", type=pathlib.Path, help="directory with the .geojson files")
    parser.add_argument("--output", type=pathlib.Path, default=root / "data" / "map.bin")
    args = parser.parse_args()

    out = bytearray(b"ISSMAP1\n")
    varint(out, len(LAYERS))
    for name, file, polygons, tolerance, max_rank, min_area in LAYERS:
        paths = []
        for feature in load(args.source, file):
            geometry = feature["geometry"]
            if not geometry or not geometry["coordinates"]:
                continue
            rank = int(prop(feature, "min_zoom", 0))
            if rank > max_rank:
                continue
            found = (polygon_paths(geometry, tolerance, min_area) if polygons
                     else line_paths(geometry, tolerance))
            paths += [(rank, path) for path in found]
        start = len(out)
        varint(out, len(paths))
        for rank, path in paths:
            varint(out, rank)
            varint(out, len(path))
            x = y = 0
            for px, py in path:
                zigzag(out, px - x)
                zigzag(out, py - y)
                x, y = px, py
        print(f"{name:10} {len(paths):6} paths {sum(len(p) for _, p in paths):7} points "
              f"{len(out) - start:7} bytes", file=sys.stderr)

    cities = []
    for feature in load(args.source, CITIES):
        lon, lat = feature["geometry"]["coordinates"][:2]
        label = prop(feature, "nameascii", "").encode("ascii", "ignore")
        if label:
            cities.append((int(prop(feature, "min_zoom", 9)), int(prop(feature, "pop_max", 0)),
                           round(lon * SCALE), round(lat * SCALE), label))
    cities.sort(key=lambda c: (-c[1], c[0], c[4]))  # largest first: the order labels are placed
    start = len(out)
    varint(out, len(cities))
    for rank, population, x, y, label in cities:
        zigzag(out, x)
        zigzag(out, y)
        varint(out, rank)
        varint(out, max(0, population) // 1000)
        varint(out, len(label))
        out += label
    print(f"{'cities':10} {len(cities):6} {'':22}{len(out) - start:7} bytes", file=sys.stderr)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(out)
    print(f"wrote {args.output} ({len(out)} bytes)", file=sys.stderr)


if __name__ == "__main__":
    main()
