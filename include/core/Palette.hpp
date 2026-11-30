#pragma once
// core::Palette -- gradient stops -> a colour for a smooth iteration count.
// GTK-free. s002 shipped the built-ins and the lookup every renderer shares;
// s004 made the palette a VALUE in the view (core::View::palette), so the
// editor's every change is an ordinary undoable step on the document.
//
// A palette is a closed loop of stops at t in [0, 1); the colour for t wraps,
// so the bands cycle outward forever without a seam. The smooth count `mu`
// becomes t through `density` (cycles per 64 iterations, roughly): small =
// broad soft bands, large = tight stripes.
#include <cstdint>
#include <string>
#include <vector>

namespace benoit::core {

struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const = default;
};

struct Stop {
    double t = 0;   // [0, 1)
    Rgb    c;
    bool operator==(const Stop&) const = default;
};

struct Palette {
    std::string       name;
    std::vector<Stop> stops;    // sorted by t, the first at 0; at least two
    Rgb               inside;   // points that never escape
    double            density = 1.0;   // s004: bands per unit of sqrt(count); 1 = s002's look
    bool operator==(const Palette&) const = default;

    // The colour at t, wrapping (t = 1.25 is t = 0.25), linear between stops,
    // and from the last stop back round to the first.
    Rgb at(double t) const;
    // The colour for a smooth count (kInside -> `inside`), at `density`.
    Rgb shade(double mu) const;
};

// The built-ins, in the order the UI lists them. The first is the default.
const std::vector<Palette>& palettes();
// By name; the default when the name is unknown.
const Palette& palette_named(const std::string& name);
// The built-in this palette is, unchanged -- or nullptr once edited.
const Palette* builtin_match(const Palette& p);

// s004 editing rules, pure, so the selftest guards them. Every result keeps
// the invariants: sorted, first stop at 0, at least two stops, each later
// stop strictly between its neighbours (kStopGap apart), density in range.
inline constexpr double kStopGap    = 0.01;
inline constexpr double kMinDensity = 0.25;
inline constexpr double kMaxDensity = 6.0;
inline constexpr std::size_t kMaxStops = 12;
// Stop i to t, clamped between its neighbours (stop 0 never moves).
Palette with_stop_moved(Palette p, std::size_t i, double t);
Palette with_stop_colour(Palette p, std::size_t i, Rgb c);
// A new stop in the middle of the widest gap, coloured as the gradient
// already is there -- so adding one changes nothing until you move it.
Palette with_stop_added(Palette p);
// Stop i gone (never stop 0, never below two).
Palette with_stop_removed(Palette p, std::size_t i);
Palette with_density(Palette p, double d);
Palette with_inside(Palette p, Rgb c);
// "Ember" -> "Ember (edited)" (once); used by every edit above.
std::string edited_name(const std::string& name);

// Packed 0x00RRGGBB -- Cairo's RGB24 pixel, which the renderer writes directly.
inline std::uint32_t pack(Rgb c) {
    return (std::uint32_t{c.r} << 16) | (std::uint32_t{c.g} << 8) | std::uint32_t{c.b};
}

}  // namespace benoit::core
