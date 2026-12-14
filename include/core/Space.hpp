#pragma once
// core::Space -- fictional space scenes. GTK-free; the selftest checks them.
//
// Scott: "i would love to see things like the orion nebula". Not a set in the
// plane and not a camera in a world, but a SKY: a picture that goes on in
// every direction, made of the same fractal noise as the landscapes (fBm and
// Musgrave's ridged multifractal), bent by DOMAIN WARPING (the noise looks up
// noise -- Inigo Quilez's trick, the way gas is stirred), and lit the way an
// emission nebula is lit.
//
// ── an emission nebula, the way the sky makes one ──────────────────────────
// A few young, very hot stars (the Orion Nebula's Trapezium) sit inside a
// cloud of hydrogen. Their ultraviolet light strips the gas, and the gas
// glows in the colours of its elements: hydrogen-alpha red over the whole
// cloud, doubly ionised oxygen teal-green close to the stars where the light
// is fiercest, sulphur deep red at the cloud's fringes. Cold dust in front
// shows as dark lanes and knots that dim and redden what lies behind, and is
// lit brown-orange at its edges. Field stars are scattered through it all.
//
//   gas      how much gas there is, and how far the cloud spreads
//   dust     how thick the dark lanes are
//   stars    how many field stars
//   swirl    how strongly the gas is stirred (the domain warp)
//   glow     the exposure: faint and moody .. blown-out bright
//   core     how bright the young stars are, so how far their light reaches
//
// Colours (Scott: "can it have a color scheme setting?"): a scheme gives each
// of the three glowing gases its colour. Natural (the eye's colours, hydrogen
// red and oxygen teal, as Orion), Hubble (the "Pillars of Creation" mapping:
// sulphur red, hydrogen gold, oxygen blue), Ember, Ice, Rose, Emerald, Mono
// (black and white, the whole sky), Palette (the view's palette, by how
// brightly the gas glows), or Custom (three colours you pick).
// Bundles save the scheme by name, so the enum order is free.
//
// ── s018: galaxies and starfields ────────────────────────────────────────
// Galaxy: a spiral seen at a tilt. Its arms are logarithmic spirals (the
// density waves of Lin and Shu: theta = ln(r) / tan(pitch)), ragged with
// warped noise; old yellow stars in the bulge, young blue ones along the
// arms with pink knots where new stars light their hydrogen, and dust lanes
// on the arms' inner edges. Starfield: the Milky Way seen from inside, a
// band of unresolved starlight split by dark dust, the stars thickening
// towards it, and far galaxies as faint smudges.
//
// ── s019: planets ──────────────────────────────────────────────────────────
// A sphere in front of the sky, lit from one side by a sun off the picture:
// its surface is 3D fractal noise on the sphere (continents and seas, ice
// cracks, or a gas giant's bands stirred into storms), its atmosphere a
// rim of scattered light that is brightest towards the sun, its rings a
// tilted disc of bands that passes in front below and behind above, and a
// small moon beside it. It hides the sky behind it. Zoom in and the surface
// keeps its detail.
//
// ── the camera ─────────────────────────────────────────────────────────────
// The plane's: (cx, cy) the centre, span the height of the window -- so pan,
// zoom, box zoom, tiled export and flights all work as for the Mandelbrot.
// The noise gains octaves as you zoom (always finer than a pixel), and
// fainter stars come out, so there is detail all the way down.
#include "core/Image.hpp"
#include "core/Palette.hpp"

#include <atomic>
#include <cstdint>
#include <string_view>
#include <vector>

namespace benoit::core {

struct View;

enum class SpaceKind { Nebula, Galaxy, Starfield };
std::string_view space_kind_name(SpaceKind k);
bool space_kind_from_name(std::string_view s, SpaceKind& out);

// s019 -- planets in front of the sky (any kind). None is kept only so a
// bundle saved with "no planet" still reads.
enum class PlanetKind { None, Rocky, Ocean, Ice, Gas };
std::string_view planet_kind_name(PlanetKind k);
bool planet_kind_from_name(std::string_view s, PlanetKind& out);
inline constexpr double kMinPlanet = 1e-9, kMaxPlanet = 2.0;   // its radius, plane units
inline constexpr std::size_t kMaxPlanets = 8;
// s020 (Scott: "move the planet and add many planets"): each its own.
struct Planet {
    PlanetKind kind = PlanetKind::Rocky;
    double x = 0.85, y = -0.5, r = 0.4;   // where (plane units) and how big
    double atmos = 0.5;    // 0 airless .. 1 a thick, glowing atmosphere
    double rings = 0;      // 0 none .. 1 broad
    double ring_see = 0.4; // s020: 0 solid rings .. 1 faint, see-through
    // s020: where the moon is, from the planet's centre in its radii; both 0
    // = its own spot from the seed (as before it could be dragged).
    double moon_dx = 0, moon_dy = 0;
    double detail = 0.5;   // s020: 0 smooth, broad .. 1 many small, rough features
    bool   moon  = false;
    std::uint32_t seed = 1;   // its own surface
    bool operator==(const Planet&) const = default;
};

enum class SpaceColours { Natural, Hubble, Palette, Ember, Ice, Rose, Emerald, Mono, Custom };
// In the order the panel lists them.
const std::vector<SpaceColours>& space_colour_schemes();
// What the panel calls a scheme ("Natural (Orion)").
std::string_view space_colours_label(SpaceColours c);
std::string_view space_colours_name(SpaceColours c);
bool space_colours_from_name(std::string_view s, SpaceColours& out);

struct Space {
    SpaceKind    kind    = SpaceKind::Nebula;
    std::uint32_t seed   = 1;
    double gas   = 0.6;   // 0 .. 1
    double dust  = 0.5;   // 0 .. 1
    double stars = 0.5;   // 0 .. 1
    double swirl = 0.5;   // 0 .. 1
    double glow  = 0.5;   // 0 .. 1
    double core  = 0.5;   // 0 .. 1
    SpaceColours colours = SpaceColours::Natural;
    bool   spikes = true;  // diffraction spikes on the bright stars (a telescope's)
    // s018 -- a spiral galaxy (kind Galaxy). swirl makes its arms ragged,
    // gas is how bright its disc is, core the bulge; dust and stars as ever.
    int    arms  = 2;      // 2 .. 6
    double twist = 0.5;    // 0 open arms .. 1 tightly wound
    double tilt  = 0.35;   // 0 face on .. 1 nearly edge on (78 degrees)
    double turn  = 30;     // degrees: how the galaxy (or the Milky Way's band) lies
    // s019/s020 -- the planets, drawn smallest first (the big ones are near),
    // and the one sun that lights them all.
    std::vector<Planet> planets;
    double sun   = 135;    // degrees: where its light comes from, on the screen (0 right, 90 up)
    // Custom colours: hydrogen-alpha, oxygen [O III], sulphur [S II]. Picking
    // one turns the Custom scheme on. They start as Natural's.
    Rgb    custom_ha{255, 41, 77}, custom_o3{26, 230, 204}, custom_s2{217, 13, 20};
    bool operator==(const Space&) const = default;
};

struct SpaceRenderOptions {
    int threads = 0;
    int step = 1;                               // >1: a coarse preview
    const std::atomic<bool>* cancel = nullptr;
    int supersample = 1;                        // export: samples per output pixel (stars stay a pixel wide)
    std::atomic<int>* rows_done = nullptr;      // s019: +1 per sample row finished (progress)
};

// Render the W x H frame of `v` (family Space), but only its rectangle
// (x0, y0, tw, th), into `out` (tw x th) -- so a tiled export has no seams.
// False if cancelled.
bool render_space(const View& v, int W, int H, int x0, int y0, int tw, int th, Image& out,
                  const SpaceRenderOptions& opt = {});

// The linear light at plane point (x, y), where a pixel is `px` plane units
// across -- one sample, for the tests and the flight's interest score.
// Components are linear radiance before the exposure (0 .. ~any).
struct Light { double r = 0, g = 0, b = 0; };
Light space_light(const View& v, double x, double y, double px);
// The same, through the exposure and the colours: what the pixel shows.
Rgb space_sample(const View& v, double x, double y, double px);

// Where the young stars that light the nebula sit (plane coordinates), and
// how bright each is (relative). The first is the brightest.
// s020: the planet drawn at (x, y) -- the nearest (largest) that covers
// it, rings included -- or -1.
int planet_at(const Space& s, double x, double y);
// s020: where planet P's moon is (plane units), and its radius.
void moon_spot(const Planet& P, double& mx, double& my, double& mr);
// The planet whose moon is at (x, y), or -1.
int moon_at(const Space& s, double x, double y);

struct CoreStar { double x = 0, y = 0, flux = 1; };
inline constexpr int kCoreStars = 4;
void core_stars(const Space& s, CoreStar out[kCoreStars]);

}  // namespace benoit::core
