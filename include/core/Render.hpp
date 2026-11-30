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
#include "core/Palette.hpp"
#include "core/View.hpp"

#include <atomic>
#include <cstdint>
#include <vector>

namespace benoit::core {

struct Image {
    int                        w = 0, h = 0;
    std::vector<std::uint32_t> px;   // w * h, 0x00RRGGBB
    std::uint32_t at(int x, int y) const { return px[static_cast<std::size_t>(y) * w + x]; }
};

struct RenderOptions {
    int                      threads = 0;        // 0 = hardware concurrency
    int                      step    = 1;        // 1 = full; >1 = coarse preview
    const std::atomic<bool>* cancel  = nullptr;  // polled once per row
};

// The colour of one point -- the one place a family's result becomes a
// colour, shared by every CPU path. Escape-time families: the palette's
// shade of the smooth count. Newton: the palette at root/3 (three colours a
// third of the loop apart), darkened by how long the point took to land.
// The GPU shader (GpuView.cpp) mirrors this.
Rgb colour_at(const View& v, const Palette& pal, double x, double y, int iters);

// Render `v` at w x h into `out` (resized). Returns false if cancelled -- the
// image is then partial and should be thrown away.
bool render(const View& v, int w, int h, Image& out, const RenderOptions& opt = {});

}  // namespace benoit::core
