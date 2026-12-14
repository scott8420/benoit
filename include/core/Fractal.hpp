#pragma once
// core::Fractal -- the escape-time families as pure functions of a point.
// GTK-free; the selftest checks them against known points.
//
// Each family iterates z -> f(z) + c and reports a SMOOTH (continuous)
// iteration count, so the palette can shade without bands:
//
//     mu = n + 1 - log2(log|z_n|)       (with a large bailout, |z| > 256)
//
// A point that never escapes inside max_iter is "inside" (kInside), and the
// renderer paints it the palette's inside colour.
//
//   Mandelbrot   z0 = 0, c = the point
//   Julia        z0 = the point, c = the view's Julia constant
//   BurningShip  as Mandelbrot, with |Re z| and |Im z| folded before squaring
//                (c conjugated, so the ship sails upright on screen)
//   Tricorn      (s004) z -> conj(z)^2 + c, the "Mandelbar"
//   Multibrot3   (s004) z -> z^3 + c, smooth count in base 3
//   Newton       (s004) NOT escape-time: Newton's method on z^3 - 1, each
//                point coloured by which of the three roots it falls into
//                (newton() below), shaded by how long it took
//
// Precision: doubles all the way. Benoit does no deep zoom (REQUIREMENTS:
// "not a two-week render"), so the view clamps its span where doubles run out
// (View.hpp, kMinSpan).
#include <string>
#include <string_view>
#include <vector>

namespace benoit::core {

// The order is the shader's u_family index (GpuView.cpp) -- append, never
// reorder.
enum class Family { Mandelbrot, Julia, BurningShip, Tricorn, Multibrot3, Newton,
                    Ifs,     // s006: not escape-time -- the chaos game (core/Ifs), CPU only
                    Decode,     // s007: the photo's partitioned IFS, decoded (core/Pifs), CPU only
                    Landscape,   // s013: fractal terrain seen from a camera (core/Land), CPU only
                    Space };     // s017: nebulas, galaxies and stars (core/Space), CPU only

inline constexpr double kInside = -1.0;   // escape() result for "never escaped"

// The smooth iteration count at (x, y), or kInside. (jr, ji) is the Julia
// constant; the other families ignore it.
double escape(Family f, double x, double y, double jr, double ji, int max_iter);

// Newton's method for z^3 - 1 from z0 = (x, y). Returns the smooth count of
// steps to land within reach of a root (and the root, 0..2: 1, then
// e^(+2pi i/3), then e^(-2pi i/3)), or kInside if it never settles.
double newton(double x, double y, int max_iter, int& root);
// The three roots, in that order.
inline constexpr double kNewtonRoots[3][2] = {
    {1.0, 0.0}, {-0.5, 0.86602540378443865}, {-0.5, -0.86602540378443865}};

// Mandelbrot only: is (x, y) inside the main cardioid or the period-2 bulb?
// Those points never escape, so the renderer skips the loop for them -- the
// biggest single speed-up on the home view (it is most of the black).
bool in_main_bulbs(double x, double y);

// Names, for the UI and the log. family_from_name returns false on an unknown
// name and leaves `out` alone.
std::string_view family_name(Family f);
bool             family_from_name(std::string_view name, Family& out);
const std::vector<Family>& families();   // in the order the UI lists them

}  // namespace benoit::core
