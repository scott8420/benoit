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
    case SpaceKind::Nebula: return "Nebula";
    }
    return "Nebula";
}
bool space_kind_from_name(std::string_view s, SpaceKind& out) {
    if (s == "Nebula") { out = SpaceKind::Nebula; return true; }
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

struct Ctx {
    const View* v;
    const Space* s;
    Layout L;
    double px;        // plane units per sample
    double spx;       // plane units per output pixel (a star's blur)
    double oct;       // octaves for the gas (finer than a pixel)
    double exposure;
    C3 ha, o3, s2;    // the three emission colours
    double deep = 0, deep_k = 0;   // zoomed in: how strongly, and from which octave, detail is renewed
    double top = 1;   // Palette: where the palette is brightest (dark gas .. bright gas climbs 0 .. top)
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
                if (unit(h) > prob) continue;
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
    const double big = 40.0 + 120.0 * c.s->core;
    for (int i = 0; i < kCoreStars; ++i) {
        const CoreStar& cs = c.L.cs[i];
        const double dx = x - cs.x, dy = y - cs.y;
        const double d2 = dx * dx + dy * dy;
        const double flux = big * cs.flux;
        double v = flux * std::exp(-d2 / (2 * sig * sig));
        const double hr = (3.0 + 2.0 * std::sqrt(flux)) * px;
        const double q = 1.0 + d2 / (hr * hr);
        v += 0.02 * flux / (q * q);
        if (spikes) {
            const double len = (10.0 + 9.0 * std::sqrt(flux)) * px;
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

C3 light_at(const Ctx& c, double x, double y) {
    const Gas g = gas_at(c, x, y);
    // Behind it all: a faint, dark sky.
    C3 col{0.004, 0.005, 0.010};
    col += g.emit;
    col = col * C3{std::exp(-g.tau.r), std::exp(-g.tau.g), std::exp(-g.tau.b)};
    if (c.v->space.colours == SpaceColours::Palette) col = C3{1, 1, 1} * (0.3 * col.r + 0.5 * col.g + 0.2 * col.b);
    col += stars_at(c, x, y, g.tau, c.s->spikes);
    col += core_light(c, x, y, g.tau, c.s->spikes);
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
    const Ctx c = context(v, px * step, px * std::max(step, std::max(opt.supersample, 1)));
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
