#pragma once
// core::Flight -- s010: FLY A TRACK around the fractal. Scott: "animate a
// track around the fractal, in / out and about".
//
// A track is a list of KEYFRAMES -- views you add while exploring (centre,
// span, and the Julia constant, so a Julia flight can morph its set). The
// flight goes from key to key, and each leg is the smooth zoom-and-pan path
// of van Wijk and Nuij ("Smooth and efficient zooming and panning", 2003):
// between two views far apart compared with their size it zooms OUT, moves
// across, and zooms back IN, the way a camera crane would -- the path that
// keeps the apparent speed even, with rho = sqrt 2 (the curvature they found
// people like). Two views at one centre: a pure zoom; same size, near: a
// gentle pan with a dip out.
//
// Timing: a leg takes S / speed seconds, S its van Wijk length (about the
// number of e-fold zooms plus the pans, in screen widths), at least
// kMinLegSeconds, eased in and out so it settles on each key. Everything else
// (family, palette, photo, blend...) is the view's own: the flight moves the
// camera, not the picture.
//
// The track lives in the view (View::track), so adding a key is a step, and
// it saves with the bundle. Playing is not a step: the window shows
// track_view(v, t) without writing it.
//
// s016 -- FLYING OVER THE LAND. In the Landscape a key also keeps where the
// camera looks (heading, pitch), and a flight is not van Wijk's crane but an
// aircraft's: one smooth curve through the keys in time (Hermite, tangents
// weighted by the legs' lengths -- it flies THROUGH each key, slowing only at
// the ends of an open track), the camera banking into its turns, its height
// kept above the ground ahead (it climbs before a ridge, not into it), and
// the clouds drifting with the wind. The random tour is a circuit from Home
// that seeks out valleys and rivers, skimming low and climbing high in turn.
#include <cstdint>
#include <vector>

namespace benoit::core {

struct View;
struct Image;

inline constexpr double kFlightRho       = 1.41421356237309505;   // sqrt 2
inline constexpr double kMinLegSeconds   = 1.0;
inline constexpr double kMinFlightSpeed  = 0.1, kMaxFlightSpeed = 4.0;
inline constexpr std::size_t kMaxKeys    = 64;

struct Key {
    double cx = 0, cy = 0, span = 3;
    double jr = 0, ji = 0;
    double heading = 0, pitch = 0;   // s016: the Landscape camera (degrees)
    bool operator==(const Key&) const = default;
};

struct Track {
    std::vector<Key> keys;
    double speed = 1.0;    // van Wijk lengths per second
    bool   loop  = false;  // fly from the last key back to the first, forever
    bool operator==(const Track&) const = default;
};

Key key_of(const View& v);

// One leg's path: p(s) for s in [0, S].
struct Leg {
    Key a, b;
    double S = 0;
    double r0 = 0, u = 0;   // van Wijk's r0 and the centres' distance
    bool   pure_zoom = false;
    double k = 0;           // pure zoom: +1 out, -1 in, times rho
    Key at(double s) const;
};
Leg leg_between(const Key& a, const Key& b, double rho = kFlightRho);

double leg_seconds(const Leg& l, double speed);
// The whole flight, in seconds (a looping track counts the leg home once).
double track_seconds(const Track& t);
// The same for the view's own track (s016: over the land, a leg's time is
// set by the distance flown, the climb and the turn).
double track_seconds(const View& v);
// The view at time t (clamped; looping wraps). Fewer than 2 keys: v itself
// (with one key: that key). Over the land `photo` (the land's photo, if any)
// finds the ground, so the flight can clear it.
View track_view(const View& v, double t, const Image* photo = nullptr);
// s016: over the land, a leg's seconds at speed 1 (0.3 km/s, 60 m/s
// climbing, 45 degrees a second turning: the slowest of the three).
double land_leg_seconds(const Key& a, const Key& b, double speed);
inline constexpr double kLandWind = 0.02;   // km/s: the clouds' drift while flying

// s010 (Scott: "just randomly set the points as a default"): a random tour.
// Starts and ends at the family's home framing (so it loops), and between
// them alternates DEEP dives (x30 .. x3000, still the GPU's range) with
// pull-backs (x2 .. x10) to somewhere else on the edge. Each point is found
// coarse to fine: in the window so far, 48 random candidates, keep the most
// INTERESTING (its colour differs most from its four neighbours a fortieth of
// the window away -- the boundary, never flat interior or empty outside),
// zoom about it by 6, again, until the depth is reached. For the IFS and the
// decode (not point-by-point fractals) the points are random in the frame.
// The same seed gives the same tour.
Track random_track(const View& v, std::uint64_t seed, int dives = 4);
// How busy the picture is around (x, y) at scale r (0 = flat).
double interest_at(const View& v, double x, double y, double r, int iters);

// Smoothstep-like ease: 0 -> 0, 1 -> 1, zero speed at both ends.
double ease(double x);

}  // namespace benoit::core
