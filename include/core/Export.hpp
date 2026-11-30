#pragma once
// core::Export -- s009: the FINAL RENDER. The view at any size, off the UI
// thread, with progress and cancel, the blend laid over it.
//
// Tiles. The escape-time families and the decode are point-wise, so the
// picture is cut into tiles (kExportTile square) and each is rendered as a
// view of its own: the tile's centre, the same plane units per pixel (so the
// pixel grid is the big picture's, exactly), and the ITERATIONS FIXED at the
// big view's count -- a tile has a smaller span, and automatic iterations
// would otherwise rise tile by tile and leave seams. Each tile goes to a
// sink as soon as it is done (the window copies it into the file's pixels),
// so nothing holds the picture twice.
//
// The IFS is not point-wise: the chaos game's brightness is normalised over
// the whole picture, so it is rendered in one piece (still cancellable).
//
// The blend (s008): with the view's blend on and the photo given, each tile
// gets the photo layer (blend_layer) composited over it -- the same layer the
// window draws, at the export's resolution.
#include "core/Blend.hpp"
#include "core/Image.hpp"
#include "core/View.hpp"

#include <atomic>
#include <functional>

namespace benoit::core {

inline constexpr int kExportTile = 512;
inline constexpr int kMaxExportSide = 16384;
inline constexpr long long kMaxExportPixels = 100'000'000;   // ~10000 x 10000
inline constexpr long long kMaxIfsExportPixels = 40'000'000; // one piece: the chaos game's buffers

struct ExportOptions {
    int  w = 1920, h = 1080;
    int  threads = 0;
    const std::atomic<bool>* cancel = nullptr;
    const Image*     photo = nullptr;   // the trap's / frame's photo, if loaded
    const BlendMask* mask  = nullptr;   // the blend's mask (needed when v.blend.on)
    // Done so far, 0..1 (called from the exporting thread).
    std::function<void(double)> progress;
};

// Is this size allowed for this view? ("" = yes, else why not.)
std::string export_refusal(const View& v, int w, int h);

// The view a tile of a w x h picture shows: same pixel grid, iterations fixed.
View tile_view(const View& v, int w, int h, int x0, int y0, int tw, int th);

// Render; each finished piece goes to sink(x0, y0, piece) in no fixed order.
// Returns false if cancelled (or refused).
bool export_tiles(const View& v, const ExportOptions& opt,
                  const std::function<void(int x0, int y0, const Image& piece)>& sink);
// The same into one image (tests, small exports).
bool export_image(const View& v, const ExportOptions& opt, Image& out);

}  // namespace benoit::core
