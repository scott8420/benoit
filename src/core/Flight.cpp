#include "core/Flight.hpp"
#include "core/Land.hpp"
#include "core/Render.hpp"
#include "core/View.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace benoit::core {

Key key_of(const View& v) {
    if (v.family == Family::Landscape) return {v.cx, v.cy, v.span, v.jr, v.ji, v.land.heading, v.land.pitch};
    return {v.cx, v.cy, v.span, v.jr, v.ji};
}

double ease(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x * x * x * (x * (6 * x - 15) + 10);   // smootherstep
}

Leg leg_between(const Key& a, const Key& b, double rho) {
    Leg l;
    l.a = a; l.b = b;
    const double w0 = a.span, w1 = b.span;
    const double dx = b.cx - a.cx, dy = b.cy - a.cy;
    l.u = std::hypot(dx, dy);
    if (l.u < 1e-9 * std::min(w0, w1)) {   // one centre: a pure zoom
        l.pure_zoom = true;
        l.S = std::fabs(std::log(w1 / w0)) / rho;
        l.k = (w1 > w0 ? 1.0 : -1.0) * rho;
        return l;
    }
    const double r2 = rho * rho, r4 = r2 * r2;
    const double b0 = (w1 * w1 - w0 * w0 + r4 * l.u * l.u) / (2 * w0 * r2 * l.u);
    const double b1 = (w1 * w1 - w0 * w0 - r4 * l.u * l.u) / (2 * w1 * r2 * l.u);
    // r_i = ln(-b_i + sqrt(b_i^2 + 1)) = -asinh(b_i), which stays exact for big b.
    l.r0 = -std::asinh(b0);
    const double r1 = -std::asinh(b1);
    l.S = (r1 - l.r0) / rho;
    return l;
}

Key Leg::at(double s) const {
    Key k = a;
    const double f = S > 0 ? std::clamp(s / S, 0.0, 1.0) : 1.0;
    k.jr = a.jr + (b.jr - a.jr) * f;
    k.ji = a.ji + (b.ji - a.ji) * f;
    if (S <= 0) { k.cx = b.cx; k.cy = b.cy; k.span = b.span; return k; }
    if (s <= 0) return k;   // exactly the key (cosh / tanh round off)
    s = std::min(s, S);
    if (pure_zoom) {
        k.span = a.span * std::exp(this->k * s);
        if (s >= S) k.span = b.span;
        k.cx = a.cx + (b.cx - a.cx) * f;
        k.cy = a.cy + (b.cy - a.cy) * f;
        return k;
    }
    const double rho = kFlightRho, w0 = a.span;
    const double us = w0 / (rho * rho) * (std::cosh(r0) * std::tanh(rho * s + r0) - std::sinh(r0));
    const double ws = w0 * std::cosh(r0) / std::cosh(rho * s + r0);
    const double g = std::clamp(us / u, 0.0, 1.0);
    k.cx = a.cx + (b.cx - a.cx) * g;
    k.cy = a.cy + (b.cy - a.cy) * g;
    k.span = ws;
    if (s >= S) { k.cx = b.cx; k.cy = b.cy; k.span = b.span; }
    return k;
}

double leg_seconds(const Leg& l, double speed) {
    speed = std::clamp(speed, kMinFlightSpeed, kMaxFlightSpeed);
    return std::max(kMinLegSeconds, l.S / speed);
}

namespace {
std::vector<Leg> legs_of(const Track& t) {
    std::vector<Leg> legs;
    const std::size_t n = t.keys.size();
    if (n < 2) return legs;
    for (std::size_t i = 0; i + 1 < n; ++i) legs.push_back(leg_between(t.keys[i], t.keys[i + 1]));
    if (t.loop) legs.push_back(leg_between(t.keys.back(), t.keys.front()));
    return legs;
}
}  // namespace

double track_seconds(const Track& t) {
    double s = 0;
    for (const auto& l : legs_of(t)) s += leg_seconds(l, t.speed);
    return s;
}

// ── s016: over the land ────────────────────────────────────────────────────
namespace {
double wrap180(double a) { return std::remainder(a, 360.0); }

double land_leg(const Key& a, const Key& b, double speed) { return land_leg_seconds(a, b, speed); }

// The keys as points in time: x, y, height, heading (unwrapped), pitch.
struct LandPath {
    std::vector<std::array<double, 5>> P;
    std::vector<double> T;   // knot times
    bool loop = false;
    double total() const { return T.empty() ? 0.0 : T.back(); }
};

LandPath land_path(const Track& tr, const std::vector<double>& height) {
    LandPath lp;
    lp.loop = tr.loop;
    const std::size_t n = tr.keys.size();
    const std::size_t m = n + (tr.loop ? 1 : 0);
    double hd = 0;
    for (std::size_t i = 0; i < m; ++i) {
        const Key& k = tr.keys[i % n];
        hd = i == 0 ? k.heading : hd + wrap180(k.heading - hd);   // the short way round
        lp.P.push_back({k.cx, k.cy, height[i % n], hd, k.pitch});
        lp.T.push_back(i == 0 ? 0.0 : lp.T.back() + land_leg(tr.keys[(i - 1) % n], k, tr.speed));
    }
    return lp;
}

// Where the path is at time t (and so how it moves): a cubic Hermite through
// the keys, each key's tangent the legs' slopes weighted by the other leg's
// length (smooth through unequal legs); at the ends of an open track, still.
std::array<double, 5> land_at(const LandPath& lp, double t) {
    const std::size_t m = lp.P.size();
    if (m == 1) return lp.P[0];
    t = std::clamp(t, 0.0, lp.total());
    std::size_t i = 0;
    while (i + 2 < m && t > lp.T[i + 1]) ++i;
    const auto tangent = [&](std::size_t k) {
        std::array<double, 5> d{};
        std::size_t a = k, b = k;
        double ta = 0, tb = 0;
        std::array<double, 5> pa{}, pb{};
        if (k == 0 || k + 1 == m) {
            if (!lp.loop) return d;   // the ends of an open track: still
            // A loop: the last point is the first again, a turn of heading on.
            const double turn = lp.P[m - 1][3] - lp.P[0][3];
            pa = lp.P[m - 2]; ta = lp.T[m - 1] - lp.T[m - 2];
            pb = lp.P[1];     tb = lp.T[1];
            if (k == 0) pa[3] -= turn; else pb[3] += turn;
            const auto& pk = lp.P[k];
            for (int c = 0; c < 5; ++c) {
                const double sa = (pk[c] - pa[c]) / ta, sb = (pb[c] - pk[c]) / tb;
                d[c] = (sa * tb + sb * ta) / (ta + tb);
            }
            return d;
        }
        a = k - 1; b = k + 1;
        ta = lp.T[k] - lp.T[a]; tb = lp.T[b] - lp.T[k];
        pa = lp.P[a]; pb = lp.P[b];
        for (int c = 0; c < 5; ++c) {
            const double sa = (lp.P[k][c] - pa[c]) / ta, sb = (pb[c] - lp.P[k][c]) / tb;
            d[c] = (sa * tb + sb * ta) / (ta + tb);
        }
        return d;
    };
    const double dt = lp.T[i + 1] - lp.T[i];
    const double u = dt > 0 ? (t - lp.T[i]) / dt : 1.0;
    const auto m0 = tangent(i), m1 = tangent(i + 1);
    const double u2 = u * u, u3 = u2 * u;
    const double h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
    std::array<double, 5> p{};
    for (int c = 0; c < 5; ++c)
        p[c] = h00 * lp.P[i][c] + h10 * dt * m0[c] + h01 * lp.P[i + 1][c] + h11 * dt * m1[c];
    return p;
}

View land_view(const View& v, double t_in, const Image* photo) {
    View out = v;
    const Track& tr = v.track;
    const std::shared_ptr<const Terrain> ter = land_terrain(v.land, photo);
    // Heights: above sea level when the ground is known, so the camera can
    // see a ridge coming and clear it; otherwise above the ground.
    std::vector<double> height;
    for (const Key& k : tr.keys) height.push_back(ter ? ground_level(v.land, *ter, k.cx, k.cy) + k.span : k.span);
    const LandPath lp = land_path(tr, height);
    const double T = lp.total();
    double t = t_in;
    if (tr.loop && T > 0) t = std::fmod(std::fmod(t, T) + T, T);
    t = std::clamp(t, 0.0, T);
    const auto at = [&](double s) {
        if (tr.loop && T > 0) s = std::fmod(std::fmod(s, T) + T, T);
        return land_at(lp, s);
    };
    const auto p = at(t);
    out.cx = p[0]; out.cy = p[1];
    out.land.heading = std::fmod(std::fmod(p[3], 360.0) + 360.0, 360.0);
    out.land.pitch = std::clamp(p[4], -80.0, 60.0);
    if (ter) {
        // Clear the ground along the way: the highest of the ground ahead
        // (and just behind), less a parabola in time -- so the climb starts
        // early and eases, and the camera never meets a hill.
        double eye = p[2];
        const double clear = std::max(0.006, 0.4 * std::min(p[2] - ground_level(v.land, *ter, p[0], p[1]), 0.05));
        for (int k = -4; k <= 12; ++k) {
            const double s = t + 0.15 * k;
            if (!tr.loop && (s < 0 || s > T)) continue;
            const auto q = at(s);
            const double g = ground_level(v.land, *ter, q[0], q[1]) + clear;
            eye = std::max(eye, g - 0.04 * (0.15 * k) * (0.15 * k));
        }
        out.span = std::clamp(eye - ground_level(v.land, *ter, p[0], p[1]), kMinAltitude, kMaxAltitude);
    } else {
        out.span = std::clamp(p[2], kMinAltitude, kMaxAltitude);
    }
    // Bank into the turn: by how fast the heading turns, at most 30 degrees.
    const double e = 0.2;
    const double rate = wrap180(at(std::min(t + e, tr.loop ? t + e : T))[3] - at(std::max(t - e, tr.loop ? t - e : 0.0))[3]) / (2 * e);
    out.land.roll = std::clamp(1.5 * rate, -30.0, 30.0);
    if (!tr.loop) out.land.roll *= std::clamp(std::min(t, T - t), 0.0, 1.0);   // level at take-off and landing
    out.land.drift = kLandWind * t_in;
    return out;
}
}  // namespace

double land_leg_seconds(const Key& a, const Key& b, double speed) {
    speed = std::clamp(speed, kMinFlightSpeed, kMaxFlightSpeed);
    const double fly = std::hypot(b.cx - a.cx, b.cy - a.cy) / 0.3;
    const double climb = std::fabs(b.span - a.span) / 0.06;
    const double turn = std::max(std::fabs(wrap180(b.heading - a.heading)), std::fabs(b.pitch - a.pitch)) / 45.0;
    return std::max(kMinLegSeconds, std::max({fly, climb, turn}) / speed);
}

double track_seconds(const View& v) {
    if (v.family != Family::Landscape) return track_seconds(v.track);
    const auto& k = v.track.keys;
    double s = 0;
    for (std::size_t i = 0; i + 1 < k.size(); ++i) s += land_leg_seconds(k[i], k[i + 1], v.track.speed);
    if (v.track.loop && k.size() >= 2) s += land_leg_seconds(k.back(), k.front(), v.track.speed);
    return s;
}

View track_view(const View& v, double t, const Image* photo) {
    if (v.family == Family::Landscape && v.track.keys.size() >= 2) return land_view(v, t, photo);
    View out = v;
    const auto& keys = v.track.keys;
    const auto apply = [&](const Key& k) {
        out.cx = k.cx; out.cy = k.cy;
        out.span = std::clamp(k.span, kMinSpan, kMaxSpan);
        out.jr = k.jr; out.ji = k.ji;
        if (v.family == Family::Landscape) { out.land.heading = k.heading; out.land.pitch = k.pitch; }
    };
    if (keys.empty()) return out;
    if (keys.size() == 1) { apply(keys.front()); return out; }
    const auto legs = legs_of(v.track);
    const double total = track_seconds(v.track);
    if (v.track.loop && total > 0) t = std::fmod(std::fmod(t, total) + total, total);
    t = std::clamp(t, 0.0, total);
    for (std::size_t i = 0; i < legs.size(); ++i) {
        const double d = leg_seconds(legs[i], v.track.speed);
        if (t <= d || i + 1 == legs.size()) {
            apply(legs[i].at(ease(t / d) * legs[i].S));
            return out;
        }
        t -= d;
    }
    apply(keys.back());
    return out;
}

namespace {
struct Rng {
    std::uint64_t s;
    std::uint64_t next() {   // splitmix64
        std::uint64_t z = (s += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    double uniform() { return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0); }
    double in(double a, double b) { return a + (b - a) * uniform(); }
};
}  // namespace

double interest_at(const View& v, double x, double y, double r, int iters) {
    const Palette& pal = v.palette;
    const Rgb c = colour_at(v, pal, x, y, iters);
    double sum = 0;
    int inside = c == pal.inside;
    for (auto [dx, dy] : {std::pair{r, 0.0}, std::pair{-r, 0.0}, std::pair{0.0, r}, std::pair{0.0, -r}}) {
        const Rgb n = colour_at(v, pal, x + dx, y + dy, iters);
        inside += n == pal.inside;
        sum += std::abs(c.r - n.r) + std::abs(c.g - n.g) + std::abs(c.b - n.b);
    }
    if (inside == 5) return 0.0;   // deep in the set: flat black
    return sum;
}

namespace {
// s016: a circuit from Home and back, a few kilometres round, each key
// pulled to the lowest, wettest ground near its place on the circle --
// down the valleys and along the rivers -- skimming low and climbing high in
// turn, each looking the way it flies.
template <class Gen> std::vector<Key> land_tour(const View& v, Gen& rng, int dives) {
    const View home = home_of(v);
    const auto ter = land_terrain(v.land, nullptr);
    const double top = kLandTop * std::clamp(v.land.relief, 0.3, 3.0);
    const double hd = v.land.heading * std::numbers::pi / 180.0;
    const double fx = std::sin(hd), fy = std::cos(hd), rx = std::cos(hd), ry = -std::sin(hd);
    const double R = 2.6;
    const double cx = home.cx + rx * R, cy = home.cy + ry * R;   // turning right, round this
    const int n = 2 * std::clamp(dives, 1, 12);
    std::vector<Key> keys;
    keys.push_back(key_of(home));
    for (int i = 1; i < n; ++i) {
        const double th = 2 * std::numbers::pi * i / n;
        const double px = cx - rx * R * std::cos(th) + fx * R * std::sin(th);
        const double py = cy - ry * R * std::cos(th) + fy * R * std::sin(th);
        double best = -1e9, bx = px, by = py;
        for (int c = 0; c < 32; ++c) {
            const double a = rng.in(0, 2 * std::numbers::pi), r = 0.6 * std::sqrt(rng.uniform());
            const double x = px + r * std::cos(a), y = py + r * std::sin(a);
            // Low and wet, but over the land: the sea is no valley.
            const double sea = v.land.water > 0.001 && ter->height(x, y) < v.land.water * top ? 0.6 : 0.0;
            const double score = ter->wetness(x, y) - 0.8 * ground_level(v.land, *ter, x, y) / top - sea;
            if (score > best) { best = score; bx = x; by = y; }
        }
        const bool low = i % 2 == 1;
        Key k = key_of(home);
        k.cx = bx; k.cy = by;
        k.span = low ? rng.in(0.03, 0.09) : rng.in(0.25, 0.7);
        k.pitch = low ? rng.in(-5.0, -1.0) : rng.in(-18.0, -8.0);
        keys.push_back(k);
    }
    // Each key looks the way it flies: from the key before to the one after.
    const std::size_t m = keys.size();
    for (std::size_t i = 1; i < m; ++i) {
        const Key& a = keys[i - 1];
        const Key& b = keys[(i + 1) % m];
        keys[i].heading = std::fmod(std::atan2(b.cx - a.cx, b.cy - a.cy) * 180.0 / std::numbers::pi + 360.0, 360.0);
    }
    return keys;
}
}  // namespace

Track random_track(const View& v, std::uint64_t seed, int dives) {
    Rng rng{seed ^ 0x5EED5EED12345ULL};
    Track t;
    t.speed = v.track.speed;
    t.loop  = true;
    const View home = home_of(v);
    t.keys.push_back(key_of(home));
    const bool pointwise = v.family != Family::Ifs && v.family != Family::Decode && v.family != Family::Landscape;
    dives = std::clamp(dives, 1, 12);
    Key last = key_of(home);
    for (int i = 0; i < 2 * dives; ++i) {
        const bool deep = i % 2 == 0;
        const double zoom = deep ? std::pow(10.0, rng.in(1.5, 3.5)) : std::pow(10.0, rng.in(0.3, 1.0));
        const double target = home.span / zoom;
        View w = home;
        if (v.family == Family::Landscape) {
            break;   // s016: its own tour, below
        } else if (pointwise) {
            // Coarse to fine: the most interesting of 48, zoom about it, again.
            while (true) {
                const double span = std::max(w.span / 6.0, target);
                const int iters = auto_iterations(span);
                double best = -1, bx = w.cx, by = w.cy;
                for (int c = 0; c < 48; ++c) {
                    const double x = w.cx + rng.in(-0.7, 0.7) * w.span;
                    const double y = w.cy + rng.in(-0.45, 0.45) * w.span;
                    const double s = interest_at(w, x, y, span / 40.0, iters);
                    if (s > best) { best = s; bx = x; by = y; }
                }
                w.cx = bx; w.cy = by; w.span = span;
                if (span <= target) break;
            }
        } else {
            const double fh = v.ifs.frame_h;
            w.cx = rng.in(-0.4, 0.4);
            w.cy = rng.in(-0.4, 0.4) * fh;
            w.span = std::clamp(target, home.span / 30.0, home.span);
        }
        Key k = key_of(w);
        if (k == last) continue;
        t.keys.push_back(k);
        last = k;
    }
    if (v.family == Family::Landscape) t.keys = land_tour(v, rng, dives);
    return t;
}

}  // namespace benoit::core
