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
    if (f == Family::Newton) { int root = 0; return newton(x, y, max_iter, root); }
    if (f == Family::Ifs || f == Family::Decode || f == Family::Landscape || f == Family::Space) return kInside;   // not per-point: chaos_game / pifs_decode / render_land / render_space
    double zr = 0, zi = 0, cr = x, ci = y;
    switch (f) {
    case Family::Julia:
        zr = x;  zi = y;  cr = jr; ci = ji;
        break;
    case Family::Mandelbrot:
        if (in_main_bulbs(x, y)) return kInside;
        break;
    case Family::BurningShip:
        // The plane's imaginary axis points up; the ship is conventionally
        // drawn with it pointing down, so conjugate c to sail it upright.
        ci = -y;
        break;
    case Family::Tricorn:
    case Family::Multibrot3:
    case Family::Newton:
    case Family::Ifs:
    case Family::Decode:
    case Family::Landscape:
    case Family::Space:
        break;
    }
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
        const double r2 = zr * zr + zi * zi;
        if (r2 > kBailout2) {
            // n + 1 - log_d(log|z|): base 2 for z^2, base 3 for z^3.
            const double mu = static_cast<double>(n) + 1.0 -
                              std::log(0.5 * std::log(r2)) / std::log(cubic ? 3.0 : 2.0);
            return mu < 0 ? 0 : mu;
        }
    }
    return kInside;
}

double newton(double x, double y, int max_iter, int& root) {
    constexpr double kTol = 1e-6;   // |z - root|^2 under this: landed
    double zr = x, zi = y;
    for (int n = 0; n < max_iter; ++n) {
        // z <- (2 z^3 + 1) / (3 z^2)
        const double z2r = zr * zr - zi * zi, z2i = 2.0 * zr * zi;
        const double z3r = z2r * zr - z2i * zi, z3i = z2r * zi + z2i * zr;
        const double nr = 2.0 * z3r + 1.0, ni = 2.0 * z3i;
        const double dr = 3.0 * z2r, di = 3.0 * z2i;
        const double dd = dr * dr + di * di;
        if (dd < 1e-30) return kInside;   // at a critical point: no way on
        zr = (nr * dr + ni * di) / dd;
        zi = (ni * dr - nr * di) / dd;
        for (int k = 0; k < 3; ++k) {
            const double ex = zr - kNewtonRoots[k][0], ey = zi - kNewtonRoots[k][1];
            const double d = ex * ex + ey * ey;
            if (d < kTol) {
                root = k;
                // Quadratic convergence: log d / log tol is in [1, 2), so this
                // fraction runs 0..1 between steps -- no bands.
                const double f = d > 0 ? std::log2(std::log(d) / std::log(kTol)) : 1.0;
                return std::max(0.0, static_cast<double>(n) + 1.0 - f);
            }
        }
    }
    return kInside;
}

std::string_view family_name(Family f) {
    switch (f) {
    case Family::Mandelbrot:  return "Mandelbrot";
    case Family::Julia:       return "Julia";
    case Family::BurningShip: return "Burning Ship";
    case Family::Tricorn:     return "Tricorn";
    case Family::Multibrot3:  return "Multibrot\u00b3";
    case Family::Newton:      return "Newton";
    case Family::Ifs:         return "IFS";
    case Family::Decode:      return "Fractal decode";
    case Family::Landscape:   return "Landscape";
    case Family::Space:       return "Space";
    }
    return "Mandelbrot";
}

bool family_from_name(std::string_view name, Family& out) {
    for (Family f : families())
        if (family_name(f) == name) { out = f; return true; }
    return false;
}

const std::vector<Family>& families() {
    static const std::vector<Family> all = {Family::Mandelbrot, Family::Julia, Family::BurningShip,
                                              Family::Tricorn, Family::Multibrot3, Family::Newton,
                                              Family::Ifs, Family::Decode, Family::Landscape,
                                              Family::Space};
    return all;
}

}  // namespace benoit::core
