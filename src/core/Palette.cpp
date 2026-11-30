#include "core/Palette.hpp"

#include <algorithm>
#include <cmath>

namespace benoit::core {

namespace {
std::uint8_t lerp8(std::uint8_t a, std::uint8_t b, double f) {
    return static_cast<std::uint8_t>(std::lround(a + (b - a) * f));
}
}  // namespace

Rgb Palette::at(double t) const {
    if (stops.empty()) return {};
    if (stops.size() == 1) return stops.front().c;
    t -= std::floor(t);                        // wrap into [0, 1)
    // Find the stop at or before t; before the first stop we are on the
    // wrap-around segment from the last stop.
    std::size_t i = stops.size() - 1;
    for (std::size_t k = 0; k < stops.size(); ++k) {
        if (stops[k].t <= t) i = k;
        else break;
    }
    const Stop& a = stops[i];
    const Stop& b = stops[(i + 1) % stops.size()];
    double span = b.t - a.t;
    double into = t - a.t;
    if (span <= 0) span += 1.0;                // the wrap segment
    if (into < 0)  into += 1.0;
    const double f = span > 0 ? into / span : 0.0;
    return {lerp8(a.c.r, b.c.r, f), lerp8(a.c.g, b.c.g, f), lerp8(a.c.b, b.c.b, f)};
}

Rgb Palette::shade(double mu) const {
    if (mu < 0) return inside;
    // sqrt keeps the first few bands from crowding at the set's edge while the
    // far field still cycles; density scales how fast.
    return at(std::sqrt(mu) * density * 0.125);
}

const std::vector<Palette>& palettes() {
    static const std::vector<Palette> all = {
        {"Ember",
         {{0.00, {12, 7, 40}},   {0.18, {110, 30, 110}}, {0.40, {226, 83, 45}},
          {0.58, {255, 179, 71}}, {0.72, {255, 242, 176}}, {0.86, {70, 40, 120}}},
         {0, 0, 0}},
        {"Ocean",
         {{0.00, {0, 7, 100}},   {0.16, {32, 107, 203}}, {0.42, {237, 255, 255}},
          {0.64, {255, 170, 0}}, {0.86, {0, 2, 0}}},
         {0, 0, 0}},
        {"Moss",
         {{0.00, {14, 26, 14}},  {0.30, {60, 110, 50}},  {0.55, {196, 214, 140}},
          {0.75, {120, 90, 50}}},
         {6, 10, 6}},
        {"Graphite",
         {{0.00, {10, 10, 10}},  {0.50, {235, 235, 235}}},
         {0, 0, 0}},
    };
    return all;
}

const Palette& palette_named(const std::string& name) {
    for (const auto& p : palettes())
        if (p.name == name) return p;
    return palettes().front();
}

const Palette* builtin_match(const Palette& p) {
    for (const auto& b : palettes())
        if (b == p) return &b;
    return nullptr;
}

std::string edited_name(const std::string& name) {
    static const std::string tag = " (edited)";
    if (name.size() >= tag.size() && name.compare(name.size() - tag.size(), tag.size(), tag) == 0) return name;
    return (name.empty() ? std::string("Palette") : name) + tag;
}

namespace {
Palette edited(Palette p) {
    p.name = edited_name(p.name);
    return p;
}
}  // namespace

Palette with_stop_moved(Palette p, std::size_t i, double t) {
    if (i == 0 || i >= p.stops.size()) return p;
    const double lo = p.stops[i - 1].t + kStopGap;
    const double hi = (i + 1 < p.stops.size() ? p.stops[i + 1].t : 1.0) - kStopGap;
    if (lo > hi) return p;
    const double nt = std::clamp(t, lo, hi);
    if (nt == p.stops[i].t) return p;
    p.stops[i].t = nt;
    return edited(std::move(p));
}

Palette with_stop_colour(Palette p, std::size_t i, Rgb c) {
    if (i >= p.stops.size() || p.stops[i].c == c) return p;
    p.stops[i].c = c;
    return edited(std::move(p));
}

Palette with_stop_added(Palette p) {
    if (p.stops.size() >= kMaxStops || p.stops.empty()) return p;
    // The widest gap, counting the wrap from the last stop round to 1.
    std::size_t best = 0;
    double width = -1;
    for (std::size_t k = 0; k < p.stops.size(); ++k) {
        const double next = k + 1 < p.stops.size() ? p.stops[k + 1].t : 1.0;
        if (next - p.stops[k].t > width) { width = next - p.stops[k].t; best = k; }
    }
    if (width < 2 * kStopGap) return p;
    const double t = p.stops[best].t + width / 2;
    const Stop s{t, p.at(t)};
    p.stops.insert(p.stops.begin() + static_cast<std::ptrdiff_t>(best) + 1, s);
    return edited(std::move(p));
}

Palette with_stop_removed(Palette p, std::size_t i) {
    if (i == 0 || i >= p.stops.size() || p.stops.size() <= 2) return p;
    p.stops.erase(p.stops.begin() + static_cast<std::ptrdiff_t>(i));
    return edited(std::move(p));
}

Palette with_density(Palette p, double d) {
    d = std::clamp(d, kMinDensity, kMaxDensity);
    if (d == p.density) return p;
    p.density = d;
    return edited(std::move(p));
}

Palette with_inside(Palette p, Rgb c) {
    if (p.inside == c) return p;
    p.inside = c;
    return edited(std::move(p));
}

}  // namespace benoit::core
