#include "core/Space.hpp"
#include "core/View.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <thread>
#include <vector>

namespace benoit::core {

std::string_view space_kind_name(SpaceKind k) {
    switch (k) {
    case SpaceKind::Nebula:    return "Nebula";
    case SpaceKind::Galaxy:    return "Galaxy";
    case SpaceKind::Starfield: return "Starfield";
    }
    return "Nebula";
}
bool space_kind_from_name(std::string_view s, SpaceKind& out) {
    for (SpaceKind k : {SpaceKind::Nebula, SpaceKind::Galaxy, SpaceKind::Starfield})
        if (s == space_kind_name(k)) { out = k; return true; }
    return false;
}
std::string_view planet_kind_name(PlanetKind k) {
    switch (k) {
    case PlanetKind::None:  return "None";
    case PlanetKind::Rocky: return "Rocky";
    case PlanetKind::Ocean: return "Ocean";
    case PlanetKind::Ice:   return "Ice";
    case PlanetKind::Gas:   return "Gas giant";
    }
    return "None";
}
bool planet_kind_from_name(std::string_view s, PlanetKind& out) {
    for (PlanetKind k : {PlanetKind::None, PlanetKind::Rocky, PlanetKind::Ocean, PlanetKind::Ice, PlanetKind::Gas})
        if (s == planet_kind_name(k)) { out = k; return true; }
    return false;
}

std::string_view space_colours_name(SpaceColours c) {
    switch (c) {
    case SpaceColours::Natural: return "Natural";
    case SpaceColours::Hubble:  return "Hubble";
    case SpaceColours::Palette: return "Palette";
    case SpaceColours::Ember:   return "Ember";
    case SpaceColours::Ice:     return "Ice";
    case SpaceColours::Rose:    return "Rose";
    case SpaceColours::Emerald: return "Emerald";
    case SpaceColours::Mono:    return "Mono";
    case SpaceColours::Custom:  return "Custom";
    }
    return "Natural";
}
bool space_colours_from_name(std::string_view s, SpaceColours& out) {
    for (SpaceColours c : space_colour_schemes())
        if (s == space_colours_name(c)) { out = c; return true; }
    return false;
}
const std::vector<SpaceColours>& space_colour_schemes() {
    static const std::vector<SpaceColours> all = {
        SpaceColours::Natural, SpaceColours::Hubble, SpaceColours::Ember, SpaceColours::Ice, SpaceColours::Rose,
        SpaceColours::Emerald, SpaceColours::Mono, SpaceColours::Palette, SpaceColours::Custom};
    return all;
}
std::string_view space_colours_label(SpaceColours c) {
    switch (c) {
    case SpaceColours::Natural: return "Natural (Orion)";
    case SpaceColours::Hubble:  return "Hubble (Pillars)";
    case SpaceColours::Palette: return "The palette";
    default:                    return space_colours_name(c);
    }
}

namespace {

constexpr double kPi = std::numbers::pi;

double smoothstep(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

// ── hashing and noise ──────────────────────────────────────────────────────
std::uint32_t hash3(std::int64_t x, std::int64_t y, std::uint32_t s) {
    std::uint64_t h = static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ull ^
                      (static_cast<std::uint64_t>(y) + 0x632BE59BD9B4E019ull) * 0xC2B2AE3D27D4EB4Full ^
                      (static_cast<std::uint64_t>(s) * 0x165667B19E3779F9ull);
    h ^= h >> 31; h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 29; h *= 0x94D049BB133111EBull;
    h ^= h >> 32;
    return static_cast<std::uint32_t>(h);
}
double unit(std::uint32_t h) { return (h >> 8) * (1.0 / 16777216.0); }   // [0, 1)

// Gradient noise, about -1 .. 1, quintic fade. The gradients come from a
// table of 256 directions (no sin / cos per corner: the hot path).
struct Grads {
    double x[256], y[256];
    Grads() {
        for (int i = 0; i < 256; ++i) {
            const double a = (i + 0.5) * 2 * kPi / 256.0;
            x[i] = std::cos(a);
            y[i] = std::sin(a);
        }
    }
};
const Grads kGrad;

inline std::uint32_t hash2(std::int64_t x, std::int64_t y, std::uint32_t s) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 0x8DA6B343u ^ static_cast<std::uint32_t>(y) * 0xD8163841u ^
                      s * 0xCB1AB31Fu;
    h ^= h >> 15; h *= 0x2C1B3C6Du;
    h ^= h >> 12; h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

double noise(double x, double y, std::uint32_t seed) {
    const double fx = std::floor(x), fy = std::floor(y);
    const auto ix = static_cast<std::int64_t>(fx), iy = static_cast<std::int64_t>(fy);
    const double dx = x - fx, dy = y - fy;
    const auto grad = [&](std::int64_t i, std::int64_t j, double u, double v) {
        const std::uint32_t k = hash2(i, j, seed) >> 24;
        return kGrad.x[k] * u + kGrad.y[k] * v;
    };
    const double ux = dx * dx * dx * (dx * (dx * 6 - 15) + 10);
    const double uy = dy * dy * dy * (dy * (dy * 6 - 15) + 10);
    const double n00 = grad(ix, iy, dx, dy), n10 = grad(ix + 1, iy, dx - 1, dy);
    const double n01 = grad(ix, iy + 1, dx, dy - 1), n11 = grad(ix + 1, iy + 1, dx - 1, dy - 1);
    const double a = n00 + (n10 - n00) * ux, b = n01 + (n11 - n01) * ux;
    return 1.41 * (a + (b - a) * uy);
}

// Each octave is turned a little (so the lattice never shows) and doubled.
constexpr double kRotC = 0.8, kRotS = 0.6;   // 36.87 degrees

// fBm with a fractional number of octaves (the last fades in as you zoom,
// so no detail ever pops). About -1 .. 1.
double fbm(double x, double y, double octaves, std::uint32_t seed, double gain = 0.5) {
    double sum = 0, amp = 1, norm = 0;
    const int whole = static_cast<int>(std::ceil(octaves));
    for (int k = 0; k < whole; ++k) {
        const double w = std::min(1.0, octaves - k);
        sum += w * amp * noise(x, y, seed + 977u * static_cast<std::uint32_t>(k));
        norm += amp;
        amp *= gain;
        const double nx = 2.0 * (kRotC * x - kRotS * y), ny = 2.0 * (kRotS * x + kRotC * y);
        x = nx + 17.31; y = ny - 9.17;
    }
    return norm > 0 ? sum / norm * 1.6 : 0;
}

// Musgrave's ridged multifractal: sharp crests (filaments) where the noise
// crosses zero, each octave weighted by the one before so the crests carry
// the fine detail and the hollows stay smooth. 0 .. ~1.
double ridged(double x, double y, double octaves, std::uint32_t seed) {
    double sum = 0, amp = 0.5, weight = 1, norm = 0;
    const int whole = static_cast<int>(std::ceil(octaves));
    for (int k = 0; k < whole; ++k) {
        const double w = std::min(1.0, octaves - k);
        double s = 1.0 - std::fabs(noise(x, y, seed + 613u * static_cast<std::uint32_t>(k)));
        s *= s;
        s *= weight;
        weight = std::clamp(s * 2.0, 0.0, 1.0);
        sum += w * amp * s;
        norm += amp;
        amp *= 0.62;
        const double nx = 2.0 * (kRotC * x - kRotS * y), ny = 2.0 * (kRotS * x + kRotC * y);
        x = nx - 5.71; y = ny + 13.3;
    }
    return norm > 0 ? sum / norm : 0;
}

struct C3 {
    double r = 0, g = 0, b = 0;
    C3 operator+(C3 o) const { return {r + o.r, g + o.g, b + o.b}; }
    C3 operator*(double k) const { return {r * k, g * k, b * k}; }
    C3 operator*(C3 o) const { return {r * o.r, g * o.g, b * o.b}; }
    C3& operator+=(C3 o) { r += o.r; g += o.g; b += o.b; return *this; }
};

// A star's colour from a 0..1 temperature draw: mostly white-yellow, some
// orange giants, a few hot blue ones.
C3 star_colour(double t) {
    if (t < 0.12) return {0.62, 0.74, 1.0};    // O/B: blue
    if (t < 0.35) return {0.82, 0.88, 1.0};    // A: blue-white
    if (t < 0.70) return {1.0, 0.96, 0.90};    // F/G: white, the sun
    if (t < 0.90) return {1.0, 0.82, 0.60};    // K: yellow-orange
    return {1.0, 0.62, 0.40};                  // M: orange-red
}

// The scene's fixed layout, from the seed.
struct Layout {
    double ox[8], oy[8];                 // noise offsets per field
    double bx[5], by[5], bs[5], ba[5];   // the cloud's lumps
    CoreStar cs[kCoreStars];
};
Layout layout_of(const Space& s) {
    Layout L{};
    std::uint32_t k = 0;
    const auto r = [&] { return unit(hash3(s.seed, ++k, 0xA11CEu)); };
    for (int i = 0; i < 8; ++i) { L.ox[i] = r() * 1000 - 500; L.oy[i] = r() * 1000 - 500; }
    // The main lump near the middle, smaller ones around it.
    for (int i = 0; i < 5; ++i) {
        const double a = r() * 2 * kPi, d = i == 0 ? 0.15 * r() : 0.35 + 0.75 * r();
        L.bx[i] = d * std::cos(a);
        L.by[i] = d * std::sin(a) * 0.8;
        L.bs[i] = i == 0 ? 1.0 + 0.2 * r() : 0.45 + 0.45 * r();
        L.ba[i] = i == 0 ? 1.0 : 0.45 + 0.45 * r();
    }
    // The young stars: a tight group (a trapezium) in the main lump.
    const double gx = L.bx[0] + 0.25 * (r() - 0.5), gy = L.by[0] + 0.25 * (r() - 0.5);
    for (int i = 0; i < kCoreStars; ++i) {
        const double a = r() * 2 * kPi, d = i == 0 ? 0.0 : 0.012 + 0.03 * r();
        L.cs[i] = {gx + d * std::cos(a), gy + d * std::sin(a), i == 0 ? 1.0 : 0.25 + 0.4 * r()};
    }
    return L;
}

std::vector<std::size_t> planet_order(const Space& s);

struct Ctx {
    const View* v;
    const Space* s;
    Layout L;
    double px;        // plane units per sample
    double spx;       // plane units per output pixel (a star's blur)
    double opx = 0;   // s020: the true pixel, unstepped (halo and spike lengths), 0 = spx
    double oct;       // octaves for the gas (finer than a pixel)
    double exposure;
    C3 ha, o3, s2;    // the three emission colours
    double deep = 0, deep_k = 0;   // zoomed in: how strongly, and from which octave, detail is renewed
    double top = 1;
    std::vector<std::size_t> porder;   // s020: the planets, far to near
    // s018: the galaxy's frame (turn, tilt) and the starfield's band.
    double ca = 1, sa = 0, cosi = 1, pitch_k = 1;
    double bnx = 0, bny = 1, bw = 0.5;   // Palette: where the palette is brightest (dark gas .. bright gas climbs 0 .. top)
};

Ctx context(const View& v, double px, double spx = 0) {
    Ctx c;
    c.spx = spx > 0 ? spx : px;
    c.v = &v;
    c.s = &v.space;
    c.L = layout_of(v.space);
    c.px = std::max(px, 1e-15);
    // Base wavelength ~1 plane unit; stop when it reaches ~2 pixels.
    c.oct = std::clamp(std::log2(0.5 / (2.0 * c.px)) + 1.0, 1.0, 22.0);
    {
        c.deep_k = std::max(0.0, std::log2(3.0 / std::max(v.span, 1e-12)) - 1.0);
        c.deep = smoothstep(0.0, 2.0, c.deep_k);
    }
    {
        const double t = v.space.turn * kPi / 180.0;
        c.ca = std::cos(t); c.sa = std::sin(t);
        c.cosi = std::cos(std::clamp(v.space.tilt, 0.0, 1.0) * 78.0 * kPi / 180.0);
        const double pitch = (38.0 - 28.0 * std::clamp(v.space.twist, 0.0, 1.0)) * kPi / 180.0;
        c.pitch_k = 1.0 / std::tan(pitch);
        c.bnx = -c.sa; c.bny = c.ca;
        c.bw = 0.3 + 0.45 * v.space.gas;
    }
    c.porder = planet_order(v.space);
    c.exposure = 0.8 * std::pow(4.0, 2.0 * v.space.glow - 1.0);
    {
        double best = -1;
        for (const Stop& st : v.palette.stops) {
            const double y = 0.3 * st.c.r + 0.59 * st.c.g + 0.11 * st.c.b;
            if (y > best) { best = y; c.top = st.t; }
        }
        if (c.top <= 0.05) c.top = 0.98;   // brightest first: use the whole loop
    }
    const auto mul = [](Rgb k) { return C3{k.r / 255.0, k.g / 255.0, k.b / 255.0}; };
    switch (v.space.colours) {
    case SpaceColours::Hubble:
        c.ha = {1.00, 0.62, 0.12};   // hydrogen -> gold
        c.o3 = {0.05, 0.45, 1.30};   // oxygen -> blue
        c.s2 = {1.00, 0.15, 0.05};   // sulphur -> red
        break;
    case SpaceColours::Ember:        // fire: orange gas, a yellow-white heart
        c.ha = {1.00, 0.32, 0.04};
        c.o3 = {1.00, 0.80, 0.35};
        c.s2 = {0.70, 0.04, 0.02};
        break;
    case SpaceColours::Ice:          // cold: blue gas, a cyan-white heart
        c.ha = {0.22, 0.45, 1.00};
        c.o3 = {0.55, 0.95, 1.00};
        c.s2 = {0.25, 0.15, 0.80};
        break;
    case SpaceColours::Rose:         // magenta gas, a violet heart
        c.ha = {1.00, 0.16, 0.62};
        c.o3 = {0.60, 0.45, 1.10};
        c.s2 = {0.75, 0.05, 0.35};
        break;
    case SpaceColours::Emerald:      // green gas, an aqua heart
        c.ha = {0.12, 0.85, 0.35};
        c.o3 = {0.35, 0.85, 1.00};
        c.s2 = {0.05, 0.45, 0.25};
        break;
    case SpaceColours::Mono:         // all the gases grey; the sky is made grey in light_at
        c.ha = {0.75, 0.75, 0.75};
        c.o3 = {1.00, 1.00, 1.00};
        c.s2 = {0.55, 0.55, 0.55};
        break;
    case SpaceColours::Custom:
        c.ha = mul(v.space.custom_ha);
        c.o3 = mul(v.space.custom_o3);
        c.s2 = mul(v.space.custom_s2);
        break;
    default:
        c.ha = {1.00, 0.16, 0.30};   // hydrogen-alpha: rose red
        c.o3 = {0.10, 0.90, 0.80};   // [O III]: teal
        c.s2 = {0.85, 0.05, 0.08};   // [S II]: deep red
        break;
    }
    return c;
}

// ── the nebula's gas and dust at a point ───────────────────────────────────
struct Gas { C3 emit; C3 tau; double ion = 0; };

Gas gas_at(const Ctx& c, double x, double y) {
    const Space& s = *c.s;
    const Layout& L = c.L;
    const std::uint32_t sd = s.seed * 7919u;
    const double woct = std::min(c.oct, 5.0);
    // Two levels of domain warp: the gas stirred, then stirred again.
    const double W = 0.05 + 0.4 * s.swirl;
    const double qx = fbm(x * 0.9 + L.ox[0], y * 0.9 + L.oy[0], woct, sd + 1);
    const double qy = fbm(x * 0.9 + L.ox[1], y * 0.9 + L.oy[1], woct, sd + 2);
    const double rx = x + W * qx, ry = y + W * qy;
    const double q2x = fbm(rx * 2.1 + L.ox[2], ry * 2.1 + L.oy[2], woct, sd + 3);
    const double q2y = fbm(rx * 2.1 + L.ox[3], ry * 2.1 + L.oy[3], woct, sd + 4);
    const double wx = x + W * (qx + 0.45 * q2x), wy = y + W * (qy + 0.45 * q2y);

    // The cloud's shape: lumps, spread by `gas`, broken up by large noise.
    const double spread = 0.55 + 0.9 * s.gas;
    double env = 0;
    for (int i = 0; i < 5; ++i) {
        const double dx = wx - L.bx[i], dy = wy - L.by[i];
        const double r2 = (dx * dx + dy * dy) / (L.bs[i] * L.bs[i] * spread * spread);
        env += L.ba[i] * std::exp(-r2);
    }
    env *= 0.75 + 0.5 * fbm(wx * 0.6 + L.ox[4], wy * 0.6 + L.oy[4], 3, sd + 5);
    env = std::max(env, 0.0);

    // The gas: soft billows plus ridged filaments.
    const double g = 0.5 + 0.5 * fbm(wx * 1.6 + L.ox[5], wy * 1.6 + L.oy[5], c.oct, sd + 6, 0.64);
    const double rid = ridged(wx * 2.3 + L.ox[6], wy * 2.3 + L.oy[6], c.oct, sd + 7);
    double dens = env * (0.15 + 1.1 * g * g * g + 1.2 * std::pow(rid, 3.0));
    dens *= 0.35 + 0.65 * s.gas;
    // Zoomed in, fBm alone goes flat (its fine scales are faint by design),
    // so past the home view the scales near the window's own size are given
    // back their contrast: new billows and filaments at every depth.
    if (c.deep > 0) {
        const double f = std::exp2(c.deep_k);
        const double dx = fbm(wx * f + L.ox[6], wy * f + L.oy[6], std::min(c.oct - c.deep_k, 6.0), sd + 11, 0.6);
        const double dr = ridged(wx * f * 1.7 + L.ox[7], wy * f * 1.7 + L.oy[7], std::min(c.oct - c.deep_k, 6.0), sd + 12);
        dens *= std::exp(c.deep * (1.2 * dx + 1.6 * (dr - 0.35)));
    }

    // The young stars' light, through the warped gas (so the front is ragged).
    const double R = 0.18 + 0.55 * s.core;
    double ion = 0;
    for (int i = 0; i < kCoreStars; ++i) {
        const double dx = wx - L.cs[i].x, dy = wy - L.cs[i].y;
        ion += L.cs[i].flux / (1.0 + (dx * dx + dy * dy) / (R * R));
    }
    ion /= 1.6;
    // The stars blow a cavity: little gas right at the centre, a bright rim.
    const double cx = x - L.cs[0].x, cy = y - L.cs[0].y;
    const double cav = smoothstep(0.0, 0.08 + 0.12 * s.core, std::sqrt(cx * cx + cy * cy) + 0.05 * qx);
    dens *= 0.35 + 0.65 * cav;

    Gas out;
    out.ion = ion;
    const double ha = dens * (0.2 + 0.55 * ion);
    const double o3 = dens * 0.9 * ion * ion;
    const double s2 = dens * 0.5 * rid * (1.0 - std::min(ion, 1.0));
    out.emit = c.ha * ha + c.o3 * o3 + c.s2 * s2;
    // A blue reflection haze very near the stars (starlight scattered by dust).
    out.emit += C3{0.35, 0.5, 1.0} * (0.25 * env * ion * ion);

    // Dust: dark lanes (ridged) and knots (fBm), in a broader envelope,
    // stirred by the first warp only (dust is colder, slower).
    const double denv = std::clamp(0.35 + env * 0.9, 0.0, 1.4);
    const double dk = fbm(rx * 1.3 + L.ox[7], ry * 1.3 + L.oy[7], c.oct, sd + 8, 0.62);
    const double lanes = ridged(rx * 1.1 + L.ox[2] * 0.5, ry * 1.1 + L.oy[3] * 0.5, c.oct, sd + 9);
    double d = smoothstep(0.05, 0.6, dk) + 0.9 * std::pow(lanes, 3.0);
    d *= denv * 3.2 * s.dust;
    if (c.deep > 0) {   // the dust, too, keeps its knots at every depth
        const double f = std::exp2(c.deep_k) * 1.3;
        d *= std::exp(c.deep * 1.4 * fbm(rx * f + L.ox[4], ry * f + L.oy[4], std::min(c.oct - c.deep_k, 6.0), sd + 13, 0.6));
    }
    // Light dust edges lit by the stars: brown-orange, as in Orion's bar.
    const double edge = smoothstep(0.1, 0.6, d) * (1.0 - smoothstep(0.8, 2.0, d));
    out.emit += C3{0.75, 0.38, 0.16} * (0.22 * edge * (0.2 + ion) * s.dust);
    out.tau = C3{1.0, 1.25, 1.6} * d;   // dust reddens: blue dims first
    return out;
}

// ── stars ──────────────────────────────────────────────────────────────────
// Layers of a jittered grid, each cell 1/2 the last and its stars fainter
// (N(>F) ~ F^-1.5: four times the stars, 2.5 times fainter). A layer shows
// once its cells are a few pixels wide and fades in, so zooming reveals
// fainter and fainter stars. Each is drawn at the pixel's scale (a star is
// a point: its picture is the telescope's blur, about a pixel), the bright
// ones with a halo and spikes.
// s018: how thickly the stars lie here, relative to the open sky: towards
// the Milky Way's band, and (zoomed in) across a galaxy's disc, where its
// own stars come out. Cheap: it is asked once per star cell.
double star_density(const Ctx& c, double x, double y) {
    const Space& s = *c.s;
    switch (s.kind) {
    case SpaceKind::Starfield: {
        const double d = x * c.bnx + y * c.bny;
        return 0.45 + 3.5 * std::exp(-(d * d) / (c.bw * c.bw));
    }
    case SpaceKind::Galaxy: {
        if (c.deep <= 0) return 1.0;
        const double u = c.ca * x + c.sa * y, v = (-c.sa * x + c.ca * y) / c.cosi;
        return 1.0 + 6.0 * c.deep * std::exp(-std::hypot(u, v) / 0.3);
    }
    default: return 1.0;
    }
}

C3 stars_at(const Ctx& c, double x, double y, const C3& tau, bool spikes) {
    const Space& s = *c.s;
    C3 out;
    const double px = c.spx;
    const double sig = 0.75 * px;
    const double prob = 0.05 + 0.55 * s.stars;
    for (int k = 0; k < 18; ++k) {
        const double cell = 0.5 * std::pow(0.5, k);
        const double cpx = cell / px;   // cell in pixels
        if (cpx < 5.0) break;
        const double fade = smoothstep(5.0, 10.0, cpx);
        const double fk = 5.0 * std::pow(0.62, k);
        const auto ix = static_cast<std::int64_t>(std::floor(x / cell));
        const auto iy = static_cast<std::int64_t>(std::floor(y / cell));
        for (std::int64_t j = iy - 1; j <= iy + 1; ++j)
            for (std::int64_t i = ix - 1; i <= ix + 1; ++i) {
                const std::uint32_t h = hash3(i, j, s.seed * 31u + static_cast<std::uint32_t>(k) * 7777u);
                if (unit(h) > std::min(0.95, prob * star_density(c, (i + 0.5) * cell, (j + 0.5) * cell))) continue;
                const std::uint32_t h2 = hash3(i, j, h);
                const double sx = (i + 0.1 + 0.8 * unit(h2)) * cell;
                const double sy = (j + 0.1 + 0.8 * unit(hash3(j, i, h2))) * cell;
                const double dx = x - sx, dy = y - sy;
                const double d2 = dx * dx + dy * dy;
                if (d2 > cell * cell) continue;
                const double u = unit(hash3(i, j, h2 ^ 0x5bd1e995u));
                // A spread of brightness within the layer: mostly faint.
                const double flux = fk * std::pow(u, 3.0) * fade;
                const C3 col = star_colour(unit(hash3(j, i, h ^ 0x27d4eb2du)));
                double v = flux * std::exp(-d2 / (2 * sig * sig));
                // A soft halo on the brighter ones (inside the cell).
                if (flux > 1.0) {
                    const double hr = std::min(2.0 + 2.5 * std::sqrt(flux), 0.45 * cpx) * px;
                    v += 0.012 * flux / (1.0 + d2 / (hr * hr)) * (1.0 - smoothstep(0.6 * cell * cell, cell * cell, d2));
                    if (spikes && flux > 2.0) {
                        const double len = std::min(6.0 * std::sqrt(flux), 0.8 * cpx) * px;
                        const double ax = std::fabs(dx), ay = std::fabs(dy);
                        const double sp = std::exp(-ay / (0.5 * px)) / (1.0 + ax / (0.15 * len)) * smoothstep(len, 0.0, ax) +
                                          std::exp(-ax / (0.5 * px)) / (1.0 + ay / (0.15 * len)) * smoothstep(len, 0.0, ay);
                        v += 0.06 * flux * sp;
                    }
                }
                // About a third of the stars are in front of the cloud.
                const bool front = (h2 & 3u) == 0u;
                C3 add = col * v;
                if (!front) add = add * C3{std::exp(-tau.r), std::exp(-tau.g), std::exp(-tau.b)};
                out += add;
            }
    }
    return out;
}

// The young stars themselves: very bright, big halos, long spikes.
C3 core_light(const Ctx& c, double x, double y, const C3& tau, bool spikes) {
    C3 out;
    const double px = c.spx;
    const double sig = 0.9 * px;
    // s020: halos and spikes keep their size in a coarse preview (they were
    // four times longer while flying or dragging a planet: a white glare).
    const double lp = c.opx > 0 ? std::min(c.opx, px) : px;
    const double big = 40.0 + 120.0 * c.s->core;
    for (int i = 0; i < kCoreStars; ++i) {
        const CoreStar& cs = c.L.cs[i];
        const double dx = x - cs.x, dy = y - cs.y;
        const double d2 = dx * dx + dy * dy;
        const double flux = big * cs.flux;
        double v = flux * (lp * lp) / (px * px) * std::exp(-d2 / (2 * sig * sig));   // the same light, spread wider
        const double hr = (3.0 + 2.0 * std::sqrt(flux)) * lp;
        const double q = 1.0 + d2 / (hr * hr);
        v += 0.02 * flux / (q * q);
        if (spikes) {
            const double len = (10.0 + 9.0 * std::sqrt(flux)) * lp;
            const double ax = std::fabs(dx), ay = std::fabs(dy);
            const double sp = std::exp(-ay / (0.6 * px)) / (1.0 + ax / (0.12 * len)) * smoothstep(len, 0.0, ax) +
                              std::exp(-ax / (0.6 * px)) / (1.0 + ay / (0.12 * len)) * smoothstep(len, 0.0, ay);
            v += 0.05 * flux * sp;
        }
        const C3 col{0.80, 0.88, 1.0};
        out += col * v * C3{std::exp(-0.3 * tau.r), std::exp(-0.3 * tau.g), std::exp(-0.3 * tau.b)};
    }
    return out;
}


// ── s018: a spiral galaxy ──────────────────────────────────────────────────
Gas galaxy_at(const Ctx& c, double x, double y) {
    const Space& s = *c.s;
    const Layout& L = c.L;
    const std::uint32_t sd = s.seed * 7919u + 101u;
    // Into the galaxy's own plane: turned, then stretched back from the tilt.
    const double u0 = c.ca * x + c.sa * y, v0 = -c.sa * x + c.ca * y;
    double u = u0, v = v0 / c.cosi;
    // Ragged arms: the plane stirred a little.
    const double woct = std::min(c.oct, 5.0);
    const double W = 0.02 + 0.12 * s.swirl;
    const double qx = fbm(u * 2.2 + L.ox[0], v * 2.2 + L.oy[0], woct, sd + 1);
    const double qy = fbm(u * 2.2 + L.ox[1], v * 2.2 + L.oy[1], woct, sd + 2);
    u += W * qx; v += W * qy;
    const double r = std::hypot(u, v) + 1e-9, th = std::atan2(v, u);
    // The density wave: m logarithmic arms, theta = ln r / tan(pitch).
    const int m = std::clamp(s.arms, 2, 6);
    const double phi = th + std::log(r) * c.pitch_k + L.ox[2];
    const double wave = 0.5 + 0.5 * std::cos(m * phi);
    const double arm = std::pow(wave, 1.6 + 1.4 * s.twist);
    const double rd = 0.4;                                 // the disc's scale length
    const double disc = std::exp(-r / rd) * (1.0 - smoothstep(1.2, 1.9, r));
    const double inner = smoothstep(0.04, 0.22, r);        // arms start outside the bar
    const double cl = 0.5 + 0.5 * fbm(u * 6 + L.ox[3], v * 6 + L.oy[3], c.oct, sd + 3, 0.62);
    const double clump = 0.3 + 1.6 * cl * cl;
    const double bright = 0.45 + 0.9 * s.gas;
    // Old stars: the disc's smooth glow and the bulge (a flattened spheroid).
    const double rs = std::hypot(u0, v0 / (0.55 + 0.45 * c.cosi));
    const double rb = 0.035 + 0.09 * s.core;
    const double bulge = (0.6 + 2.2 * s.core) * (std::exp(-(rs * rs) / (rb * rb)) + 0.35 * std::exp(-rs / (1.6 * rb)));
    const C3 old{1.0, 0.82, 0.58}, young{0.62, 0.76, 1.0};
    Gas out;
    out.emit = old * (bright * disc * 0.55 + bulge);
    const double arms = bright * disc * inner * arm * clump * 2.2;
    out.emit += (young * 0.6 + c.o3 * 0.15) * arms;
    // Knots of new stars lighting their hydrogen, strung along the arms.
    const double kn = smoothstep(0.5, 0.85, noise(u * 34 + L.ox[4], v * 34 + L.oy[4], sd + 4));
    out.emit += c.ha * (6.0 * bright * kn * arm * arm * arm * inner * std::exp(-r / 0.55));
    // A faint halo.
    out.emit += old * (0.04 * std::exp(-rs / 0.6));
    double tau = 0;
    // Dust on each arm's inner edge (the wave compresses gas there first).
    const double lane = std::pow(0.5 + 0.5 * std::cos(m * phi - 0.6), 5.0);
    const double dk = 0.5 + 0.5 * fbm(u * 7 + L.ox[5], v * 7 + L.oy[5], c.oct, sd + 5, 0.6);
    tau += 7.0 * s.dust * lane * dk * dk * inner * std::exp(-r / 0.6);
    // Tilted towards edge on, the dust in the plane shows as one dark lane.
    const double h = 0.012 + 0.03 * c.cosi;
    tau += 4.0 * s.dust * smoothstep(0.35, 0.9, s.tilt) * std::exp(-(v0 * v0) / (h * h)) *
           std::exp(-(u0 * u0) / 0.5) * (0.4 + 0.9 * dk);
    if (c.deep > 0) {   // zoomed in: clumps and knots keep coming
        const double f = std::exp2(c.deep_k) * 3;
        out.emit = out.emit * std::exp(c.deep * 0.9 * fbm(u * f + L.ox[6], v * f + L.oy[6], std::min(c.oct - c.deep_k, 6.0), sd + 6, 0.6));
    }
    out.tau = C3{1.0, 1.25, 1.6} * tau;
    return out;
}

// ── s018: the Milky Way, seen from inside ──────────────────────────────────
Gas band_at(const Ctx& c, double x, double y) {
    const Space& s = *c.s;
    const Layout& L = c.L;
    const std::uint32_t sd = s.seed * 7919u + 202u;
    const double along = x * c.bny - y * c.bnx;
    double d = x * c.bnx + y * c.bny;
    d += 0.12 * fbm(along * 0.6 + L.ox[0], L.oy[0], 3, sd + 1);   // the band wanders
    const double w = c.bw;
    const double core = std::exp(-(d * d) / (w * w));
    const double W = 0.05 + 0.3 * s.swirl;
    const double qx = fbm(x * 1.2 + L.ox[1], y * 1.2 + L.oy[1], std::min(c.oct, 5.0), sd + 2);
    const double qy = fbm(x * 1.2 + L.ox[2], y * 1.2 + L.oy[2], std::min(c.oct, 5.0), sd + 3);
    const double wx = x + W * qx, wy = y + W * qy;
    const double clouds = 0.5 + 0.5 * fbm(wx * 2.0 + L.ox[3], wy * 2.0 + L.oy[3], c.oct, sd + 4, 0.62);
    const double grain = 0.5 + 0.5 * fbm(x * 40 + L.ox[4], y * 40 + L.oy[4], std::min(c.oct, 4.0), sd + 5, 0.7);
    Gas out;
    const double glow = (0.25 + 0.75 * s.gas) * core * (0.35 + 1.3 * clouds * clouds) * (0.75 + 0.5 * grain);
    const C3 starlight{1.0, 0.88, 0.74};
    out.emit = starlight * (0.32 * glow) + C3{0.55, 0.65, 1.0} * (0.02 * core);
    // A few glowing nebulas in the band.
    const double neb = smoothstep(0.72, 0.95, 0.5 + 0.5 * fbm(wx * 3 + L.ox[5], wy * 3 + L.oy[5], c.oct, sd + 6, 0.6));
    out.emit += c.ha * (0.35 * neb * core * s.gas);
    // The Great Rift: dust down the middle of the band, in lanes and knots.
    const double lanes = ridged(wx * 1.6 + L.ox[6], wy * 1.6 + L.oy[6], c.oct, sd + 7);
    const double dk = smoothstep(0.35, 0.75, 0.5 + 0.5 * fbm(wx * 1.1 + L.ox[7], wy * 1.1 + L.oy[7], c.oct, sd + 8, 0.6));
    const double dc = std::exp(-(d * d) / (0.45 * 0.45 * w * w));
    const double tau = 3.2 * s.dust * dc * (0.7 * dk + 0.8 * std::pow(lanes, 3.0));
    out.tau = C3{1.0, 1.25, 1.6} * tau;
    return out;
}

// s018: far galaxies -- faint smudges, each a tilted disc and a core.
C3 far_galaxies(const Ctx& c, double x, double y) {
    const Space& s = *c.s;
    C3 out;
    const double cell = 0.22;
    if (cell / c.spx < 20) return out;
    const auto ix = static_cast<std::int64_t>(std::floor(x / cell)), iy = static_cast<std::int64_t>(std::floor(y / cell));
    for (std::int64_t j = iy - 1; j <= iy + 1; ++j)
        for (std::int64_t i = ix - 1; i <= ix + 1; ++i) {
            const std::uint32_t h = hash3(i, j, s.seed * 53u + 0xF00Du);
            if (unit(h) > 0.07) continue;
            const std::uint32_t h2 = hash3(j, i, h);
            const double gx = (i + 0.15 + 0.7 * unit(h2)) * cell, gy = (j + 0.15 + 0.7 * unit(hash3(i, j, h2))) * cell;
            const double a = unit(hash3(i, j, h ^ 77u)) * kPi, e = 0.25 + 0.75 * unit(hash3(i, j, h ^ 99u));
            const double size = (0.003 + 0.008 * std::pow(unit(hash3(i, j, h ^ 55u)), 3.0)) * std::max(1.0, 2.0 * c.spx / 0.004);
            const double dx = x - gx, dy = y - gy;
            const double p = std::cos(a) * dx + std::sin(a) * dy, q = (-std::sin(a) * dx + std::cos(a) * dy) / e;
            const double r2 = (p * p + q * q) / (size * size);
            if (r2 > 25) continue;
            const double b = 0.06 + 0.2 * unit(hash3(i, j, h ^ 11u));
            out += C3{1.0, 0.86, 0.7} * (b * (std::exp(-r2) + 0.6 * std::exp(-r2 * 12.0)));
        }
    return out;
}


// ── s019: planets ──────────────────────────────────────────────────────────
// 3D gradient noise (the 12 edge directions of a cube), for surfaces on a sphere.
double noise3(double x, double y, double z, std::uint32_t seed) {
    static constexpr double G[16][3] = {{1, 1, 0}, {-1, 1, 0}, {1, -1, 0}, {-1, -1, 0}, {1, 0, 1}, {-1, 0, 1},
                                        {1, 0, -1}, {-1, 0, -1}, {0, 1, 1}, {0, -1, 1}, {0, 1, -1}, {0, -1, -1},
                                        {1, 1, 0}, {-1, 1, 0}, {0, -1, 1}, {0, -1, -1}};
    const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    const auto ix = static_cast<std::int64_t>(fx), iy = static_cast<std::int64_t>(fy), iz = static_cast<std::int64_t>(fz);
    const double dx = x - fx, dy = y - fy, dz = z - fz;
    const auto fade = [](double t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    const double ux = fade(dx), uy = fade(dy), uz = fade(dz);
    const auto g = [&](int i, int j, int k) {
        const std::uint32_t h = hash2(ix + i, iy + j, seed ^ (static_cast<std::uint32_t>(iz + k) * 0x9E3779B9u)) >> 28;
        return G[h][0] * (dx - i) + G[h][1] * (dy - j) + G[h][2] * (dz - k);
    };
    const auto lerp = [](double a, double b, double t) { return a + (b - a) * t; };
    const double x00 = lerp(g(0, 0, 0), g(1, 0, 0), ux), x10 = lerp(g(0, 1, 0), g(1, 1, 0), ux);
    const double x01 = lerp(g(0, 0, 1), g(1, 0, 1), ux), x11 = lerp(g(0, 1, 1), g(1, 1, 1), ux);
    return lerp(lerp(x00, x10, uy), lerp(x01, x11, uy), uz);
}
double fbm3(double x, double y, double z, double octaves, std::uint32_t seed, double gain = 0.5) {
    double sum = 0, amp = 1, norm = 0;
    const int whole = static_cast<int>(std::ceil(octaves));
    for (int k = 0; k < whole; ++k) {
        const double w = std::min(1.0, octaves - k);
        sum += w * amp * noise3(x, y, z, seed + 131u * static_cast<std::uint32_t>(k));
        norm += amp;
        amp *= gain;
        x = 2.03 * x + 3.1; y = 2.03 * y - 1.7; z = 2.03 * z + 5.3;
    }
    return norm > 0 ? sum / norm * 1.6 : 0;
}

struct Sun { double x, y, z; };
Sun sun_of(const Space& s) {
    const double a = s.sun * kPi / 180.0;
    const double k = 0.94;   // mostly from the side, a little from in front: a crescent and a lit face
    return {k * std::cos(a), k * std::sin(a), std::sqrt(1 - k * k)};
}

// The surface colour of the planet at unit normal n (the view's frame,
// z towards the eye), before light. `oct`: octaves for the surface.
C3 surface(PlanetKind kind, double nx, double ny, double nz, double oct, std::uint32_t sd, double& spec, double detail = 0.5) {
    spec = 0;
    // s020: Detail -- 0 smooth, broad features .. 1 many small, rough ones;
    // 0.5 is the look before there was a control.
    const double fq = std::pow(3.0, std::clamp(detail, 0.0, 1.0) - 0.5);
    const double dg = 0.24 * (std::clamp(detail, 0.0, 1.0) - 0.5);
    const auto F = [&](double x, double y, double z, double o, std::uint32_t k, double g) {
        return fbm3(x * fq, y * fq, z * fq, o, k, g + dg);
    };
    // The planet's own frame: tilted 20 degrees, so bands and caps lean.
    const double ct = 0.94, st = 0.342;
    const double px = ct * nx - st * ny, py = st * nx + ct * ny, pz = nz;
    switch (kind) {
    case PlanetKind::Gas: {
        const double turb = F(px * 3, py * 3, pz * 3, oct, sd + 1, 0.55);
        const double lat = py + 0.06 * turb + 0.02 * F(px * 12, py * 30, pz * 12, oct, sd + 2, 0.6);
        const double band = 0.5 + 0.5 * std::sin(lat * 15.0 + 2.0 * std::sin(lat * 4.0 + sd % 7));
        const double fine = 0.5 + 0.5 * std::sin(lat * 47.0 + 3 * turb);
        C3 cream{0.92, 0.84, 0.68}, tan{0.72, 0.5, 0.32}, rust{0.6, 0.32, 0.2};
        C3 c = cream * band + tan * (1 - band);
        c = c * (0.85 + 0.15 * fine);
        // A great storm: an oval, swirled.
        const double sx = px - 0.35, sy = (py + 0.28) * 2.2;
        const double so = std::exp(-(sx * sx + sy * sy) / 0.012);
        c = c * (1 - 0.8 * so) + rust * (0.8 * so);
        return c;
    }
    case PlanetKind::Ice: {
        const double h = F(px * 2, py * 2, pz * 2, oct, sd + 3, 0.55);
        double crack = 1.0 - std::fabs(F(px * 5 + 9, py * 5, pz * 5, oct, sd + 4, 0.6));
        crack = std::pow(std::max(crack, 0.0), 14.0);
        C3 c = C3{0.86, 0.9, 0.95} * (0.85 + 0.15 * h) + C3{0.55, 0.7, 0.85} * (0.2 * (1 - h));
        c = c * (1 - 0.55 * crack) + C3{0.6, 0.35, 0.25} * (0.35 * crack);
        spec = 0.15;
        return c;
    }
    case PlanetKind::Ocean:
    case PlanetKind::Rocky:
    default: {
        const double h = F(px * 1.6, py * 1.6, pz * 1.6, oct, sd + 5, 0.55);
        const double lat = std::fabs(py);
        if (kind == PlanetKind::Ocean) {
            const double sea = 0.05;
            if (h < sea) {
                spec = 0.6;
                const double depth = std::clamp((sea - h) * 3, 0.0, 1.0);
                C3 c = C3{0.05, 0.22, 0.42} * (1 - depth) + C3{0.01, 0.06, 0.2} * depth;
                if (lat > 0.82) c = C3{0.85, 0.9, 0.95};   // sea ice
                return c;
            }
            const double up = std::clamp((h - sea) * 2.5, 0.0, 1.0);
            const double dry = smoothstep(0.35, 0.75, 0.5 + 0.5 * F(px * 3, py * 3, pz * 3, oct, sd + 6, 0.6) + 0.5 * (0.35 - lat));
            C3 green{0.07, 0.2, 0.05}, desert{0.55, 0.42, 0.24}, rock{0.3, 0.26, 0.22};
            C3 c = green * (1 - dry) + desert * dry;
            c = c * (1 - 0.7 * up) + rock * (0.7 * up);
            const double cap = smoothstep(0.76, 0.82, lat + 0.1 * h) + smoothstep(0.8, 0.95, up);
            return c * (1 - std::min(cap, 1.0)) + C3{0.9, 0.92, 0.95} * std::min(cap, 1.0);   // caps and peaks
        }
        // Rocky: a dusty desert world, dark basalt plains, frost at the poles.
        const double d = 0.5 + 0.5 * F(px * 5, py * 5, pz * 5, oct, sd + 7, 0.62);
        const double basalt = smoothstep(0.0, 0.25, F(px * 1.3 + 4, py * 1.3, pz * 1.3, oct, sd + 8, 0.55));
        C3 c = C3{0.66, 0.38, 0.22} * (0.75 + 0.5 * h) * (0.7 + 0.45 * d);
        c = c * (1 - 0.55 * basalt) + C3{0.25, 0.17, 0.13} * (0.55 * basalt);
        const double cap = smoothstep(0.84, 0.9, lat + 0.05 * h);
        return c * (1 - cap) + C3{0.92, 0.9, 0.88} * cap;
    }
    }
}

C3 atmos_colour(PlanetKind k) {
    switch (k) {
    case PlanetKind::Ocean: return {0.35, 0.6, 1.0};
    case PlanetKind::Rocky: return {0.9, 0.6, 0.45};
    case PlanetKind::Ice:   return {0.55, 0.85, 1.0};
    case PlanetKind::Gas:   return {0.85, 0.78, 0.65};
    default:                return {0.5, 0.6, 1.0};
    }
}

// One lit sphere (the planet or its moon): its colour, or false if (x, y)
// is off it. r: radius; the rim of atmosphere is handled by the caller.
bool sphere(const Ctx& c, PlanetKind kind, double cx, double cy, double r, double atmos, double x, double y,
            std::uint32_t sd, C3& out, double& nz_out, double detail = 0.5) {
    const double dx = (x - cx) / r, dy = (y - cy) / r;
    const double d2 = dx * dx + dy * dy;
    if (d2 >= 1.0) return false;
    const double nz = std::sqrt(1.0 - d2);
    nz_out = nz;
    const Space& s = *c.s;
    const double oct = std::clamp(std::log2(r / (2.0 * c.px)) - 1.0, 1.0, 18.0);
    double spec = 0;
    C3 base = surface(kind, dx, dy, nz, oct, sd, spec, detail);
    // Zoomed in close (the planet many windows across), the scales near the
    // window's size get their contrast back, as the nebula's do.
    const double kz = std::log2(2.0 * r / std::max(c.v->span, 1e-15)) - 1.0;
    if (kz > 0) {
        const double f = 2.0 * std::exp2(kz);
        const double w = smoothstep(0.0, 2.0, kz);
        base = base * std::exp(w * 0.45 * fbm3(dx * f, dy * f, nz * f, std::max(1.0, std::min(oct - kz, 6.0)), sd + 40, 0.6));
    }
    const Sun L = sun_of(s);
    const double ndl = dx * L.x + dy * L.y + nz * L.z;
    const double lit = smoothstep(-0.08, 0.25, ndl) * std::max(ndl, 0.0) + 0.35 * smoothstep(-0.08, 0.1, ndl) * 0.1;
    out = base * (2.2 * lit) + base * 0.004;
    // The sun's glint on water and ice: the half vector between it and the eye.
    if (spec > 0) {
        double hx = L.x, hy = L.y, hz = L.z + 1;
        const double hl = std::sqrt(hx * hx + hy * hy + hz * hz);
        hx /= hl; hy /= hl; hz /= hl;
        const double nh = std::max(0.0, dx * hx + dy * hy + nz * hz);
        out += C3{1.0, 0.95, 0.85} * (spec * 1.5 * std::pow(nh, 60.0) * smoothstep(0.0, 0.2, ndl));
    }
    // Clouds over an ocean world.
    if (kind == PlanetKind::Ocean) {
        const double ct = 0.94, st = 0.342;
        const double px = ct * dx - st * dy, py = st * dx + ct * dy;
        const double w = 0.15 * fbm3(px * 2, py * 2, nz * 2, 3, sd + 20);
        const double cl = smoothstep(0.05, 0.45, fbm3(px * 3 + w, py * 6 + w, nz * 3, oct, sd + 21, 0.55));
        out = out * (1 - 0.85 * cl) + C3{0.95, 0.96, 1.0} * (2.2 * lit * cl);
    }
    // Atmosphere seen through the limb: a haze that thickens towards the edge.
    if (kind != PlanetKind::None && atmos > 0) {
        const double limb = std::pow(1.0 - nz, 2.0) * atmos;
        out = out * (1 - 0.5 * limb) + atmos_colour(kind) * (1.6 * limb * smoothstep(-0.2, 0.4, ndl));
    }
    return true;
}

// The rings: a tilted disc round the planet. Returns their light and how
// much they cover (0 .. 1) at (x, y); `front`: whether they pass in front of
// the planet there.
C3 rings_at(const Ctx& c, const Planet& P, double x, double y, double& cover, bool& front) {
    cover = 0;
    front = false;
    const Space& s = *c.s;
    if (P.rings <= 0) return {};
    const double r = P.r;
    const double tilt = 0.28;   // the ring plane seen at about 16 degrees
    const double u = (x - P.x) / r, v = (y - P.y) / r;
    // The ring plane leans with the planet's 20-degree tilt.
    const double ct = 0.94, st = 0.342;
    const double ru = ct * u + st * v, rv = (-st * u + ct * v) / tilt;
    const double rr = std::hypot(ru, rv);
    const double inner = 1.35, outer = 1.35 + 1.25 * P.rings;
    if (rr < inner || rr > outer) return {};
    front = rv < 0;   // the near half is below the planet's centre on screen
    const double t = (rr - inner) / (outer - inner);
    const std::uint32_t sd = P.seed * 977u + 7u;
    double dens = 0.55 + 0.45 * (0.5 + 0.5 * noise(rr * 9.0, 0.5, sd)) + 0.25 * noise(rr * 37.0, 1.5, sd + 1);
    dens *= smoothstep(0.0, 0.04, t) * smoothstep(1.0, 0.92, t);
    if (std::fabs(t - 0.62) < 0.025) dens *= 0.1;   // a gap, like Cassini's
    // The planet's shadow across the rings, away from the sun.
    const Sun L = sun_of(s);
    // (In 3D: the ring point, its depth from the plane's tilt; in shadow if it
    // is behind the planet from the sun and within its radius of the axis.)
    const double z = -rv * std::sqrt(1.0 - tilt * tilt);
    const double pl = u * L.x + v * L.y + z * L.z;
    const double ax = u - pl * L.x, ay = v - pl * L.y, az = z - pl * L.z;
    const double off = std::sqrt(ax * ax + ay * ay + az * az);
    const double shadow = pl < 0 ? 0.15 + 0.85 * smoothstep(0.97, 1.03, off) : 1.0;
    cover = std::clamp(dens, 0.0, 1.0) * 0.95 * (1.0 - 0.85 * std::clamp(P.ring_see, 0.0, 1.0));   // s020: see-through
    return C3{0.86, 0.8, 0.68} * (1.3 * shadow);
}

// How far out a planet can touch the picture (rings, air, moon), in its radii.
double reach(const Planet& P) { return P.moon ? std::max(3.1, std::hypot(P.moon_dx, P.moon_dy) + 0.35) : std::max(1.0 + 0.4 * P.atmos, P.rings > 0 ? 1.4 + 1.25 * P.rings : 0.0); }

// One planet, its moon and rings over the light `sky` behind it.
C3 planet_over(const Ctx& c, const Planet& P, double x, double y, C3 sky) {
    const double r = P.r;
    if (std::hypot(x - P.x, y - P.y) > reach(P) * r + 4 * c.px) return sky;
    const std::uint32_t sd = P.seed * 2654435761u + 19u;
    // The moon, behind the planet's rings and beside it.
    if (P.moon) {
        double mx = 0, my = 0, mr = 0;
        moon_spot(P, mx, my, mr);
        C3 mc;
        double nz;
        if (sphere(c, PlanetKind::Rocky, mx, my, mr, 0.0, x, y, sd + 500, mc, nz)) {
            const double grey = 0.2126 * mc.r + 0.7152 * mc.g + 0.0722 * mc.b;
            sky = C3{1, 1, 1} * grey * 0.9 + mc * 0.1;
        }
    }
    double cover = 0;
    bool front = false;
    const C3 ring = rings_at(c, P, x, y, cover, front);
    C3 out = sky;
    C3 pc;
    double nz = 0;
    const bool on = sphere(c, P.kind, P.x, P.y, r, P.atmos, x, y, sd, pc, nz, P.detail);
    if (on) out = pc;
    else if (P.atmos > 0) {
        // The rim outside the disc: scattered sunlight, brightest sunward.
        const double dx = (x - P.x) / r, dy = (y - P.y) / r;
        const double d = std::sqrt(dx * dx + dy * dy);
        const double hgt = d - 1.0;
        const double scale = 0.012 + 0.05 * P.atmos;
        if (hgt < 8 * scale) {
            const Sun L = sun_of(*c.s);
            const double toward = (dx * L.x + dy * L.y) / std::max(d, 1e-9);
            const double glow = std::exp(-hgt / scale) * P.atmos * smoothstep(-0.5, 0.6, toward);
            out += atmos_colour(P.kind) * (0.9 * glow);
        }
    }
    if (cover > 0 && (front || !on)) out = out * (1 - cover) + ring * cover;
    return out;
}

// All the planets, far (small) to near (large).
std::vector<std::size_t> planet_order(const Space& s) {
    std::vector<std::size_t> o(s.planets.size());
    for (std::size_t i = 0; i < o.size(); ++i) o[i] = i;
    std::stable_sort(o.begin(), o.end(), [&](std::size_t a, std::size_t b) { return s.planets[a].r < s.planets[b].r; });
    return o;
}
C3 planets_over(const Ctx& c, double x, double y, C3 sky) {
    for (std::size_t i : c.porder)
        if (c.s->planets[i].kind != PlanetKind::None) sky = planet_over(c, c.s->planets[i], x, y, sky);
    return sky;
}

C3 light_at(const Ctx& c, double x, double y) {
    const SpaceKind kind = c.s->kind;
    const Gas g = kind == SpaceKind::Galaxy ? galaxy_at(c, x, y) : kind == SpaceKind::Starfield ? band_at(c, x, y) : gas_at(c, x, y);
    // Behind it all: a faint, dark sky (and, past a galaxy or the band, others far off).
    C3 col{0.004, 0.005, 0.010};
    if (kind != SpaceKind::Nebula) col += far_galaxies(c, x, y);
    col += g.emit;
    col = col * C3{std::exp(-g.tau.r), std::exp(-g.tau.g), std::exp(-g.tau.b)};
    if (c.v->space.colours == SpaceColours::Palette) col = C3{1, 1, 1} * (0.3 * col.r + 0.5 * col.g + 0.2 * col.b);
    col += stars_at(c, x, y, g.tau, c.s->spikes);
    if (kind == SpaceKind::Nebula) col += core_light(c, x, y, g.tau, c.s->spikes);
    if (!c.s->planets.empty()) col = planets_over(c, x, y, col);   // s019/s020
    if (c.v->space.colours == SpaceColours::Mono) col = C3{1, 1, 1} * (0.2126 * col.r + 0.7152 * col.g + 0.0722 * col.b);
    return col;
}

std::uint8_t to_srgb(double l) {
    l = std::clamp(l, 0.0, 1.0);
    const double s = l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - 0.055;
    return static_cast<std::uint8_t>(std::lround(std::clamp(s, 0.0, 1.0) * 255));
}
double to_lin(std::uint8_t c) {
    const double s = c / 255.0;
    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
}

Rgb shown(const Ctx& c, const C3& l) {
    const double E = c.exposure;
    if (c.v->space.colours == SpaceColours::Palette) {
        // The gas's brightness through the palette (once round the loop from
        // dark to bright); stars stay white over it.
        const double t = 1.0 - std::exp(-E * (0.3 * l.r + 0.5 * l.g + 0.2 * l.b));
        const Rgb p = c.v->palette.at(c.top * t);
        const double k = std::min(1.0, t * 3.0);
        return {to_srgb(to_lin(p.r) * k), to_srgb(to_lin(p.g) * k), to_srgb(to_lin(p.b) * k)};
    }
    // A filmic shoulder per channel: bright gas runs to white, as on a photo.
    C3 t{1.0 - std::exp(-E * l.r), 1.0 - std::exp(-E * l.g), 1.0 - std::exp(-E * l.b)};
    // A touch more saturation (the shoulder washes colour out).
    const double y = 0.2126 * t.r + 0.7152 * t.g + 0.0722 * t.b;
    const double sat = 1.3;
    t = {y + (t.r - y) * sat, y + (t.g - y) * sat, y + (t.b - y) * sat};
    return {to_srgb(t.r), to_srgb(t.g), to_srgb(t.b)};
}

}  // namespace

void moon_spot(const Planet& P, double& mx, double& my, double& mr) {
    mr = 0.27 * P.r;
    if (P.moon_dx != 0 || P.moon_dy != 0) {
        mx = P.x + P.moon_dx * P.r;
        my = P.y + P.moon_dy * P.r;
        return;
    }
    const double a = 0.6 + unit(hash2(P.seed, 4, 99u)) * 1.2;
    mx = P.x + 2.7 * P.r * std::cos(a + 1.9);
    my = P.y + 2.7 * P.r * std::sin(a + 1.9);
}

int moon_at(const Space& s, double x, double y) {
    const auto order = planet_order(s);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const Planet& P = s.planets[*it];
        if (!P.moon) continue;
        double mx = 0, my = 0, mr = 0;
        moon_spot(P, mx, my, mr);
        if (std::hypot(x - mx, y - my) <= mr * 1.15) return static_cast<int>(*it);
    }
    return -1;
}

int planet_at(const Space& s, double x, double y) {
    const auto order = planet_order(s);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const Planet& P = s.planets[*it];
        const double d = std::hypot(x - P.x, y - P.y) / P.r;
        if (d <= 1.0) return static_cast<int>(*it);
        if (P.rings > 0) {   // on its rings
            const double u = (x - P.x) / P.r, v = (y - P.y) / P.r;
            const double ru = 0.94 * u + 0.342 * v, rv = (-0.342 * u + 0.94 * v) / 0.28;
            const double rr = std::hypot(ru, rv);
            if (rr >= 1.35 && rr <= 1.35 + 1.25 * P.rings) return static_cast<int>(*it);
        }
    }
    return -1;
}

void core_stars(const Space& s, CoreStar out[kCoreStars]) {
    const Layout L = layout_of(s);
    for (int i = 0; i < kCoreStars; ++i) out[i] = L.cs[i];
}

Light space_light(const View& v, double x, double y, double px) {
    const Ctx c = context(v, px);
    const C3 l = light_at(c, x, y);
    return {l.r, l.g, l.b};
}

Rgb space_sample(const View& v, double x, double y, double px) {
    const Ctx c = context(v, px);
    return shown(c, light_at(c, x, y));
}

bool render_space(const View& v, int W, int H, int x0, int y0, int tw, int th, Image& out,
                  const SpaceRenderOptions& opt) {
    W = std::max(W, 1);
    H = std::max(H, 1);
    tw = std::max(tw, 1);
    th = std::max(th, 1);
    out.w = tw;
    out.h = th;
    out.px.assign(static_cast<std::size_t>(tw) * th, 0);
    const int step = std::max(opt.step, 1);
    // A preview samples coarsely: its noise stops at its own sample size.
    const double px = v.span / H;
    Ctx c = context(v, px * step, px * std::max(step, std::max(opt.supersample, 1)));
    c.opx = px;
    const int rows = (th + step - 1) / step;
    int n = opt.threads > 0 ? opt.threads : static_cast<int>(std::thread::hardware_concurrency());
    n = std::clamp(n, 1, std::max(rows, 1));
    std::atomic<bool> stopped{false};
    const auto work = [&](int k) {
        for (int r = k; r < rows; r += n) {
            if (opt.cancel && opt.cancel->load(std::memory_order_relaxed)) { stopped = true; return; }
            const int ya = r * step, yb = std::min(ya + step, th);
            const double sy = y0 + ya + 0.5 * (yb - ya);
            for (int xa = 0; xa < tw; xa += step) {
                const int xb = std::min(xa + step, tw);
                const double sx = x0 + xa + 0.5 * (xb - xa);
                const Pt p = to_plane(v, sx, sy, W, H);
                const std::uint32_t col = pack(shown(c, light_at(c, p.x, p.y)));
                for (int yy = ya; yy < yb; ++yy)
                    std::fill_n(out.px.begin() + static_cast<std::ptrdiff_t>(yy) * tw + xa, xb - xa, col);
            }
            if (opt.rows_done) opt.rows_done->fetch_add(1, std::memory_order_relaxed);
        }
    };
    if (n == 1) work(0);
    else {
        std::vector<std::jthread> pool;
        for (int k = 0; k < n; ++k) pool.emplace_back(work, k);
    }
    return !stopped;
}

}  // namespace benoit::core
