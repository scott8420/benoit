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
#include <string>
#include <vector>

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
    // s011: SMOOTHING. Each pixel is the average of ss x ss samples (the tile
    // rendered ss times bigger, the blend laid over it there, then box-
    // averaged down). Without it a fractal's edge -- detail finer than a
    // pixel -- is one sample per pixel that lands differently every frame of
    // a flight: grain that shimmers. 1 = off.
    int supersample = 1;
    // Done so far, 0..1 (called from the exporting thread).
    std::function<void(double)> progress;
};

inline constexpr int kMaxSupersample = 4;

// Is this size allowed for this view? ("" = yes, else why not.) The IFS is
// rendered in one piece at ss x the size, so its limit counts the samples.
std::string export_refusal(const View& v, int w, int h, int supersample = 1);

// s011: one iteration count for a whole flight -- the deepest key's
// automatic count (or the fixed count). Per-frame counts rise with the zoom
// in steps, and each step flips the points near the edge between "inside"
// and "escaped": black specks that blink. Returns v with it fixed.
View flight_steady(const View& v);

// Box-average `big` (w*ss x h*ss) down to w x h.
Image downsampled(const Image& big, int ss);

// The view a tile of a w x h picture shows: same pixel grid, iterations fixed.
View tile_view(const View& v, int w, int h, int x0, int y0, int tw, int th);

// Render; each finished piece goes to sink(x0, y0, piece) in no fixed order.
// Returns false if cancelled (or refused).
bool export_tiles(const View& v, const ExportOptions& opt,
                  const std::function<void(int x0, int y0, const Image& piece)>& sink);
// The same into one image (tests, small exports).
bool export_image(const View& v, const ExportOptions& opt, Image& out);

// s012: how ffmpeg encodes a flight. The arguments after the input: codec,
// quality, yuv420p (plays everywhere), and +faststart for MP4 (the index at
// the front, so it starts playing before it is all downloaded). libx264:
// preset slow, CRF 28 / 24 / 20 for quality 0 small / 1 balanced / 2 high;
// libopenh264 has no CRF, so a bitrate from the size and the quality.
enum class VideoQuality { Small = 0, Balanced = 1, High = 2 };
std::vector<std::string> video_encode_args(const std::string& encoder, int w, int h, int fps,
                                           VideoQuality q = VideoQuality::Balanced);
bool is_h264(const std::string& encoder);
// A rough size of the file, for the dialog (fractal flights are busy video).
double video_megabytes(const std::string& encoder, int w, int h, int fps, double seconds,
                       VideoQuality q = VideoQuality::Balanced);

}  // namespace benoit::core
