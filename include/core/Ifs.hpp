#pragma once
// core::Ifs -- s006, the second way to fractalize a photo: an ITERATED
// FUNCTION SYSTEM, drawn with the chaos game.
//
// An IFS is a handful of affine maps, each a shrunken, turned, maybe
// squashed or mirrored copy of the plane. Barnsley's COLLAGE THEOREM: lay
// copies of the frame over a picture until together they cover it, and the
// attractor -- the one shape that is exactly its own collage -- looks like
// the picture. A fern is four maps; a tree five; a photo's subject a dozen.
//
// THE FRAME. Maps live on the plane around a frame of width 1 and height
// frame_h, centred at the origin, y up -- the photo laid on the plane
// (frame_h = the photo's h / w). The collage covers the frame; the chaos game
// colours each point from the photo at that point (Colour::Photo), or, with
// no photo or by choice, by which maps brought it there (Colour::Maps, the
// "flame" way: a running blend of each map's place in the palette).
//
// THE CHAOS GAME. Start anywhere, apply a map picked at random (weighted by
// how much area it keeps, |det|, with a floor so a flat stem still gets
// drawn), plot, repeat. Every pixel counts its hits and sums their colours;
// the picture is the average colour, its strength the log of the count, over
// the palette's inside colour -- dense parts glow, thin parts fade, nothing
// clips. Seeded, so a picture is the same every time for the same threads.
#include "core/Image.hpp"
#include "core/Palette.hpp"

#include <atomic>
#include <string>
#include <vector>

namespace benoit::core {

// x' = a x + b y + e,  y' = c x + d y + f   (Barnsley's letters)
struct Map {
    double a = 0.5, b = 0.0, c = 0.0, d = 0.5, e = 0.0, f = 0.0;
    bool operator==(const Map&) const = default;
    double det() const { return a * d - b * c; }
};

struct Ifs {
    enum class Colour { Photo, Maps };
    std::vector<Map> maps;
    double frame_h = 1.0;          // the frame: 1 wide, frame_h high, centred on 0
    Colour colour  = Colour::Photo;
    bool operator==(const Ifs&) const = default;
};

inline constexpr std::size_t kMaxMaps = 32;
inline constexpr double kMinFrameH = 0.05, kMaxFrameH = 20.0;

// The chance of picking each map: |det| over the total, with every map given
// at least kMinWeight of the total (a flat map has det 0 and would vanish).
inline constexpr double kMinWeight = 0.01;
std::vector<double> ifs_weights(const Ifs& s);

// Contractive enough to draw: every map shrinks (its largest stretch < 1).
// A map that does not would fling the points to infinity.
double map_stretch(const Map& m);   // the largest singular value
bool   ifs_ok(const Ifs& s);

// The attractor's bounding box, estimated by the chaos game (n points).
struct Box { double x0 = 0, y0 = 0, x1 = 0, y1 = 0; };
Box ifs_bounds(const Ifs& s, int n = 20000);

// The built-ins, by name, fitted into a frame frame_h high: "Fern", "Tree",
// "Sierpinski", and "Quarters" (four quarter-size copies: they tile the frame
// exactly, so its attractor IS the photo -- the place to start a collage by
// hand). Unknown -> Fern.
const std::vector<std::string>& ifs_presets();
Ifs ifs_preset(const std::string& name, double frame_h);

// A map moved into another frame height (the photo changed): the same place
// relative to the frame.
Map  reframed(const Map& m, double from_h, double to_h);
Ifs  reframed(Ifs s, double to_h);
// "Add map": a half-size copy in the middle of the frame.
Map  new_map(const Ifs& s);
// The map's corners: where it sends the frame's corners (top-left, top-right,
// bottom-right, bottom-left) -- what the collage editor draws.
struct Quad { double x[4], y[4]; };
Quad map_quad(const Map& m, double frame_h);

// s006 ship 2 -- the collage editor's moves, all about the copy's own centre
// (where the map sends the frame's centre: (e, f)), pure so they are tested.
Map moved(Map m, double dx, double dy);
Map scaled(Map m, double k);           // the copy k times bigger (or smaller)
Map turned(Map m, double radians);     // the copy turned, anticlockwise
Map flipped(Map m);                    // the copy mirrored left-right, in place
double map_angle(const Map& m);        // the direction of the copy's x axis

// The chaos game into an RGB24 image, w x h, for the view's framing (centre
// cx, cy and span, exactly as the escape-time renderer). `photo` colours it
// when the IFS says Photo and one is given. `step` > 1 renders a coarse
// preview (one cell per step x step block). Returns false if cancelled.
struct ChaosOptions {
    int                      threads = 0;
    int                      step    = 1;
    const std::atomic<bool>* cancel  = nullptr;
    const Image*             photo   = nullptr;
    double                   hits_per_pixel = 24;   // full quality; the preview uses fewer
};
bool chaos_game(const Ifs& s, const Palette& pal, double cx, double cy, double span,
                int w, int h, Image& out, const ChaosOptions& opt = {});

}  // namespace benoit::core
