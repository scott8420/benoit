#pragma once
// core::Palette -- gradient stops -> a colour for a smooth iteration count.
// GTK-free. The palette EDITOR is s004; s002 ships a few built-ins and the
// lookup every renderer (CPU now, the GPU shader in s003) shares.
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
};

struct Palette {
    std::string       name;
    std::vector<Stop> stops;    // sorted by t; at least two
    Rgb               inside;   // points that never escape

    // The colour at t, wrapping (t = 1.25 is t = 0.25), linear between stops,
    // and from the last stop back round to the first.
    Rgb at(double t) const;
    // The colour for a smooth count (kInside -> `inside`).
    Rgb shade(double mu, double density) const;
};

// The built-ins, in the order the UI lists them. The first is the default.
const std::vector<Palette>& palettes();
// By name; the default when the name is unknown.
const Palette& palette_named(const std::string& name);

// Packed 0x00RRGGBB -- Cairo's RGB24 pixel, which the renderer writes directly.
inline std::uint32_t pack(Rgb c) {
    return (std::uint32_t{c.r} << 16) | (std::uint32_t{c.g} << 8) | std::uint32_t{c.b};
}

}  // namespace benoit::core
