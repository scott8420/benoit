#pragma once
// core::Pifs -- s007, the third way to fractalize a photo: FRACTAL DECODE.
//
// A partitioned IFS (Jacquin, 1990; "fractal image compression"). Cut the
// photo into small RANGE blocks (block x block pixels). For each one, search
// the same photo for a DOMAIN block twice as big that, shrunk by half, turned
// or mirrored (8 ways), and given a contrast s and a brightness o, looks most
// like it. The list of those choices is the CODE -- and it no longer holds a
// single pixel of the photo.
//
// DECODE: start from plain grey, and replace every range block with its
// domain block (from the previous picture) shrunk, turned, s*x + o. Every
// step shrinks, so -- Banach's fixed point theorem -- it converges, from ANY
// start, to one picture: the photo rebuilt from its own self-similar pieces.
// And the code has no size: decode it at 4x and the photo's edges grow new,
// invented detail -- the eerie, painterly texture.
//
// Colour: the search runs on brightness; each colour channel then gets its
// own s and o for the same domain and turn.
#include "core/Image.hpp"
#include "core/Palette.hpp"   // Rgb

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace benoit::core {

inline constexpr int kEncodeSide = 256;   // the photo is encoded at <= this, longest side
inline constexpr double kMaxContrast = 0.95;   // |s| < 1 keeps every step a contraction

struct PifsBlock {
    std::uint16_t dx = 0, dy = 0;   // domain's top-left, encode pixels
    std::uint8_t  turn = 0;         // 0..7: the 8 symmetries of the square
    float         s[3] = {0, 0, 0}; // contrast per channel (R, G, B)
    float         o[3] = {0, 0, 0}; // brightness per channel, 0..255 units
};

struct PifsCode {
    int w = 0, h = 0;               // the encoded size (a multiple of block)
    int block = 8;                  // range block side
    std::vector<PifsBlock> blocks;  // row-major, (w / block) x (h / block)
    bool empty() const { return blocks.empty(); }
};

// Encode `photo` (downscaled to <= kEncodeSide, cropped to whole blocks).
// block: 4 (fine), 8, 16 (coarse). Threaded; cancellable (returns an empty code).
PifsCode pifs_encode(const Image& photo, int block, int threads = 0,
                     const std::atomic<bool>* cancel = nullptr);

// Decode at out_w x out_h (any size; the code's aspect is the caller's job),
// `iterations` steps from flat grey. Returns false if cancelled.
bool pifs_decode(const PifsCode& code, int out_w, int out_h, int iterations, Image& out,
                 int threads = 0, const std::atomic<bool>* cancel = nullptr);

// The same, cached: an encode per (photo pixels, block), a decode per (code,
// size, iterations). The renderer asks for these every frame of a zoom.
std::shared_ptr<const PifsCode> pifs_code_cached(const Image& photo, int block,
                                                 const std::atomic<bool>* cancel = nullptr);
std::shared_ptr<const Image> pifs_decode_cached(const std::shared_ptr<const PifsCode>& code,
                                                int out_w, int out_h, int iterations,
                                                const std::atomic<bool>* cancel = nullptr);

// Past the size it is worth decoding whole, zoom uses the code's own maps:
// the point (ex, ey) (encode pixels) at `levels` doublings of `base`'s
// resolution is s * (that block's domain point, one doubling less) + o, down
// to `base`, which is sampled. Each doubling halves every edge's width, so
// the detail stays sharp and new at any zoom, and costs `levels` steps a pixel.
Rgb pifs_refine(const PifsCode& code, const Image& base, double ex, double ey, int levels);

// Mean absolute difference per channel, 0..255 (for the selftest and the readout).
double image_difference(const Image& a, const Image& b);
// `photo` resized to w x h (box filter down, bilinear up) -- what the code is compared with.
Image resized(const Image& photo, int w, int h);

}  // namespace benoit::core
