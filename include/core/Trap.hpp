#pragma once
// core::Trap -- s005, the first way to fractalize a photo: an ORBIT TRAP.
//
// Iterate the fractal as usual, but at every step ask: has the orbit z_n
// landed inside the photo, laid on the plane as a rectangle (centre (x, y),
// `size` wide, its own aspect tall)? The first time it does, the point takes
// the photo's colour THERE -- so the photo is woven, shrunk and twisted, into
// every spiral and bulb (REQUIREMENTS, "psychedelic"). Points whose orbit
// never lands keep the palette's colour.
//
// The trap is part of the view (View::trap), so placing it, sizing it and
// choosing the photo are ordinary undoable steps. The photo's PIXELS are not
// in the view -- only its path; the window loads and caches them and hands
// them to the renderer (RenderOptions::photo) and the GPU (a texture).
//
// Newton is not escape-time and ignores the trap.
#include "core/Fractal.hpp"
#include "core/Image.hpp"
#include "core/Palette.hpp"

#include <string>

namespace benoit::core {

struct Trap {
    bool        on    = false;
    std::string photo;          // path of the photo (s005b: inside the .benoit bundle)
    double      x = 0.0, y = 0.0;   // centre in the plane
    double      size  = 1.0;    // width in the plane; height = size * photo h / w
    bool operator==(const Trap&) const = default;
};

inline constexpr double kMinTrapSize = 1e-9;
inline constexpr double kMaxTrapSize = 20.0;

// Where (zx, zy) falls on the photo, as (u, v) in [0, 1) x [0, 1) (v down,
// like the photo's rows), or false if outside. aspect = photo h / w.
bool trap_uv(const Trap& t, double aspect, double zx, double zy, double& u, double& v);

// escape() with the trap: the same loop (same families, same bailout, same
// smooth count) checking each z_n against the trap. hit = the orbit landed
// (u, v say where); otherwise mu is escape()'s answer. No cardioid shortcut:
// interior orbits are exactly the ones that land most.
struct TrapHit {
    bool   hit = false;
    double u = 0, v = 0;
    double mu = kInside;
};
TrapHit escape_trapped(Family f, double x, double y, double jr, double ji, int max_iter,
                       const Trap& t, double aspect);

// The photo's colour at (u, v), bilinear (the GPU's texture filter does the
// same), clamped at the edges.
Rgb sample(const Image& photo, double u, double v);

}  // namespace benoit::core
