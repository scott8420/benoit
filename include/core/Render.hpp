#pragma once
// core::Render -- the CPU renderer: a View + a palette -> an RGB24 image.
// GTK-free; threaded; cancellable. It is the reference the s003 GPU shader is
// checked against, and the final-render path in s009 (tiled for poster sizes).
//
// The image is packed 0x00RRGGBB per pixel, row-major, stride = w -- exactly
// Cairo's RGB24 layout, so the window paints it without a copy-convert.
//
// Threads take ROWS interleaved (thread k does rows k, k+n, k+2n...), so the
// expensive rows near the set are spread across every core instead of piling
// onto whoever drew the middle band.
//
// `step` > 1 renders a coarse preview: one sample per step x step block,
// filled into the block. The explorer draws step 4 first (1/16 the work) so a
// pan or zoom answers at once, then the full image replaces it.
#include "core/Image.hpp"
#include "core/Palette.hpp"
#include "core/Trap.hpp"
#include "core/View.hpp"

#include <atomic>
#include <cstdint>
#include <vector>

namespace benoit::core {


struct RenderOptions {
    int                      threads = 0;        // 0 = hardware concurrency
    int                      step    = 1;        // 1 = full; >1 = coarse preview
    const std::atomic<bool>* cancel  = nullptr;  // polled once per row
    const Image*             photo   = nullptr;  // s005: the trap's photo (v.trap.photo), if loaded
    // s019: if given, one count per sample row finished (of ceil(h / step)),
    // so a window can show how far a slow picture has got. Point-by-point
    // families and the sky report; the others leave it alone.
    std::atomic<int>*        rows_done = nullptr;
};

// The colour of one point -- the one place a family's result becomes a
// colour, shared by every CPU path. Escape-time families: the palette's
// shade of the smooth count. Newton: the palette at root/3 (three colours a
// third of the loop apart), darkened by how long the point took to land.
// The GPU shader (GpuView.cpp) mirrors this.
// s005: with the orbit trap on and its photo given, an escape-time point
// whose orbit lands in the photo takes the photo's colour there (first hit);
// one that never lands keeps the palette's colour.
Rgb colour_at(const View& v, const Palette& pal, double x, double y, int iters,
              const Image* photo = nullptr);

// Render `v` at w x h into `out` (resized). Returns false if cancelled -- the
// image is then partial and should be thrown away.
bool render(const View& v, int w, int h, Image& out, const RenderOptions& opt = {});
// s007: render() for Family::Decode. The decode is never bigger than this on
// its longest side; deeper zooms refine it with the code's own maps
// (pifs_refine), one doubling per level, so the detail never blurs.
inline constexpr double kMaxDecodeSide = 1024;
inline constexpr int kMaxDecodeLevels = 40;
bool render_decode(const View& v, int w, int h, Image& out, const RenderOptions& opt = {});

}  // namespace benoit::core
