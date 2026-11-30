#include "core/Trap.hpp"

#include <algorithm>
#include <cmath>

namespace benoit::core {

bool trap_uv(const Trap& t, double aspect, double zx, double zy, double& u, double& v) {
    u = (zx - t.x) / t.size + 0.5;
    v = 0.5 - (zy - t.y) / (t.size * aspect);
    return u >= 0.0 && u < 1.0 && v >= 0.0 && v < 1.0;
}

Rgb sample(const Image& photo, double u, double v) {
    if (photo.empty()) return {};
    // Texel centres at (i + 0.5) / w, as a GL texture with linear filtering.
    const double fx = std::clamp(u * photo.w - 0.5, 0.0, photo.w - 1.0);
    const double fy = std::clamp(v * photo.h - 0.5, 0.0, photo.h - 1.0);
    const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
    const int x1 = std::min(x0 + 1, photo.w - 1), y1 = std::min(y0 + 1, photo.h - 1);
    const double ax = fx - x0, ay = fy - y0;
    const auto ch = [&](std::uint32_t p, int s) { return static_cast<double>((p >> s) & 0xff); };
    const auto mix = [&](int s) {
        const double top = ch(photo.at(x0, y0), s) * (1 - ax) + ch(photo.at(x1, y0), s) * ax;
        const double bot = ch(photo.at(x0, y1), s) * (1 - ax) + ch(photo.at(x1, y1), s) * ax;
        return static_cast<std::uint8_t>(std::lround(top * (1 - ay) + bot * ay));
    };
    return {mix(16), mix(8), mix(0)};
}

TrapHit escape_trapped(Family f, double x, double y, double jr, double ji, int max_iter,
                       const Trap& t, double aspect) {
    TrapHit r;
    if (f == Family::Newton) { r.mu = escape(f, x, y, jr, ji, max_iter); return r; }
    // Mirrors core::escape (Fractal.cpp) -- and the shader mirrors this.
    double zr = 0, zi = 0, cr = x, ci = y;
    if (f == Family::Julia) { zr = x; zi = y; cr = jr; ci = ji; }
    else if (f == Family::BurningShip) ci = -y;
    const bool fold  = (f == Family::BurningShip);
    const bool conj  = (f == Family::Tricorn);
    const bool cubic = (f == Family::Multibrot3);
    for (int n = 0; n < max_iter; ++n) {
        if (fold) { zr = std::fabs(zr); zi = std::fabs(zi); }
        if (conj) zi = -zi;
        const double rr = zr * zr, ii = zi * zi;
        if (cubic) {
            const double nr = zr * (rr - 3.0 * ii) + cr;
            zi = zi * (3.0 * rr - ii) + ci;
            zr = nr;
        } else {
            const double ri = zr * zi;
            zr = rr - ii + cr;
            zi = ri + ri + ci;
        }
        if (trap_uv(t, aspect, zr, zi, r.u, r.v)) { r.hit = true; return r; }
        const double r2 = zr * zr + zi * zi;
        if (r2 > 65536.0) {
            r.mu = std::max(0.0, static_cast<double>(n) + 1.0 -
                                     std::log(0.5 * std::log(r2)) / std::log(cubic ? 3.0 : 2.0));
            return r;
        }
    }
    return r;
}

}  // namespace benoit::core
