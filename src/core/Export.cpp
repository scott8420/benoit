#include "core/Export.hpp"
#include "core/Render.hpp"

#include <algorithm>
#include <format>
#include <mutex>
#include <string>

namespace benoit::core {

std::string export_refusal(const View& v, int w, int h) {
    if (w < 1 || h < 1) return "the size must be at least 1 x 1";
    if (w > kMaxExportSide || h > kMaxExportSide)
        return std::format("at most {} pixels on a side", kMaxExportSide);
    const long long n = static_cast<long long>(w) * h;
    if (v.family == Family::Ifs && n > kMaxIfsExportPixels)
        return std::format("the IFS is drawn in one piece: at most {} megapixels", kMaxIfsExportPixels / 1'000'000);
    if (n > kMaxExportPixels) return std::format("at most {} megapixels", kMaxExportPixels / 1'000'000);
    return {};
}

View tile_view(const View& v, int w, int h, int x0, int y0, int tw, int th) {
    View t = v;
    const double k = v.span / h;   // plane units per pixel, the big picture's
    t.cx = v.cx + (x0 + 0.5 * tw - 0.5 * w) * k;
    t.cy = v.cy - (y0 + 0.5 * th - 0.5 * h) * k;
    t.span = k * th;
    t.max_iter = v.iterations();
    t.auto_iter = false;
    return t;
}

bool export_tiles(const View& v, const ExportOptions& opt,
                  const std::function<void(int, int, const Image&)>& sink) {
    if (!export_refusal(v, opt.w, opt.h).empty()) return false;
    const bool blend = v.blend.on && opt.photo && !opt.photo->empty() && opt.mask && !opt.mask->empty();
    const auto cancelled = [&] { return opt.cancel && opt.cancel->load(std::memory_order_relaxed); };
    const auto finish = [&](const View& tv, Image& piece) {
        if (blend) {
            Image layer;
            blend_layer(tv, piece.w, piece.h, *opt.photo, *opt.mask, layer, opt.threads);
            composite(piece, layer);
        }
    };
    RenderOptions ro;
    ro.threads = opt.threads;
    ro.cancel  = opt.cancel;
    ro.photo   = opt.photo;

    if (v.family == Family::Ifs) {   // one piece
        if (opt.progress) opt.progress(0.0);
        Image img;
        if (!render(v, opt.w, opt.h, img, ro) || cancelled()) return false;
        finish(v, img);
        sink(0, 0, img);
        if (opt.progress) opt.progress(1.0);
        return true;
    }
    const int nx = (opt.w + kExportTile - 1) / kExportTile, ny = (opt.h + kExportTile - 1) / kExportTile;
    const int total = nx * ny;
    int done = 0;
    if (opt.progress) opt.progress(0.0);
    // Tiles one after another, each threaded by rows inside render().
    for (int ty = 0; ty < ny; ++ty)
        for (int tx = 0; tx < nx; ++tx) {
            if (cancelled()) return false;
            const int x0 = tx * kExportTile, y0 = ty * kExportTile;
            const int tw = std::min(kExportTile, opt.w - x0), th = std::min(kExportTile, opt.h - y0);
            const View tv = tile_view(v, opt.w, opt.h, x0, y0, tw, th);
            Image piece;
            if (!render(tv, tw, th, piece, ro)) return false;
            finish(tv, piece);
            sink(x0, y0, piece);
            ++done;
            if (opt.progress) opt.progress(static_cast<double>(done) / total);
        }
    return true;
}

bool export_image(const View& v, const ExportOptions& opt, Image& out) {
    out.w = opt.w; out.h = opt.h;
    out.px.assign(static_cast<std::size_t>(std::max(opt.w, 0)) * std::max(opt.h, 0), 0);
    return export_tiles(v, opt, [&](int x0, int y0, const Image& p) {
        for (int y = 0; y < p.h; ++y)
            std::copy_n(p.px.begin() + static_cast<std::ptrdiff_t>(y) * p.w, p.w,
                        out.px.begin() + static_cast<std::ptrdiff_t>(y0 + y) * out.w + x0);
    });
}

}  // namespace benoit::core
