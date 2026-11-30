#include "core/Fractal.hpp"

#include <cmath>

namespace benoit::core {

namespace {
constexpr double kBailout2 = 256.0 * 256.0;   // |z|^2 past this: escaped

// log2(log|z|) from |z|^2, for the smooth count.
inline double smooth(int n, double r2) {
    return static_cast<double>(n) + 1.0 - std::log2(0.5 * std::log(r2));
}
}  // namespace

bool in_main_bulbs(double x, double y) {
    // Main cardioid: q(q + (x - 1/4)) <= y^2 / 4, q = (x - 1/4)^2 + y^2.
    const double xq = x - 0.25;
    const double q  = xq * xq + y * y;
    if (q * (q + xq) <= 0.25 * y * y) return true;
    // Period-2 bulb: the disc of radius 1/4 around -1.
    const double xb = x + 1.0;
    return xb * xb + y * y <= 0.0625;
}

double escape(Family f, double x, double y, double jr, double ji, int max_iter) {
    double zr, zi, cr, ci;
    switch (f) {
    case Family::Julia:
        zr = x;  zi = y;  cr = jr; ci = ji;
        break;
    case Family::Mandelbrot:
        if (in_main_bulbs(x, y)) return kInside;
        zr = 0;  zi = 0;  cr = x;  ci = y;
        break;
    case Family::BurningShip:
    default:
        // The plane's imaginary axis points up; the ship is conventionally
        // drawn with it pointing down, so conjugate c to sail it upright.
        zr = 0;  zi = 0;  cr = x;  ci = -y;
        break;
    }
    const bool fold = (f == Family::BurningShip);
    for (int n = 0; n < max_iter; ++n) {
        if (fold) { zr = std::fabs(zr); zi = std::fabs(zi); }
        const double rr = zr * zr, ii = zi * zi;
        const double ri = zr * zi;
        zr = rr - ii + cr;
        zi = ri + ri + ci;
        const double r2 = zr * zr + zi * zi;
        if (r2 > kBailout2) {
            const double mu = smooth(n, r2);
            return mu < 0 ? 0 : mu;
        }
    }
    return kInside;
}

std::string_view family_name(Family f) {
    switch (f) {
    case Family::Mandelbrot:  return "Mandelbrot";
    case Family::Julia:       return "Julia";
    case Family::BurningShip: return "Burning Ship";
    }
    return "Mandelbrot";
}

bool family_from_name(std::string_view name, Family& out) {
    for (Family f : families())
        if (family_name(f) == name) { out = f; return true; }
    return false;
}

const std::vector<Family>& families() {
    static const std::vector<Family> all = {Family::Mandelbrot, Family::Julia, Family::BurningShip};
    return all;
}

}  // namespace benoit::core
