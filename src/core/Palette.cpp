#include "core/Palette.hpp"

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

Rgb Palette::shade(double mu, double density) const {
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

}  // namespace benoit::core
