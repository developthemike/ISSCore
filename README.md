# ISSCore: ISS passes with Doppler-corrected frequencies

A C++20 program that predicts when the International Space Station passes over a place, and
which frequencies to tune a radio to while it does. It shows the ISS's track on a live world map,
a map of your location, the next passes, and the corrected transmit and receive frequencies for
talking to its crew by amateur radio (144.490 MHz up, 145.800 MHz down).

![isscore during a pass over Houston: a world map with the ISS, its track and the area that can see it, a map of the surroundings, the list of passes, the corrected frequencies as numbers, curves and a table, and the path of the pass across the sky](docs/screenshot.png)

*Three and a half minutes into a pass over the Johnson Space Center in Houston.*

> **Disclaimer:** This repository was created and developed with AI-assisted tools.

## Build

Needs a C++20 compiler, CMake 3.20+, GLFW 3.3+ and OpenGL, and the `curl` program at run time.

```sh
sudo apt install build-essential cmake libglfw3-dev libgl-dev curl   # Debian/Ubuntu
brew install cmake glfw                                              # macOS
cmake -S . -B build
cmake --build build -j
```

On macOS, the compiler comes with Xcode or its command line tools, and OpenGL and `curl` with the
system. To build without an installed GLFW, add `-DISSCORE_FETCH_GLFW=ON` to the first `cmake`
command: the build then downloads GLFW 3.4 itself.

On Windows, all it takes is Visual Studio with the **Desktop development with C++** workload: CMake
comes with it, `curl` with Windows, and the build downloads GLFW 3.4 itself. In a **Developer
PowerShell for VS**:

```powershell
cmake -S . -B build
cmake --build build --config Release -j
```

The first build downloads [Dear ImGui](https://github.com/ocornut/imgui) 1.93.0. Tested on Ubuntu
26.04 with GCC 15, on Wayland and X11, on Windows 11 with Visual Studio 2026, and on macOS 27
(Apple silicon) with Xcode 27.

## Run

```sh
./build/isscore --lat 29.5593 --lon -95.09 --alt 14     # degrees, and metres above sea level
./build/isscore --lat 29.5593N --lon 95.09W --alt 46ft  # the same place
./build/isscore                                         # type the place into the window instead
```

On Windows the program is `.\build\Release\isscore.exe`; the options are the same.

Add any of these; `--help` lists the rest:

| Option | Effect |
|---|---|
| `--no-gui` | print the passes and a table of frequencies instead of opening the window |
| `--pass 3 --step 10` | print that table for the third pass, with a line every 10 s |
| `--min-elevation 10` | count the ISS as in view only above 10°, for example because of trees |
| `--time 2026-12-24T18:00` | start from this time (UTC) instead of now |
| `--utc` | show times in UTC instead of local time |
| `--tx 145.990 --rx 437.800` | use other frequencies (MHz), here those of the ISS's repeater |
| `--elements iss.tle` | use your own orbital elements, CelesTrak CSV or TLE, and no network |
| `--snapshot passes.png` | save a picture of the window and exit |

| In the window | Action |
|---|---|
| Up / Down, or click | choose a pass |
| Mouse over a chart or the table | show that moment in all of them |
| Wheel over the place map | zoom, from 25 to 3000 km around you |
| U, or click on a clock | switch between local time and UTC |
| "Export pass" button | save the chosen pass as JSON in the current folder, e.g. `iss-20261221-074150Z.json`: time (UTC), azimuth, elevation, transmit and receive frequency |
| Esc / Q | quit |

## What's on screen

- **World map:** the ISS now, the area that can see it, its track for the next two orbits with a
  dot every 10 minutes, and the chosen pass in white. The night side is darker.
- **Your place:** the surroundings. Zoomed out, the map shows the chosen pass minute by minute, and
  rings for how high the ISS stands in your sky: over the "30° up" ring it is 30° above your
  horizon.
- **Next passes:** when the ISS rises (AOS, acquisition of signal) and sets (LOS, loss of signal),
  in which direction, and how high it gets. Azimuths are degrees clockwise from true north. The
  slider sets the elevation from which the ISS counts as in view.
- **Tuning:** the corrected frequencies now, or at the start of the pass, then through the whole
  pass as curves (kHz from the nominal frequency) and as a table. Windows less than 1450 wide
  leave out the curves.
- **Sky:** the pass as seen from your place, like a compass: the horizon is the outer circle and
  the middle is straight up.

## On the air

The ISS moves at up to 6.9 km/s relative to you. That shifts its frequencies by up to 3.4 kHz on
2 m and up to 10.1 kHz on 70 cm. While it approaches, its signal arrives too high and yours must be
sent low; after the highest point it is the other way round. *Transmit* is what to send so that the
ISS receives its uplink frequency, and *Receive* is where its downlink arrives.

The defaults are for voice contacts with the crew. Set other frequencies with `--tx` and `--rx`;
these are some that [ARISS lists](https://www.ariss.org/contact-the-iss.html):

| Use | Options |
|---|---|
| Voice, from the Americas, the Pacific and southern Asia | none needed: 144.490 up, 145.800 down |
| Voice, from Europe, Russia and Africa | `--tx 145.200` |
| FM repeater, which needs a 67 Hz (CTCSS) tone | `--tx 145.990 --rx 437.800` |

Which of these work depends on the mode the station's radios are in, and the crew can only answer
when their schedule allows. [ARISS lists the current status](https://www.ariss.org/current-status-of-iss-stations.html),
including times when the radios are off, for example during spacewalks. Transmitting needs an
amateur radio licence.

## How accurate is it?

- **Calculation:** the orbit model is SGP4, which the published elements are made for. It matches
  the official verification data for low orbits to 2 mm. For 360 sightings from 10 places,
  rise and set times agree with [Skyfield](https://rhodesmill.org/skyfield/) to 0.4 s, directions
  to 0.005° and Doppler shifts to 1 Hz.
- **Orbital elements:** these set the real limit. Drag and reboosts change the ISS's orbit all the
  time, so predictions are best for the first few days after the elements' epoch, which is shown at
  the bottom of the window. Beyond 7 days a warning appears, because times may be off by minutes.
- **Horizon:** it is taken as flat and unobstructed, and refraction is ignored.

## Where the data comes from

- **Orbital elements:** [CelesTrak](https://celestrak.org), catalog number 25544. As its
  [usage policy](https://celestrak.org/usage-policy.php) asks, the program downloads them at most
  every 2 hours and does not retry after an error. The last copy stays in `~/.cache/isscore` (on
  Windows in `%LOCALAPPDATA%\isscore`), and is used, with a warning, when there is no network.
- **Maps:** [Natural Earth](https://www.naturalearthdata.com) 1:10m, public domain. They are compiled
  into the program. `tools/make_map_data.py` rebuilds `data/map.bin` from the originals.

## Test

```sh
ctest --test-dir build --output-on-failure              # on Windows, add -C Release
```

The tests need no window and no network. They check the orbit model, passes and Doppler shifts
against the references above, and the download rules with a stand-in for `curl`.
`cmake -DISSCORE_BUILD_GUI=OFF` builds only the text mode and the tests, without GLFW or OpenGL.

## Code layout

| File | Contents |
|---|---|
| `src/elements.cpp`, `element_source.cpp` | orbital elements: file formats, download and cache |
| `src/sgp4.cpp` | the orbit model |
| `src/geodesy.cpp`, `time_utils.cpp` | coordinates, directions, the sun, dates and the Earth's rotation |
| `src/passes.cpp` | finds the passes; Doppler correction |
| `src/report.cpp`, `options.cpp`, `main.cpp` | text output, command line |
| `src/map_data.cpp`, `map_raster.cpp` | the built-in map: decoding and drawing |
| `src/gui.cpp` | window, layout, panels, input |
| `src/map_view.cpp`, `charts.cpp`, `theme.cpp` | the two maps, the sky and Doppler charts, colours and labels |
| `src/png.cpp` | PNG writer for snapshots |
| `tests/` | unit tests, run by `ctest` |
