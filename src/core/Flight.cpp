#include "core/Flight.hpp"
#include "core/Render.hpp"
#include "core/View.hpp"

#include <algorithm>
#include <cmath>

namespace benoit::core {

Key key_of(const View& v) { return {v.cx, v.cy, v.span, v.jr, v.ji}; }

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

View track_view(const View& v, double t) {
    View out = v;
    const auto& keys = v.track.keys;
    const auto apply = [&](const Key& k) {
        out.cx = k.cx; out.cy = k.cy;
        out.span = std::clamp(k.span, kMinSpan, kMaxSpan);
        out.jr = k.jr; out.ji = k.ji;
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
            // s013: a wander across the land, skimming low, then climbing.
            const double hd = v.land.heading * 3.14159265358979 / 180.0;
            const double fwd = 1.5 * (i + 1), side = rng.in(-1.5, 1.5);
            w.cx = home.cx + std::sin(hd) * fwd + std::cos(hd) * side;
            w.cy = home.cy + std::cos(hd) * fwd - std::sin(hd) * side;
            w.span = deep ? rng.in(0.04, 0.15) : rng.in(0.5, 1.4);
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
    return t;
}

}  // namespace benoit::core
