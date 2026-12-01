#pragma once
// core::Land -- s013: fractal landscapes. GTK-free; the selftest checks them.
//
// Not a picture of a set in the plane but a WORLD: a height field made of
// noise at finer and finer scales (fractional Brownian motion -- Mandelbrot's
// model of mountains and coastlines; Musgrave's ridged multifractal; Loren
// Carpenter's subdivided terrain), seen from a camera standing in it, lit by
// a sun through haze. Three styles:
//
//   Rolling   plain fBm: hills and downs
//   Ridged    the ridged multifractal: sharp crests, smooth valleys -- Alps
//   Alien     ridged, then terraced into mesas and cliffs
//
// ── the camera ─────────────────────────────────────────────────────────────
// The view's centre (cx, cy) is where the camera stands on the map (x east,
// y north) and its span is the camera's height ABOVE THE GROUND there (or
// above the water) -- so drag walks, the wheel climbs and dives, and a flight
// between keys (s010's zoom-and-pan path) rises over the land and comes back
// down. Land::heading turns it (0 = looking north), Land::pitch tilts it.
//
// ── the photo as a reference ───────────────────────────────────────────────
// Scott: "the photo is reference to start from". Nothing of the photo is
// pasted in. Its SKYLINE (skyline(): per column, where sky gives way to
// land) becomes a range of mountains in front of the home camera, at the
// height that puts their crests where the photo's are -- the fractal invents
// every detail; `follow` says how strongly. Its LIGHT becomes the colours:
// the sky from its top, the haze from its horizon, far rock and near grass
// from the land under the skyline (photo_colours()).
//
// The heights live in a periodic grid (kGrid x kGrid over kWorld units), so
// the land goes on for ever; repeats are far apart and lost in the haze.
#include "core/Image.hpp"
#include "core/Palette.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace benoit::core {

struct View;

enum class LandStyle { Rolling, Ridged, Alien };
std::string_view land_style_name(LandStyle s);

struct Land {
    LandStyle style   = LandStyle::Ridged;
    std::uint32_t seed = 1;
    double rough   = 0.5;    // 0 smooth .. 1 craggy (how strongly the fine scales count)
    double relief  = 1.0;    // mountain height, x (0.3 .. 3)
    double water   = 0.22;   // the water level, 0 .. 1 of the relief (0 = none)
    double snow    = 0.72;   // the snow line, 0 .. 1 of the relief (1 = none)
    double sun_az  = 210;    // degrees, compass: 0 north, 90 east
    double sun_el  = 22;     // degrees above the horizon
    double heading = 0;      // degrees, compass
    double pitch   = -4;     // degrees, up +
    double haze    = 0.5;    // 0 clear .. 1 thick
    double follow  = 0.8;    // 0 .. 1: how much the photo's skyline shapes the land
    bool   photo_colours = true;   // colours from the photo (when there is one)
    bool operator==(const Land&) const = default;
};

inline constexpr int    kLandGrid  = 2048;   // heights per side
inline constexpr double kLandWorld = 24.0;   // world units per side (it repeats)
inline constexpr double kLandTop   = 1.4;    // world height of relief 1
inline constexpr double kMinAltitude = 0.004, kMaxAltitude = 8.0;
inline constexpr double kLandFov   = 50.0;   // vertical field of view, degrees

// Where the sky meets the land in `photo`: for each of `columns` columns,
// the row (0 top .. 1 bottom). Smoothed; a picture with no clear horizon
// gives its strongest top-to-bottom change.
std::vector<double> skyline(const Image& photo, int columns = 256);

struct LandColours {
    Rgb sky_top{70, 120, 190}, sky_horizon{185, 205, 225}, haze{175, 190, 210};
    Rgb rock{120, 110, 100}, grass{80, 105, 55}, sand{190, 175, 140}, snow{240, 242, 246};
    Rgb water{40, 70, 90}, sun{255, 240, 215};
};
LandColours photo_colours(const Image& photo);   // see the top of the file

// The heights for a Land (and its photo, if any). Built once and cached by
// land_terrain() -- only style, seed, rough, relief, follow and the photo
// change them.
struct Terrain {
    int n = 0;
    double world = kLandWorld;
    std::vector<float> h;    // n x n, world units (0 .. ~kLandTop * relief)
    float hmax = 0;
    LandColours colours;     // from the photo, or the defaults
    double height(double x, double y) const;   // bilinear, periodic; (x, y) the map
};
Terrain build_terrain(const Land& land, const Image* photo, int n = kLandGrid,
                      const std::atomic<bool>* cancel = nullptr);
// The cached terrain for this land + photo (thread-safe; keeps the last two).
std::shared_ptr<const Terrain> land_terrain(const Land& land, const Image* photo);

// The camera's eye height in world units: the ground (or water) under it,
// plus the view's span.
double eye_height(const View& v, const Terrain& t);

struct LandRenderOptions {
    int threads = 0;
    int step = 1;                               // >1: a coarse preview
    const std::atomic<bool>* cancel = nullptr;
    const Image* photo = nullptr;
};
// Render the landscape `v` as seen in a W x H frame, but only the rectangle
// (x0, y0, tw, th) of it, into `out` (tw x th). Returns false if cancelled.
bool render_land(const View& v, int W, int H, int x0, int y0, int tw, int th, Image& out,
                 const LandRenderOptions& opt = {});

// The colour of the ray through pixel (px, py) of a W x H frame -- one
// sample, for the tests and the flight's interest score.
Rgb land_sample(const View& v, const Terrain& t, int W, int H, double px, double py);

}  // namespace benoit::core
