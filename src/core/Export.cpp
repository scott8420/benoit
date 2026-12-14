#include "core/Export.hpp"
#include "core/Render.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <mutex>
#include <string>

namespace benoit::core {

std::string export_refusal(const View& v, int w, int h, int supersample) {
    if (w < 1 || h < 1) return "the size must be at least 1 x 1";
    if (w > kMaxExportSide || h > kMaxExportSide)
        return std::format("at most {} pixels on a side", kMaxExportSide);
    const long long n = static_cast<long long>(w) * h;
    const long long ss = std::clamp(supersample, 1, kMaxSupersample);
    if (v.family == Family::Ifs && n * ss * ss > kMaxIfsExportPixels && ss > 1)
        return std::format("the IFS is drawn in one piece: at most {} megapixels of samples (less smoothing, or smaller)",
                           kMaxIfsExportPixels / 1'000'000);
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

View flight_steady(const View& v) {
    View out = v;
    if (!v.auto_iter) return out;
    double deepest = v.span;
    for (const auto& k : v.track.keys) deepest = std::min(deepest, k.span);
    out.max_iter = auto_iterations(deepest);
    out.auto_iter = false;
    return out;
}

Image downsampled(const Image& big, int ss) {
    Image out;
    if (ss <= 1) return big;
    out.w = big.w / ss; out.h = big.h / ss;
    out.px.resize(static_cast<std::size_t>(out.w) * out.h);
    const int n = ss * ss;
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            unsigned r = 0, g = 0, b = 0;
            for (int j = 0; j < ss; ++j) {
                const std::uint32_t* row = big.px.data() + static_cast<std::size_t>(y * ss + j) * big.w + x * ss;
                for (int i = 0; i < ss; ++i) { r += (row[i] >> 16) & 255; g += (row[i] >> 8) & 255; b += row[i] & 255; }
            }
            out.px[static_cast<std::size_t>(y) * out.w + x] =
                ((r + n / 2) / n) << 16 | ((g + n / 2) / n) << 8 | ((b + n / 2) / n);
        }
    return out;
}

bool export_tiles(const View& v, const ExportOptions& opt,
                  const std::function<void(int, int, const Image&)>& sink) {
    const int ss = std::clamp(opt.supersample, 1, kMaxSupersample);
    if (!export_refusal(v, opt.w, opt.h, ss).empty()) return false;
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
        if (!render(v, opt.w * ss, opt.h * ss, img, ro) || cancelled()) return false;
        finish(v, img);
        sink(0, 0, downsampled(img, ss));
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
            // The tile's samples: the same tile of a picture ss times bigger.
            Image piece;
            if (v.family == Family::Landscape) {
                // s013: a camera, not a plane -- the same frame, only part of it.
                LandRenderOptions lo;
                lo.threads = opt.threads; lo.cancel = opt.cancel; lo.photo = opt.photo;
                if (!render_land(v, opt.w * ss, opt.h * ss, x0 * ss, y0 * ss, tw * ss, th * ss, piece, lo)) return false;
                sink(x0, y0, downsampled(piece, ss));
                ++done;
                if (opt.progress) opt.progress(static_cast<double>(done) / total);
                continue;
            }
            if (v.family == Family::Space) {
                // s017: one frame, tiled (the zoom detail is the frame's, not the tile's).
                SpaceRenderOptions so;
                so.threads = opt.threads; so.cancel = opt.cancel; so.supersample = ss;
                if (!render_space(v, opt.w * ss, opt.h * ss, x0 * ss, y0 * ss, tw * ss, th * ss, piece, so)) return false;
                sink(x0, y0, downsampled(piece, ss));
                ++done;
                if (opt.progress) opt.progress(static_cast<double>(done) / total);
                continue;
            }
            const View tv = tile_view(v, opt.w * ss, opt.h * ss, x0 * ss, y0 * ss, tw * ss, th * ss);
            if (!render(tv, tw * ss, th * ss, piece, ro)) return false;
            finish(tv, piece);
            sink(x0, y0, downsampled(piece, ss));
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

namespace {
// Bits a pixel a frame that x264 (preset slow) spends on a 3 x 3 smoothed
// fractal flight at CRF 28 / 24 / 20 -- measured in s012 on a 990 x 624
// flight and on 1080p dives (busy filaments cost bits; a flat view far less).
constexpr double kBitsPerPixel[] = {0.12, 0.25, 0.40};
constexpr const char* kCrf[] = {"28", "24", "20"};
long bitrate_kbps(int w, int h, int fps, VideoQuality q) {
    return std::lround(kBitsPerPixel[static_cast<int>(q)] * w * h * fps / 1000.0);
}
}  // namespace

bool is_h264(const std::string& e) { return e == "libx264" || e == "libopenh264"; }

std::vector<std::string> video_encode_args(const std::string& e, int w, int h, int fps, VideoQuality q) {
    q = static_cast<VideoQuality>(std::clamp(static_cast<int>(q), 0, 2));
    std::vector<std::string> a{"-c:v", e};
    if (e == "libx264")
        a.insert(a.end(), {"-preset", "slow", "-crf", kCrf[static_cast<int>(q)], "-profile:v", "high"});
    else if (e == "libopenh264") {
        const std::string b = std::to_string(bitrate_kbps(w, h, fps, q)) + "k";
        a.insert(a.end(), {"-b:v", b, "-maxrate", b});
    } else if (e == "libvpx-vp9")
        a.insert(a.end(), {"-crf", q == VideoQuality::Small ? "38" : q == VideoQuality::High ? "28" : "33",
                           "-b:v", "0", "-row-mt", "1"});
    else
        a.insert(a.end(), {"-q:v", q == VideoQuality::Small ? "8" : q == VideoQuality::High ? "3" : "5"});
    a.insert(a.end(), {"-pix_fmt", "yuv420p"});
    if (e != "libvpx-vp9") a.insert(a.end(), {"-movflags", "+faststart"});
    return a;
}

double video_megabytes(const std::string& e, int w, int h, int fps, double seconds, VideoQuality q) {
    q = static_cast<VideoQuality>(std::clamp(static_cast<int>(q), 0, 2));
    const double k = e == "mpeg4" ? 3.0 : e == "libvpx-vp9" ? 0.8 : 1.0;
    return k * bitrate_kbps(w, h, fps, q) * 1000.0 * seconds / 8e6;
}

}  // namespace benoit::core
