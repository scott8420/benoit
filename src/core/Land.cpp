#include "core/Land.hpp"
#include "core/Collage.hpp"
#include "core/Pifs.hpp"
#include "core/View.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numbers>
#include <thread>

namespace benoit::core {

std::string_view land_style_name(LandStyle s) {
    switch (s) {
    case LandStyle::Rolling: return "Rolling";
    case LandStyle::Ridged:  return "Ridged";
    case LandStyle::Alien:   return "Alien";
    }
    return "Ridged";
}

namespace {

constexpr double kPi = std::numbers::pi;
double rad(double deg) { return deg * kPi / 180.0; }
double smoothstep(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
double mix(double a, double b, double t) { return a + (b - a) * t; }

struct V3 {
    double x = 0, y = 0, z = 0;
    V3 operator+(V3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(V3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(double k) const { return {x * k, y * k, z * k}; }
    V3 operator*(V3 o) const { return {x * o.x, y * o.y, z * o.z}; }
};
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 norm(V3 a) { const double l = std::sqrt(dot(a, a)); return l > 0 ? a * (1.0 / l) : V3{0, 0, 1}; }
V3 vmix(V3 a, V3 b, double t) { return a + (b - a) * t; }

double to_lin(std::uint8_t c) {
    const double s = c / 255.0;
    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
}
std::uint8_t to_srgb(double l) {
    l = std::clamp(l, 0.0, 1.0);
    const double s = l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - 0.055;
    return static_cast<std::uint8_t>(std::lround(std::clamp(s, 0.0, 1.0) * 255));
}
V3 lin(Rgb c) { return {to_lin(c.r), to_lin(c.g), to_lin(c.b)}; }
double luma(V3 c) { return 0.2126 * c.x + 0.7152 * c.y + 0.0722 * c.z; }
// A colour from a painting is light AND surface; as a surface it is brought
// to a believable brightness (albedo), keeping its hue.
V3 albedo(Rgb c, double want) {
    V3 l = lin(c);
    const double y = std::max(luma(l), 1e-4);
    l = l * (want / y);
    return {std::min(l.x, 0.9), std::min(l.y, 0.9), std::min(l.z, 0.9)};
}

// ── noise: gradient noise, periodic on a P x P lattice ─────────────────────
std::uint32_t hash3(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    std::uint32_t h = a * 0x8da6b343u ^ b * 0xd8163841u ^ c * 0xcb1ab31fu;
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
    return h;
}
double grad(std::uint32_t h, double dx, double dy) {
    // 16 directions round the circle
    static const double gx[16] = {1, 0.92388, 0.70711, 0.38268, 0, -0.38268, -0.70711, -0.92388,
                                  -1, -0.92388, -0.70711, -0.38268, 0, 0.38268, 0.70711, 0.92388};
    const unsigned k = h & 15u;
    return gx[k] * dx + gx[(k + 4) & 15u] * dy;
}
double fade(double t) { return t * t * t * (t * (t * 6 - 15) + 10); }
// x, y in lattice cells; the lattice repeats every P cells. About [-1, 1].
double noise(double x, double y, int P, std::uint32_t seed) {
    const double fx0 = std::floor(x), fy0 = std::floor(y);
    const double dx = x - fx0, dy = y - fy0;
    const auto wrap = [P](long long i) { return static_cast<std::uint32_t>(((i % P) + P) % P); };
    const long long ix = static_cast<long long>(fx0), iy = static_cast<long long>(fy0);
    const std::uint32_t x0 = wrap(ix), x1 = wrap(ix + 1), y0 = wrap(iy), y1 = wrap(iy + 1);
    const double n00 = grad(hash3(x0, y0, seed), dx, dy);
    const double n10 = grad(hash3(x1, y0, seed), dx - 1, dy);
    const double n01 = grad(hash3(x0, y1, seed), dx, dy - 1);
    const double n11 = grad(hash3(x1, y1, seed), dx - 1, dy - 1);
    const double u = fade(dx), v = fade(dy);
    return 1.4 * mix(mix(n00, n10, u), mix(n01, n11, u), v);
}

// Fine detail for shading (bumps smaller than the grid), not periodic.
double detail(double x, double y) {
    constexpr int big = 1 << 20;
    return 0.6 * noise(x * 60, y * 60, big, 7771) + 0.3 * noise(x * 140, y * 140, big, 7772) +
           0.15 * noise(x * 320, y * 320, big, 7773);
}

int threads_for(int want) {
    const int n = want > 0 ? want : static_cast<int>(std::thread::hardware_concurrency());
    return std::max(n, 1);
}

template <class F> void parallel_rows(int rows, int threads, F&& f) {
    const int n = std::clamp(threads_for(threads), 1, std::max(rows, 1));
    std::vector<std::jthread> pool;
    for (int k = 1; k < n; ++k) pool.emplace_back([&, k] { for (int r = k; r < rows; r += n) f(r); });
    for (int r = 0; r < rows; r += n) f(r);
}

}  // namespace

// ── the photo as a reference ───────────────────────────────────────────────
std::vector<double> skyline(const Image& photo, int columns) {
    std::vector<double> out(static_cast<std::size_t>(std::max(columns, 1)), 0.4);
    if (photo.empty()) return out;
    constexpr int R = 128;
    const int C = std::max(columns, 1);
    // Box-averaged colour on a C x R grid.
    std::vector<V3> g(static_cast<std::size_t>(C) * R);
    for (int r = 0; r < R; ++r) {
        const int ya = r * photo.h / R, yb = std::max(ya + 1, (r + 1) * photo.h / R);
        for (int c = 0; c < C; ++c) {
            const int xa = c * photo.w / C, xb = std::max(xa + 1, (c + 1) * photo.w / C);
            V3 s;
            int n = 0;
            for (int y = ya; y < yb; y += std::max(1, (yb - ya) / 4))
                for (int x = xa; x < xb; x += std::max(1, (xb - xa) / 4)) {
                    const std::uint32_t p = photo.at(std::min(x, photo.w - 1), std::min(y, photo.h - 1));
                    s = s + V3{double((p >> 16) & 255), double((p >> 8) & 255), double(p & 255)};
                    ++n;
                }
            g[static_cast<std::size_t>(r) * C + c] = s * (1.0 / std::max(n, 1));
        }
    }
    std::vector<double> raw(static_cast<std::size_t>(C));
    for (int c = 0; c < C; ++c) {
        // The column, smoothed across its neighbours.
        std::vector<V3> col(R);
        for (int r = 0; r < R; ++r) {
            V3 s; int n = 0;
            for (int k = std::max(0, c - 2); k <= std::min(C - 1, c + 2); ++k) { s = s + g[static_cast<std::size_t>(r) * C + k]; ++n; }
            col[r] = s * (1.0 / n);
        }
        std::vector<V3> pre(R + 1);
        for (int r = 0; r < R; ++r) pre[r + 1] = pre[r] + col[r];
        // The split with the biggest between-class difference (Otsu, in colour);
        // the top is preferred a little (the sky is above).
        double best = -1;
        int at = R * 2 / 5;
        for (int s = R / 20; s <= R * 23 / 25; ++s) {
            const V3 a = pre[s] * (1.0 / s), b = (pre[R] - pre[s]) * (1.0 / (R - s));
            const V3 d = a - b;
            const double w = static_cast<double>(s) * (R - s) / (static_cast<double>(R) * R);
            const double score = std::sqrt(dot(d, d)) * std::sqrt(w) * (1.0 - 0.15 * s / R);
            if (score > best) { best = score; at = s; }
        }
        raw[static_cast<std::size_t>(c)] = static_cast<double>(at) / R;
    }
    // A median (stray columns) then a box (steps).
    std::vector<double> med(raw.size());
    for (int c = 0; c < C; ++c) {
        std::vector<double> w;
        for (int k = std::max(0, c - 4); k <= std::min(C - 1, c + 4); ++k) w.push_back(raw[static_cast<std::size_t>(k)]);
        std::nth_element(w.begin(), w.begin() + static_cast<std::ptrdiff_t>(w.size() / 2), w.end());
        med[static_cast<std::size_t>(c)] = w[w.size() / 2];
    }
    for (int c = 0; c < C; ++c) {
        double s = 0; int n = 0;
        for (int k = std::max(0, c - 2); k <= std::min(C - 1, c + 2); ++k) { s += med[static_cast<std::size_t>(k)]; ++n; }
        out[static_cast<std::size_t>(c)] = s / n;
    }
    return out;
}

LandColours photo_colours(const Image& photo) {
    LandColours lc;
    if (photo.empty()) return lc;
    constexpr int C = 64;
    const auto sky = skyline(photo, C);
    V3 top, hor, far, near, bright;
    double ntop = 0, nhor = 0, nfar = 0, nnear = 0, best = -1;
    const int step = std::max(1, std::min(photo.w, photo.h) / 200);
    for (int y = 0; y < photo.h; y += step)
        for (int x = 0; x < photo.w; x += step) {
            const std::uint32_t p = photo.at(x, y);
            const V3 c{double((p >> 16) & 255), double((p >> 8) & 255), double(p & 255)};
            const double u = static_cast<double>(y) / photo.h;
            const double s = sky[static_cast<std::size_t>(std::min(C - 1, x * C / photo.w))];
            if (u < s) {
                if (u < std::min(0.12, 0.6 * s)) { top = top + c; ntop += 1; }
                if (u > s - 0.08) { hor = hor + c; nhor += 1; }
                const double l = c.x + c.y + c.z;
                if (l > best) { best = l; bright = c; }
            } else {
                if (u < s + 0.12) { far = far + c; nfar += 1; }
                if (u > 0.75) { near = near + c; nnear += 1; }
            }
        }
    const auto rgb = [](V3 c, double n, Rgb fallback) {
        if (n <= 0) return fallback;
        c = c * (1.0 / n);
        return Rgb{static_cast<std::uint8_t>(std::clamp(c.x, 0.0, 255.0)), static_cast<std::uint8_t>(std::clamp(c.y, 0.0, 255.0)),
                   static_cast<std::uint8_t>(std::clamp(c.z, 0.0, 255.0))};
    };
    const auto blend = [](Rgb a, Rgb b, double t) {
        return Rgb{static_cast<std::uint8_t>(std::lround(mix(a.r, b.r, t))), static_cast<std::uint8_t>(std::lround(mix(a.g, b.g, t))),
                   static_cast<std::uint8_t>(std::lround(mix(a.b, b.b, t)))};
    };
    lc.sky_top     = rgb(top, ntop, lc.sky_top);
    lc.sky_horizon = rgb(hor, nhor, lc.sky_horizon);
    lc.rock        = rgb(far, nfar, lc.rock);
    lc.grass       = rgb(near, nnear, lc.grass);
    lc.haze        = blend(lc.sky_horizon, lc.rock, 0.2);
    lc.sand        = blend(lc.rock, lc.sky_horizon, 0.4);
    lc.water       = blend(lc.sky_top, lc.grass, 0.5);
    lc.snow        = blend(Rgb{245, 246, 248}, lc.sky_horizon, 0.15);
    if (best >= 0) lc.sun = blend(rgb(bright, 1, lc.sun), Rgb{255, 255, 255}, 0.5);
    return lc;
}

// ── the terrain ────────────────────────────────────────────────────────────
double Terrain::height(double x, double y) const {
    if (n <= 0) return 0;
    const double gx = x / world * n, gy = y / world * n;
    const double fx = std::floor(gx), fy = std::floor(gy);
    const double ax = gx - fx, ay = gy - fy;
    const int m = n - 1;
    const int x0 = static_cast<int>(static_cast<long long>(fx) & m), y0 = static_cast<int>(static_cast<long long>(fy) & m);
    const int x1 = (x0 + 1) & m, y1 = (y0 + 1) & m;
    const auto H = [&](int i, int j) { return static_cast<double>(h[static_cast<std::size_t>(j) * n + i]); };
    return mix(mix(H(x0, y0), H(x1, y0), ax), mix(H(x0, y1), H(x1, y1), ax), ay);
}

Terrain build_terrain(const Land& land, const Image* photo, int n, const std::atomic<bool>* cancel) {
    Terrain t;
    int p2 = 16;
    while (p2 < n) p2 <<= 1;
    n = p2;
    t.n = n;
    t.h.assign(static_cast<std::size_t>(n) * n, 0.0f);
    const double gain = 0.38 + 0.3 * std::clamp(land.rough, 0.0, 1.0);
    std::vector<int> periods;
    for (int P = 3; P <= n / 2; P *= 2) periods.push_back(P);
    const LandStyle style = land.style;
    const std::uint32_t seed = land.seed;
    std::vector<double> raw(static_cast<std::size_t>(n) * n);
    parallel_rows(n, 0, [&](int gy) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return;
        for (int gx = 0; gx < n; ++gx) {
            const double u = static_cast<double>(gx) / n, v = static_cast<double>(gy) / n;
            double sum = 0, amp = 1, weight = 1, norm = 0;
            for (std::size_t k = 0; k < periods.size(); ++k) {
                const int P = periods[k];
                const double nz = noise(u * P, v * P, P, seed * 977u + static_cast<std::uint32_t>(k) * 131u);
                if (style == LandStyle::Rolling) {
                    sum += amp * nz;
                } else {
                    double s = 1.0 - std::fabs(nz);   // ridges where the noise crosses 0
                    s *= s;
                    s *= weight;
                    weight = std::clamp(s * 2.0, 0.0, 1.0);
                    sum += amp * s;
                }
                norm += amp;
                amp *= gain;
            }
            raw[static_cast<std::size_t>(gy) * n + gx] = sum / norm;
        }
    });
    if (cancel && cancel->load()) return t;
    const auto [mn, mx] = std::minmax_element(raw.begin(), raw.end());
    const double lo = *mn, span = std::max(*mx - *mn, 1e-9);
    const double top = kLandTop * std::clamp(land.relief, 0.3, 3.0);
    for (std::size_t i = 0; i < raw.size(); ++i) {
        double h = (raw[i] - lo) / span;   // 0 .. 1
        switch (style) {
        case LandStyle::Rolling: h = std::pow(h, 1.6); break;   // wide valleys, rounder tops
        case LandStyle::Ridged:  h = std::pow(h, 1.35); break;
        case LandStyle::Alien: {
            h = std::pow(h, 1.2);
            const double steps = 7, s = h * steps, f = s - std::floor(s);
            h = (std::floor(s) + smoothstep(0.55, 0.95, f)) / steps;   // mesas and cliffs
            break;
        }
        }
        raw[i] = h;
    }

    // Home (the map's origin) is a valley floor: the camera starts standing
    // in the land, looking out, not perched on a peak.
    {
        const double floor0 = 0.16;   // above the default water
        parallel_rows(n, 0, [&](int gy) {
            for (int gx = 0; gx < n; ++gx) {
                double x = static_cast<double>(gx) / n * kLandWorld, y = static_cast<double>(gy) / n * kLandWorld;
                if (x >= kLandWorld / 2) x -= kLandWorld;
                if (y >= kLandWorld / 2) y -= kLandWorld;
                const double d = std::hypot(x, y);
                if (d >= 3.0) continue;
                const std::size_t i = static_cast<std::size_t>(gy) * n + gx;
                raw[i] = mix(floor0 + 0.12 * raw[i], raw[i], smoothstep(0.4, 3.0, d));
            }
        });
    }

    // The photo's skyline: a range in front of the home camera (at the map's
    // origin, looking north) whose crests stand where the photo's do.
    if (photo && !photo->empty() && land.follow > 0) {
        const auto sky = skyline(*photo, 256);
        const double vfov = rad(kLandFov);
        const double hfov = 2 * std::atan(std::tan(vfov / 2) * photo->w / std::max(photo->h, 1));
        const double eye = raw[0] * top + 0.25;   // the home camera (Home: span 0.25)
        constexpr double D = 7.0;                  // the crest's distance
        const double fol = std::clamp(land.follow, 0.0, 1.0);
        parallel_rows(n, 0, [&](int gy) {
            for (int gx = 0; gx < n; ++gx) {
                double x = static_cast<double>(gx) / n * kLandWorld, y = static_cast<double>(gy) / n * kLandWorld;
                if (x >= kLandWorld / 2) x -= kLandWorld;
                if (y >= kLandWorld / 2) y -= kLandWorld;
                if (y <= 0.05) continue;
                const double d = std::hypot(x, y);
                const double env = smoothstep(0.6, 2.5, d) * (1.0 - smoothstep(9.0, 11.8, d));
                if (env <= 0) continue;
                const double col = 0.5 + std::atan2(x, y) / hfov;
                if (col <= 0 || col >= 1) continue;
                const double edge = smoothstep(0.0, 0.1, col) * smoothstep(0.0, 0.1, 1.0 - col);
                const double r = sky[static_cast<std::size_t>(std::min(255.0, col * 256))];
                const double a = (0.5 - r) * vfov;   // the crest's elevation, seen from home
                const double crest = std::max(0.0, eye + D * std::tan(a)) / top;
                const double rise = smoothstep(1.2, D, d) * (1.0 - smoothstep(D + 0.6, 11.5, d));
                const std::size_t i = static_cast<std::size_t>(gy) * n + gx;
                const double want = crest * rise + (raw[i] - 0.35) * 0.4 * (0.4 + 0.6 * rise);
                raw[i] = mix(raw[i], std::max(want, 0.0), fol * env * edge);
            }
        });
    }
    double hmax = 0;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        t.h[i] = static_cast<float>(raw[i] * top);
        hmax = std::max(hmax, static_cast<double>(t.h[i]));
    }
    t.hmax = static_cast<float>(hmax);
    if (photo && !photo->empty() && land.photo_colours) t.colours = photo_colours(*photo);
    else if (style == LandStyle::Alien) {   // another world's light
        LandColours& c = t.colours;
        c.sky_top = {38, 48, 96}; c.sky_horizon = {226, 168, 128}; c.haze = {205, 150, 122};
        c.rock = {172, 92, 62}; c.grass = {96, 82, 112}; c.sand = {205, 165, 122};
        c.snow = {232, 226, 242}; c.water = {30, 74, 84}; c.sun = {255, 226, 200};
    }
    return t;
}

std::shared_ptr<const Terrain> land_terrain(const Land& land, const Image* photo) {
    struct Key {
        LandStyle style; std::uint32_t seed; double rough, relief, follow; const Image* photo; int pw, ph; bool colours;
        bool operator==(const Key&) const = default;
    };
    static std::mutex mx;
    static std::vector<std::pair<Key, std::shared_ptr<const Terrain>>> cache;
    const bool usep = photo && !photo->empty();
    const Key k{land.style, land.seed, land.rough, land.relief, usep ? land.follow : 0.0, usep ? photo : nullptr,
                usep ? photo->w : 0, usep ? photo->h : 0, usep && land.photo_colours};
    std::lock_guard lk(mx);   // one build at a time: the second asker waits and shares it
    for (auto& [key, t] : cache) if (key == k) return t;
    auto t = std::make_shared<const Terrain>(build_terrain(land, usep ? photo : nullptr));
    cache.insert(cache.begin(), {k, t});
    if (cache.size() > 2) cache.pop_back();
    return t;
}

double eye_height(const View& v, const Terrain& t) {
    const double wl = v.land.water > 0.001 ? v.land.water * kLandTop * std::clamp(v.land.relief, 0.3, 3.0) : -1e9;
    return std::max(t.height(v.cx, v.cy), wl) + std::clamp(v.span, kMinAltitude, kMaxAltitude);
}

// ── s014: figures ──────────────────────────────────────────────────────────
std::string_view figure_kind_name(FigureKind k) {
    switch (k) {
    case FigureKind::Photo:     return "The photo's person";
    case FigureKind::Standing:  return "Standing";
    case FigureKind::Walking:   return "Walking";
    case FigureKind::Traveller: return "Traveller";
    }
    return "Traveller";
}

float Sprite::alpha(double u, double v) const {
    if (empty() || u < 0 || u > 1 || v < 0 || v > 1) return 0;
    const double fx = u * (w - 1), fy = (1 - v) * (h - 1);   // row 0 is the top
    const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
    const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const double ax = fx - x0, ay = fy - y0;
    const auto A = [&](int x, int y) { return static_cast<double>(a[static_cast<std::size_t>(y) * w + x]); };
    return static_cast<float>(mix(mix(A(x0, y0), A(x1, y0), ax), mix(A(x0, y1), A(x1, y1), ax), ay));
}

namespace {

V3 sprite_colour(const Sprite& s, double u, double v) {
    const int x = std::clamp(static_cast<int>(u * s.w), 0, s.w - 1);
    const int y = std::clamp(static_cast<int>((1 - v) * s.h), 0, s.h - 1);
    const std::size_t i = 3 * (static_cast<std::size_t>(y) * s.w + x);
    return {s.rgb[i], s.rgb[i + 1], s.rgb[i + 2]};
}

// Distance from p to the segment a-b, minus r (a capsule's signed distance).
double capsule(double px, double py, double ax, double ay, double bx, double by, double r) {
    const double vx = bx - ax, vy = by - ay, wx = px - ax, wy = py - ay;
    const double t = std::clamp((wx * vx + wy * vy) / std::max(vx * vx + vy * vy, 1e-12), 0.0, 1.0);
    return std::hypot(wx - t * vx, wy - t * vy) - r;
}

// A drawn figure. x across (-0.5 .. 0.5 of the height's units times the
// aspect), y up (0 feet .. 1 crown), both in units of its height.
Sprite drawn_figure(FigureKind k) {
    Sprite s;
    s.h = 192;
    s.w = 80;   // aspect 0.42
    s.a.assign(static_cast<std::size_t>(s.w) * s.h, 0.0f);
    s.rgb.assign(3 * s.a.size(), 0.0f);
    const double aspect = static_cast<double>(s.w) / s.h, px = 1.2 / s.h;
    V3 cloth = {0.035, 0.032, 0.03}, accent = {0.06, 0.045, 0.03};
    if (k == FigureKind::Walking) { cloth = {0.05, 0.04, 0.028}; accent = {0.09, 0.06, 0.035}; }
    if (k == FigureKind::Traveller) { cloth = {0.028, 0.02, 0.016}; accent = {0.02, 0.018, 0.017}; }
    const V3 skin = {0.35, 0.22, 0.15};
    for (int j = 0; j < s.h; ++j)
        for (int i = 0; i < s.w; ++i) {
            const double x = ((i + 0.5) / s.w - 0.5) * aspect, y = 1.0 - (j + 0.5) / s.h;
            double d = 1e9, dhead = capsule(x, y, 0, 0.915, 0, 0.915, 0.062);
            const auto U = [&](double v) { d = std::min(d, v); };
            U(dhead);
            if (k == FigureKind::Traveller) {
                U(capsule(x, y, 0, 0.9, 0, 0.9, 0.08));                      // the hood
                const double hem = 0.02 + 0.025 * (0.5 + 0.5 * std::sin(x * 90 + 1.3 * std::sin(x * 37)));
                const double half = 0.075 + 0.17 * std::clamp((0.84 - y) / 0.82, 0.0, 1.0);
                if (y > hem && y < 0.86) U(std::fabs(x + 0.01) - half);       // the cloak
                U(capsule(x, y, 0.15, 0.0, 0.2, 0.97, 0.011));                // the staff
                U(capsule(x, y, 0.08, 0.66, 0.17, 0.62, 0.028));              // the hand on it
            } else {
                U(capsule(x, y, 0, 0.84, 0, 0.55, 0.075));                    // the body
                U(capsule(x, y, -0.085, 0.79, 0.085, 0.79, 0.04));            // the shoulders
                const bool walk = k == FigureKind::Walking;
                U(capsule(x, y, -0.1, 0.79, walk ? -0.17 : -0.12, 0.52, 0.03));
                U(capsule(x, y, 0.1, 0.79, walk ? 0.06 : 0.12, 0.52, 0.03));
                U(capsule(x, y, -0.035, 0.55, walk ? -0.13 : -0.045, 0.02, 0.038));
                U(capsule(x, y, 0.035, 0.55, walk ? 0.11 : 0.045, 0.03, 0.038));
            }
            const double al = smoothstep(px, -px, d);
            const std::size_t q = static_cast<std::size_t>(j) * s.w + i;
            s.a[q] = static_cast<float>(al);
            const double var = 0.88 + 0.24 * (0.5 + 0.5 * noise(x * 14, y * 30, 1 << 20, 4242));
            V3 c = vmix(cloth, accent, smoothstep(0.45, 0.6, y) * 0.6) * var;
            if (dhead < px && k != FigureKind::Traveller) c = skin;
            if (k == FigureKind::Traveller && dhead < 0 && x > -0.02 && y < 0.93) c = skin * 0.5;   // a face in the hood's shade
            s.rgb[3 * q] = static_cast<float>(c.x); s.rgb[3 * q + 1] = static_cast<float>(c.y); s.rgb[3 * q + 2] = static_cast<float>(c.z);
        }
    return s;
}

// The photo's person: the subject (core/Collage's mask), coloured by the
// photo's fractal decode (core/Pifs) -- rebuilt from its own rules.
Sprite photo_figure(const Image& photo) {
    Sprite s;
    const Mask m = subject_mask(photo, 160);
    if (m.empty()) return s;
    int x0 = m.w, y0 = m.h, x1 = -1, y1 = -1;
    for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x)
            if (m.at(x, y)) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 < x0 || y1 < y0) return s;
    const auto code = pifs_code_cached(photo, 8);
    if (!code || code->empty()) return s;
    const int dw = code->w * 2, dh = code->h * 2;
    const auto dec = pifs_decode_cached(code, dw, dh, 10);
    if (!dec || dec->empty()) return s;
    // The sprite at 4 x the mask's cells, the edge softened over a cell.
    constexpr int K = 4;
    s.w = (x1 - x0 + 1) * K; s.h = (y1 - y0 + 1) * K;
    s.a.assign(static_cast<std::size_t>(s.w) * s.h, 0.0f);
    s.rgb.assign(3 * s.a.size(), 0.0f);
    const auto on = [&](int x, int y) { return x >= 0 && y >= 0 && x < m.w && y < m.h && m.at(x, y) ? 1.0 : 0.0; };
    for (int j = 0; j < s.h; ++j)
        for (int i = 0; i < s.w; ++i) {
            const double mx = x0 + (i + 0.5) / K - 0.5, my = y0 + (j + 0.5) / K - 0.5;
            const int ix = static_cast<int>(std::floor(mx)), iy = static_cast<int>(std::floor(my));
            const double ax = mx - ix, ay = my - iy;
            const double al = mix(mix(on(ix, iy), on(ix + 1, iy), ax), mix(on(ix, iy + 1), on(ix + 1, iy + 1), ax), ay);
            const std::size_t q = static_cast<std::size_t>(j) * s.w + i;
            s.a[q] = static_cast<float>(smoothstep(0.25, 0.75, al));
            const double u = (x0 + (i + 0.5) / K) / m.w, v = (y0 + (j + 0.5) / K) / m.h;
            const std::uint32_t p = dec->at(std::clamp(static_cast<int>(u * dec->w), 0, dec->w - 1),
                                            std::clamp(static_cast<int>(v * dec->h), 0, dec->h - 1));
            // A painting's colours are light already; as a surface, a little darker.
            const V3 c = V3{to_lin((p >> 16) & 255), to_lin((p >> 8) & 255), to_lin(p & 255)} * 0.8;
            s.rgb[3 * q] = static_cast<float>(c.x); s.rgb[3 * q + 1] = static_cast<float>(c.y); s.rgb[3 * q + 2] = static_cast<float>(c.z);
        }
    return s;
}

}  // namespace

std::shared_ptr<const Sprite> figure_sprite(FigureKind k, const Image* photo) {
    static std::mutex mx;
    static std::shared_ptr<const Sprite> drawn[4];
    static const Image* last_photo = nullptr;
    static int last_w = 0, last_h = 0;
    static std::shared_ptr<const Sprite> from_photo;
    std::lock_guard lk(mx);
    if (k == FigureKind::Photo) {
        if (!photo || photo->empty()) return nullptr;
        if (photo != last_photo || photo->w != last_w || photo->h != last_h || !from_photo) {
            from_photo = std::make_shared<const Sprite>(photo_figure(*photo));
            last_photo = photo; last_w = photo->w; last_h = photo->h;
        }
        return from_photo->empty() ? nullptr : from_photo;
    }
    auto& d = drawn[static_cast<int>(k)];
    if (!d) d = std::make_shared<const Sprite>(drawn_figure(k));
    return d;
}

double figure_size_for(double dist) {
    // Life size (1.8 m) -- unless that would be under a 25th of the frame
    // there, too small to see or grab: then that.
    return std::clamp(std::max(0.0018, dist * 2 * std::tan(rad(kLandFov) / 2) / 25.0), kMinFigure, kMaxFigure);
}

// ── the renderer ───────────────────────────────────────────────────────────
namespace {

struct Fig {
    V3 base, n, right;             // feet; the card's normal (towards the camera); its right
    double size = 0, width = 0;
    bool flip = false;
    std::shared_ptr<const Sprite> sp;
};

struct Scene {
    const Terrain& t;
    V3 eye, f, r, u;
    double tanv = 0, aspect = 1;
    V3 sun;            // towards the sun
    double wl = -1e9;  // water level (-1e9: none)
    double top = 1, snow = 0.7, dens = 0.03;
    V3 sky_top, sky_hor, haze, sun_c, rock, grass, sand, snowc, water;
    double step_k = 0.45;
    std::vector<Fig> figs;   // s014

    Scene(const View& v, const Terrain& tt, int W, int H, const Image* photo = nullptr) : t(tt) {
        const Land& L = v.land;
        top = kLandTop * std::clamp(L.relief, 0.3, 3.0);
        if (L.water > 0.001) wl = L.water * top;
        eye = {v.cx, v.cy, eye_height(v, t)};
        const double hd = rad(L.heading), pt = rad(std::clamp(L.pitch, -80.0, 60.0));
        f = {std::sin(hd) * std::cos(pt), std::cos(hd) * std::cos(pt), std::sin(pt)};
        r = norm(V3{std::cos(hd), -std::sin(hd), 0});
        u = cross(r, f);
        tanv = std::tan(rad(kLandFov) / 2);
        aspect = static_cast<double>(W) / std::max(H, 1);
        const double az = rad(L.sun_az), el = rad(std::clamp(L.sun_el, -5.0, 89.0));
        sun = norm(V3{std::sin(az) * std::cos(el), std::cos(az) * std::cos(el), std::sin(el)});
        snow = std::clamp(L.snow, 0.0, 1.0);
        dens = 0.012 + 0.07 * std::clamp(L.haze, 0.0, 1.0);
        const LandColours& c = t.colours;
        sky_top = lin(c.sky_top); sky_hor = lin(c.sky_horizon); haze = lin(c.haze);
        // The sun: its colour from the picture, its strength from how high it stands.
        sun_c = lin(c.sun) * (1.3 + 1.2 * smoothstep(-0.05, 0.5, sun.z));
        rock = albedo(c.rock, 0.16); grass = albedo(c.grass, 0.1); sand = albedo(c.sand, 0.3);
        snowc = albedo(c.snow, 0.55); water = albedo(c.water, 0.04);
        step_k = L.style == LandStyle::Alien ? 0.3 : 0.45;
        for (const Figure& g : L.figures) {
            Fig fg;
            fg.sp = figure_sprite(g.kind, photo);
            if (!fg.sp) continue;
            fg.size = g.size;
            fg.width = g.size * fg.sp->aspect();
            fg.flip = g.flip;
            fg.base = {g.x, g.y, t.height(g.x, g.y) - 0.03 * g.size};
            fg.n = norm(V3{eye.x - g.x, eye.y - g.y, 0});
            if (std::hypot(eye.x - g.x, eye.y - g.y) < 1e-9) fg.n = V3{0, -1, 0};
            fg.right = {-fg.n.y, fg.n.x, 0};
            figs.push_back(std::move(fg));
        }
    }

    // Where the ray (o, d) meets figure k's card: distance and alpha (0 = no).
    double card(const Fig& g, V3 o, V3 d, V3 n, V3 right, double& u, double& v) const {
        const double dn = dot(d, n);
        if (std::fabs(dn) < 1e-9) return -1;
        const double tt = dot(g.base - o, n) / dn;
        if (tt <= 0) return -1;
        const V3 rel = o + d * tt - g.base;
        u = dot(rel, right) / g.width + 0.5;
        v = rel.z / g.size;
        if (g.flip) u = 1 - u;
        if (u < 0 || u > 1 || v < 0 || v > 1) return -1;
        return tt;
    }

    // The figures' shadows on the ground at p: each card turned square to the sun.
    double figure_shadow(V3 p) const {
        double light = 1;
        if (figs.empty() || sun.z <= 0) return 1;
        V3 ns = V3{-sun.x, -sun.y, 0};
        if (dot(ns, ns) < 1e-12) return 1;
        ns = norm(ns);
        const V3 rs = {-ns.y, ns.x, 0};
        for (const Fig& g : figs) {
            if (std::hypot(p.x - g.base.x, p.y - g.base.y) > 12 * g.size + 0.01) continue;
            double u = 0, v = 0;
            const double tt = card(g, p, sun, ns, rs, u, v);
            if (tt > 0) light *= 1.0 - 0.9 * g.sp->alpha(u, v);
        }
        return light;
    }

    // The figures over what is behind them, far to near.
    V3 figures_over(V3 c, V3 d, double thit) const {
        if (figs.empty()) return c;
        struct Hit { double t; const Fig* g; double u, v; };
        Hit hits[kMaxFigures];
        std::size_t nh = 0;
        for (const Fig& g : figs) {
            double u = 0, v = 0;
            const double tt = card(g, eye, d, g.n, g.right, u, v);
            if (tt > 0 && tt < thit && nh < kMaxFigures) hits[nh++] = {tt, &g, u, v};
        }
        std::sort(hits, hits + nh, [](const Hit& a, const Hit& b) { return a.t > b.t; });
        for (std::size_t k = 0; k < nh; ++k) {
            const Hit& h = hits[k];
            const double al = h.g->sp->alpha(h.u, h.v);
            if (al <= 0.002) continue;
            const V3 a = sprite_colour(*h.g->sp, h.u, h.v);
            const V3 p = eye + d * h.t;
            const double face = dot(h.g->n, sun);   // the sun on the side we see?
            const double sh = shadow(p + V3{0, 0, 0.0005});
            const V3 amb = vmix(sky_hor, sky_top, 0.5) * 0.45 + grass * 0.15;
            const V3 lit = a * (sun_c * (sh * (0.2 + 0.8 * std::max(face, 0.0))) + amb);
            c = vmix(c, fog(lit, d, h.t), al);
        }
        return c;
    }

    V3 ray(double px, double py, int W, int H) const {
        const double sx = (2 * px / W - 1) * tanv * aspect;
        const double sy = (1 - 2 * py / H) * tanv;
        return norm(f + r * sx + u * sy);
    }

    V3 sky(V3 d) const {
        const double s = std::max(d.z, 0.0);
        V3 c = vmix(sky_hor, sky_top, std::pow(s, 0.45));
        if (d.z < 0) c = vmix(sky_hor, haze, std::min(1.0, -d.z * 8));
        const double mu = std::max(dot(d, sun), 0.0);
        c = c + sun_c * (0.08 * std::pow(mu, 6) + 0.25 * std::pow(mu, 48));
        if (mu > 0.99985) c = c + sun_c * 6.0;   // the disc
        return c;
    }

    // March the ray (from o along d) to the ground; returns the distance, or
    // -1 if it reaches tmax / the sky first.
    double march(V3 o, V3 d, double tmax, int max_steps) const {
        double t = 0.002, prev = 0;
        const double hm = t_hmax();
        for (int i = 0; i < max_steps && t < tmax; ++i) {
            const V3 p = o + d * t;
            if (p.z > hm && d.z >= 0) return -1;
            const double dz = p.z - this->t.height(p.x, p.y);
            if (dz < 0.0006 * t) {
                double a = prev, b = t;   // refine
                for (int k = 0; k < 7; ++k) {
                    const double m = 0.5 * (a + b);
                    const V3 q = o + d * m;
                    if (q.z - this->t.height(q.x, q.y) < 0) b = m; else a = m;
                }
                return b;
            }
            prev = t;
            t += std::max(step_k * dz, 0.0015 * t + 0.0006);
        }
        return -1;
    }
    double t_hmax() const { return t.hmax + 0.001; }

    double shadow(V3 p) const {
        if (sun.z <= 0) return 0;
        double res = 1, s = 0.01;
        const double hm = t_hmax();
        for (int i = 0; i < 56 && s < 12; ++i) {
            const V3 q = p + sun * s;
            if (q.z > hm) break;
            const double dz = q.z - t.height(q.x, q.y);
            if (dz < 0) return 0;
            res = std::min(res, 14 * dz / s);
            s += std::max(0.5 * dz, 0.01 + 0.02 * s);
        }
        return std::clamp(res, 0.0, 1.0);
    }

    V3 normal_at(V3 p, double dist, bool fine) const {
        const double e = t.world / t.n;
        const double hx = t.height(p.x + e, p.y) - t.height(p.x - e, p.y);
        const double hy = t.height(p.x, p.y + e) - t.height(p.x, p.y - e);
        V3 n = norm(V3{-hx / (2 * e), -hy / (2 * e), 1});
        if (fine) {
            const double k = 0.0009 * (1.0 - smoothstep(0.3, 4.0, dist));
            if (k > 0) {
                const double de = 0.002;
                const double d0 = detail(p.x, p.y);
                const double dx = (detail(p.x + de, p.y) - d0) / de, dy = (detail(p.x, p.y + de) - d0) / de;
                n = norm(n + V3{-dx * k, -dy * k, 0});
            }
        }
        return n;
    }

    V3 fog(V3 c, V3 d, double dist) const {
        // Thicker low down: valleys fill with haze, peaks stand clear.
        const double z = eye.z + 0.5 * d.z * std::min(dist, 30.0);
        const double k = dens * (0.45 + 1.4 * std::exp(-std::max(z, 0.0) / (0.35 * top)));
        const double fa = 1.0 - std::exp(-dist * k);
        const double mu = std::max(dot(d, sun), 0.0);
        const V3 fc = haze + sun_c * (0.12 * std::pow(mu, 8));
        return vmix(c, fc, fa);
    }

    V3 ground(V3 p, V3 d, double dist, bool fine) const {
        const V3 n = normal_at(p, dist, fine);
        const double hrel = p.z / top;
        const double slope = n.z;
        const double var = detail(p.x * 0.05, p.y * 0.05);   // broad patches
        double rocky = smoothstep(0.82, 0.62, slope) + 0.6 * smoothstep(0.4, 0.85, hrel + 0.1 * var);
        rocky = std::clamp(rocky, 0.0, 1.0);
        V3 a = vmix(grass, rock, rocky) * (0.85 + 0.25 * var);
        if (wl > -1e8 && p.z < wl + 0.005 * top && slope > 0.75) a = vmix(a, sand, 0.8 * smoothstep(wl + 0.005 * top, wl, p.z));
        if (snow < 0.999) {
            const double line = snow + 0.06 * var;
            const double s = smoothstep(line, line + 0.04, hrel) * smoothstep(0.5, 0.7, slope);
            a = vmix(a, snowc, s);
        }
        const double diff = std::max(dot(n, sun), 0.0);
        double sh = diff > 0 ? shadow(p + n * 0.003) : 0.0;
        if (sh > 0) sh *= figure_shadow(p);
        const V3 amb = vmix(sky_hor, sky_top, 0.5) * (0.35 * (0.6 + 0.4 * n.z));
        const V3 bounce = grass * (0.25 * (0.5 - 0.5 * n.z));
        const V3 c = a * (sun_c * (diff * sh) + amb + bounce);
        return fog(c, d, dist);
    }

    V3 shade(V3 d) const {
        double thit = 1e9;
        const V3 c = shade_behind(d, thit);
        return figures_over(c, d, thit);
    }

    V3 shade_behind(V3 d, double& thit) const {
        double tmax = 80;
        double tw = -1;
        if (wl > -1e8 && d.z < 0 && eye.z > wl) { tw = (wl - eye.z) / d.z; tmax = std::min(tmax, tw); }
        const double th = march(eye, d, tmax + 0.01, 420);
        if (th > 0 && (tw < 0 || th < tw)) { thit = th; return ground(eye + d * th, d, th, true); }
        if (tw > 0 && tw < 80) {
            thit = tw;
            const V3 p = eye + d * tw;
            // Ripples, fading with distance.
            const double k = 0.0016 * (1.0 - smoothstep(0.2, 3.0, tw));
            const auto rip = [](double x, double y) {
                constexpr int big = 1 << 20;
                return noise(x * 14, y * 40, big, 911) + 0.5 * noise(x * 31, y * 85, big, 912);
            };
            const double de = 0.002, d0 = rip(p.x, p.y);
            const double dx = (rip(p.x + de, p.y) - d0) / de, dy = (rip(p.x, p.y + de) - d0) / de;
            const V3 n = norm(V3{-dx * k, -dy * k, 1});
            const double c = std::max(-dot(d, n), 0.0);
            const double F = 0.02 + 0.98 * std::pow(1 - c, 5);
            V3 rd = d - n * (2 * dot(d, n));
            rd.z = std::max(rd.z, 0.002);
            const double tr = march(p + V3{0, 0, 0.001}, rd, 40, 160);
            V3 refl = tr > 0 ? ground(p + rd * tr, rd, tw + tr, false) : sky(rd);
            const double sh = shadow(p + V3{0, 0, 0.002});
            refl = refl + sun_c * (2.0 * std::pow(std::max(dot(rd, sun), 0.0), 300) * sh);
            const V3 body = water * (sun_c * (0.3 * std::max(sun.z, 0.0) * sh) + sky_top * 0.4);
            return fog(vmix(body, refl, F), d, tw);
        }
        return sky(d);
    }
};

Rgb out_colour(V3 c) {
    // A gentle shoulder for the bright sky and the sun; then sRGB.
    const auto tone = [](double x) { x = std::max(x, 0.0); return x / (1 + 0.12 * x) * 1.06; };
    return Rgb{to_srgb(tone(c.x)), to_srgb(tone(c.y)), to_srgb(tone(c.z))};
}

}  // namespace

Rgb land_sample(const View& v, const Terrain& t, int W, int H, double px, double py, const Image* photo) {
    const Scene sc(v, t, W, H, photo);
    return out_colour(sc.shade(sc.ray(px, py, W, H)));
}

bool land_pick(const View& v, int W, int H, double px, double py, double& x, double& y, const Image* photo) {
    const auto t = land_terrain(v.land, photo);
    const Scene sc(v, *t, W, H);
    double thit = 1e9;
    const V3 d = sc.ray(px, py, W, H);
    sc.shade_behind(d, thit);
    if (thit >= 1e8) return false;
    x = sc.eye.x + d.x * thit;
    y = sc.eye.y + d.y * thit;
    return true;
}

int figure_at(const View& v, int W, int H, double px, double py, const Image* photo) {
    if (v.land.figures.empty()) return -1;
    const auto t = land_terrain(v.land, photo);
    const Scene sc(v, *t, W, H);
    const V3 d = sc.ray(px, py, W, H);
    double thit = 1e9;
    sc.shade_behind(d, thit);
    int best = -1;
    double bt = thit;
    for (std::size_t i = 0; i < v.land.figures.size(); ++i) {
        const Figure& g = v.land.figures[i];
        auto sp = figure_sprite(g.kind, photo);
        if (!sp) continue;
        Fig fg;
        fg.sp = sp; fg.size = g.size; fg.width = g.size * sp->aspect(); fg.flip = g.flip;
        fg.base = {g.x, g.y, t->height(g.x, g.y) - 0.03 * g.size};
        fg.n = norm(V3{sc.eye.x - g.x, sc.eye.y - g.y, 0});
        fg.right = {-fg.n.y, fg.n.x, 0};
        double u = 0, vv = 0;
        const double tt = sc.card(fg, sc.eye, d, fg.n, fg.right, u, vv);
        // A little forgiving: within the card and near the figure counts.
        if (tt > 0 && tt < bt && sp->alpha(u, vv) > 0.05) { bt = tt; best = static_cast<int>(i); }
    }
    return best;
}

bool render_land(const View& v, int W, int H, int x0, int y0, int tw, int th, Image& out,
                 const LandRenderOptions& opt) {
    W = std::max(W, 1); H = std::max(H, 1);
    tw = std::max(tw, 1); th = std::max(th, 1);
    out.w = tw; out.h = th;
    out.px.assign(static_cast<std::size_t>(tw) * th, 0);
    const auto terrain = land_terrain(v.land, opt.photo);
    if (opt.cancel && opt.cancel->load()) return false;
    const Scene sc(v, *terrain, W, H, opt.photo);
    const int step = std::max(opt.step, 1);
    const int rows = (th + step - 1) / step;
    std::atomic<bool> stopped{false};
    parallel_rows(rows, opt.threads, [&](int r) {
        if (stopped) return;
        if (opt.cancel && opt.cancel->load(std::memory_order_relaxed)) { stopped = true; return; }
        const int ya = r * step, yb = std::min(ya + step, th);
        for (int xa = 0; xa < tw; xa += step) {
            const int xb = std::min(xa + step, tw);
            const double px = x0 + xa + 0.5 * (xb - xa), py = y0 + ya + 0.5 * (yb - ya);
            const std::uint32_t c = pack(out_colour(sc.shade(sc.ray(px, py, W, H))));
            for (int y = ya; y < yb; ++y)
                for (int x = xa; x < xb; ++x) out.px[static_cast<std::size_t>(y) * tw + x] = c;
        }
    });
    return !stopped;
}

}  // namespace benoit::core
