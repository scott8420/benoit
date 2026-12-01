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
// ── s015: weather ──────────────────────────────────────────────────────────
// Rain wears the land (droplet erosion: gullies, fans), gathers downhill into
// streams and lakes (a priority flood gives every place its way down; deep
// basins cut a gorge out), and steep streams fall in steps: pools and
// waterfalls, with spray. A second fractal over the sky gives cumulus, which
// shade the land. Erosion and rivers change the terrain (cached); clouds are
// only drawn.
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

// s014 -- people in the land. Scott chose both: the photo's own person (cut
// out by the subject mask and rebuilt by its fractal decode -- the photo as a
// reference again, not pasted) and figures Benoit invents. Each stands on
// the ground at (x, y) on the map, `size` tall (world units: 1 = 1 km), a
// card that always faces the camera; lit by the land's sun, in the hills'
// shadows, casting its own shadow, hazed with distance, hidden behind hills.
enum class FigureKind { Photo, Standing, Walking, Traveller };
std::string_view figure_kind_name(FigureKind k);
struct Figure {
    FigureKind kind = FigureKind::Traveller;
    double x = 0, y = 0;     // where it stands on the map
    double size = 0.0018;    // its height (1.8 m)
    bool   flip = false;     // mirrored
    bool operator==(const Figure&) const = default;
};
inline constexpr std::size_t kMaxFigures = 24;
inline constexpr double kMinFigure = 0.001, kMaxFigure = 0.6;   // 1 m .. 600 m

struct Land {
    LandStyle style   = LandStyle::Ridged;
    std::uint32_t seed = 1;
    double rough   = 0.5;    // 0 smooth .. 1 craggy (how strongly the fine scales count)
    double relief  = 1.0;    // mountain height, x (0.3 .. 3)
    double water   = 0.12;   // the water level, 0 .. 1 of the relief (0 = none)
    double snow    = 0.72;   // the snow line, 0 .. 1 of the relief (1 = none)
    double sun_az  = 210;    // degrees, compass: 0 north, 90 east
    double sun_el  = 22;     // degrees above the horizon
    double heading = 0;      // degrees, compass
    double pitch   = -4;     // degrees, up +
    double haze    = 0.5;    // 0 clear .. 1 thick
    double follow  = 0.8;    // 0 .. 1: how much the photo's skyline shapes the land
    bool   photo_colours = true;   // colours from the photo (when there is one)
    std::vector<Figure> figures;   // s014
    // s015 -- water at work. A bundle saved before s015 loads with these at 0.
    double erosion = 0.5;    // 0 .. 1: how long rain has worn the land (gullies, fans)
    double rivers  = 0.5;    // 0 .. 1: how many streams (0 none; more: smaller ones too)
    double clouds  = 0.3;    // 0 .. 1: how much of the sky is cloud
    // s016 -- set by a flight, never saved: the camera's bank (degrees,
    // + right wing down) and how far the wind has carried the clouds (km).
    double roll    = 0;
    double drift   = 0;
    bool operator==(const Land&) const = default;
};

inline constexpr int    kLandGrid  = 2048;   // heights per side
inline constexpr double kLandWorld = 24.0;   // world units per side (it repeats)
inline constexpr double kLandTop   = 1.4;    // world height of relief 1
inline constexpr double kMinAltitude = 0.0015, kMaxAltitude = 8.0;   // s014: down to eye height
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
// land_terrain() -- only style, seed, rough, relief, follow, the photo and
// (s015) erosion, rivers and, with rivers, the water level change them.
struct Terrain {
    int n = 0;
    double world = kLandWorld;
    std::vector<float> h;    // n x n, world units (0 .. ~kLandTop * relief)
    float hmax = 0;
    LandColours colours;     // from the photo, or the defaults
    double height(double x, double y) const;   // bilinear, periodic; (x, y) the map

    // s015. Water, on a coarser grid (m x m over the same world).
    int m = 0;
    std::vector<float> w;      // the surface of rivers and lakes (world units); under the ground where dry
    std::vector<float> wet;    // 0 .. 1: how much water gathers there (valley floors, stream banks)
    std::vector<float> spray;  // 0 .. 1: near a waterfall
    std::vector<float> rush;   // a stream's own slope (0 still .. 1+ a fall)
    double water_surface(double x, double y) const;   // -1e9 when there are no rivers
    double wetness(double x, double y) const;
    double mist(double x, double y) const;
    double current(double x, double y) const;
    // The cloud field (cn x cn over the world): 0 .. 1 noise, cut by Land::clouds when drawn.
    int cn = 0;
    std::vector<float> cloud;
    double cloud_noise(double x, double y) const;
    // What was built, for the tests and the status line.
    int river_cells = 0, lake_cells = 0, falls = 0;
};
Terrain build_terrain(const Land& land, const Image* photo, int n = kLandGrid,
                      const std::atomic<bool>* cancel = nullptr);
// s015: wear `h` (m x m, 0 .. 1, periodic) by `drops` raindrops per cell
// (hydraulic erosion: each picks up soil running downhill and lays it down
// where it slows). `z` is the height of 1 in grid cells. Deterministic.
void erode(std::vector<double>& h, int m, double z, double drops, std::uint32_t seed,
           const std::atomic<bool>* cancel = nullptr);
// The cached terrain for this land + photo (thread-safe; keeps the last two).
// With `cancel`: gives up (nullptr) when it is set, e.g. a slider moved on.
std::shared_ptr<const Terrain> land_terrain(const Land& land, const Image* photo,
                                            const std::atomic<bool>* cancel = nullptr);

// The camera's eye height in world units: the ground (or water) under it,
// plus the view's span.
double eye_height(const View& v, const Terrain& t);
// s016: what the span stands on at (x, y): the ground, the sea, or a stream or lake.
double ground_level(const Land& land, const Terrain& t, double x, double y);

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
Rgb land_sample(const View& v, const Terrain& t, int W, int H, double px, double py,
                const Image* photo = nullptr);

// s014. A figure's picture: alpha (0..1) and linear colour, `aspect` = w / h.
struct Sprite {
    int w = 0, h = 0;
    std::vector<float> a, rgb;   // w * h, and 3 * w * h
    double aspect() const { return h > 0 ? static_cast<double>(w) / h : 0.4; }
    bool empty() const { return w <= 0 || h <= 0; }
    float alpha(double u, double v) const;   // u 0..1 left to right, v 0..1 bottom to top
};
// Cached. Photo: needs `photo` (else empty). The others are drawn: a pose of
// capsules (head, body, arms, legs), the traveller in a cloak with a staff.
std::shared_ptr<const Sprite> figure_sprite(FigureKind k, const Image* photo);
// Where the ray through (px, py) meets the land (map x, y). False: the sky.
bool land_pick(const View& v, int W, int H, double px, double py, double& x, double& y,
               const Image* photo = nullptr);
// The figure seen at (px, py) (nearest, not behind a hill), or -1.
int figure_at(const View& v, int W, int H, double px, double py, const Image* photo = nullptr);
// The size a figure gets when placed `dist` away: life size (1.8 m), or a
// 25th of the frame tall if that is bigger (so a far one can be seen).
double figure_size_for(double dist);

}  // namespace benoit::core
