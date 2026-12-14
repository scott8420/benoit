#include "core/Render.hpp"
#include "core/Pifs.hpp"
#include "core/Space.hpp"

#include <algorithm>
#include <cmath>
#include <thread>

namespace benoit::core {

Rgb colour_at(const View& v, const Palette& pal, double x, double y, int iters, const Image* photo) {
    if (v.family == Family::Space) return space_sample(v, x, y, v.span / 600.0);   // s017: a point of the sky (the flight's interest)
    if (v.family == Family::Ifs || v.family == Family::Decode || v.family == Family::Landscape) return pal.inside;   // no per-point colour: see render()
    if (v.trap.on && photo && !photo->empty() && v.family != Family::Newton) {
        const TrapHit t = escape_trapped(v.family, x, y, v.jr, v.ji, iters, v.trap,
                                         static_cast<double>(photo->h) / photo->w);
        return t.hit ? sample(*photo, t.u, t.v) : pal.shade(t.mu);
    }
    if (v.family == Family::Newton) {
        int root = 0;
        const double n = newton(x, y, iters, root);
        if (n < 0) return pal.inside;
        const Rgb base = pal.at(root / 3.0 + 0.1);
        const double k = std::clamp(1.0 - 0.045 * n, 0.2, 1.0);
        return {static_cast<std::uint8_t>(std::lround(base.r * k)),
                static_cast<std::uint8_t>(std::lround(base.g * k)),
                static_cast<std::uint8_t>(std::lround(base.b * k))};
    }
    return pal.shade(escape(v.family, x, y, v.jr, v.ji, iters));
}

bool render_decode(const View& v, int w, int h, Image& out, const RenderOptions& opt) {
    const int step = std::max(opt.step, 1);
    const int sw = (w + step - 1) / step, sh = (h + step - 1) / step;
    const std::uint32_t bg = pack(v.palette.inside);
    out.w = w; out.h = h;
    out.px.assign(static_cast<std::size_t>(w) * h, bg);
    if (!opt.photo || opt.photo->empty()) return true;   // nothing to decode: the readout says so
    auto code = pifs_code_cached(*opt.photo, v.decode.block, opt.cancel);
    if (!code) return false;
    if (code->empty()) return true;
    // The frame in sample pixels: k per plane unit. Up to the cap it is
    // decoded whole at that size; past it, at the cap, and each pixel is
    // refined through `levels` doublings of the code's maps (pifs_refine).
    const double k = sh / v.span;
    const double fh = v.ifs.frame_h;
    const double cap = std::min(1.0, kMaxDecodeSide / std::max(k, k * fh));
    const int dw = std::max(8, static_cast<int>(std::lround(k * cap)));
    const int dh = std::max(8, static_cast<int>(std::lround(k * fh * cap)));
    auto img = pifs_decode_cached(code, dw, dh, v.decode.iterations, opt.cancel);
    if (!img) return false;
    // Zero steps is the grey the decode starts from, at any zoom.
    const int levels = cap < 1.0 && v.decode.iterations > 0
        ? std::min(kMaxDecodeLevels, static_cast<int>(std::ceil(std::log2(1.0 / cap))))
        : 0;
    std::vector<std::uint32_t> small(static_cast<std::size_t>(sw) * sh, bg);
    std::atomic<bool> stopped{false};
    const auto row = [&](int y) {
        for (int x = 0; x < sw; ++x) {
            const Pt p = to_plane(v, x + 0.5, y + 0.5, sw, sh);
            const double u = p.x + 0.5, t = 0.5 - p.y / fh;
            if (u < 0 || u >= 1 || t < 0 || t >= 1) continue;
            small[static_cast<std::size_t>(y) * sw + x] =
                levels > 0 ? pack(pifs_refine(*code, *img, u * code->w, t * code->h, levels))
                           : img->at(std::min(img->w - 1, static_cast<int>(u * img->w)),
                                     std::min(img->h - 1, static_cast<int>(t * img->h)));
        }
    };
    const int n = std::clamp(opt.threads > 0 ? opt.threads : static_cast<int>(std::thread::hardware_concurrency()), 1, std::max(sh, 1));
    {
        std::vector<std::jthread> pool;
        for (int t = 0; t < n; ++t)
            pool.emplace_back([&, t] {
                for (int y = t; y < sh; y += n) {
                    if (opt.cancel && opt.cancel->load(std::memory_order_relaxed)) { stopped = true; return; }
                    row(y);
                }
            });
    }
    if (stopped) return false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out.px[static_cast<std::size_t>(y) * w + x] = small[static_cast<std::size_t>(y / step) * sw + x / step];
    return true;
}

bool render(const View& v, int w, int h, Image& out, const RenderOptions& opt) {
    w = std::max(w, 1);
    h = std::max(h, 1);
    out.w = w;
    out.h = h;
    out.px.assign(static_cast<std::size_t>(w) * h, 0);

    // s006: the IFS is not drawn point by point but by the chaos game.
    if (v.family == Family::Ifs) {
        ChaosOptions co;
        co.threads = opt.threads;
        co.step    = opt.step;
        co.cancel  = opt.cancel;
        co.photo   = opt.photo;
        co.hits_per_pixel = opt.step > 1 ? 6 : 24;
        return chaos_game(v.ifs, v.palette, v.cx, v.cy, v.span, w, h, out, co);
    }

    // s007: the photo's fractal code, decoded at the size the view shows its
    // frame (so zooming in decodes bigger -- invented detail), then cropped.
    if (v.family == Family::Decode) return render_decode(v, w, h, out, opt);

    // s013: a world seen through a camera (core/Land).
    if (v.family == Family::Landscape) {
        LandRenderOptions lo;
        lo.threads = opt.threads; lo.step = opt.step; lo.cancel = opt.cancel; lo.photo = opt.photo;
        return render_land(v, w, h, 0, 0, w, h, out, lo);
    }

    // s017: a sky -- nebulas and stars (core/Space).
    if (v.family == Family::Space) {
        SpaceRenderOptions so;
        so.threads = opt.threads; so.step = opt.step; so.cancel = opt.cancel; so.rows_done = opt.rows_done;
        return render_space(v, w, h, 0, 0, w, h, out, so);
    }

    const Palette& pal = v.palette;
    const int iters = v.iterations();
    const int step = std::max(opt.step, 1);
    const int rows = (h + step - 1) / step;   // sample rows
    int n = opt.threads > 0 ? opt.threads : static_cast<int>(std::thread::hardware_concurrency());
    n = std::clamp(n, 1, std::max(rows, 1));

    std::atomic<bool> stopped{false};
    const auto work = [&](int k) {
        for (int r = k; r < rows; r += n) {
            if (opt.cancel && opt.cancel->load(std::memory_order_relaxed)) { stopped = true; return; }
            const int y0 = r * step;
            const int y1 = std::min(y0 + step, h);
            // Sample at the block's centre so a preview lines up with the full image.
            const double sy = y0 + 0.5 * (y1 - y0);
            for (int x0 = 0; x0 < w; x0 += step) {
                const int x1 = std::min(x0 + step, w);
                const double sx = x0 + 0.5 * (x1 - x0);
                const Pt p = to_plane(v, sx, sy, w, h);
                const std::uint32_t c = pack(colour_at(v, pal, p.x, p.y, iters, opt.photo));
                for (int y = y0; y < y1; ++y)
                    std::fill_n(out.px.begin() + static_cast<std::ptrdiff_t>(y) * w + x0, x1 - x0, c);
            }
            if (opt.rows_done) opt.rows_done->fetch_add(1, std::memory_order_relaxed);
        }
    };

    if (n == 1) {
        work(0);
    } else {
        std::vector<std::jthread> pool;
        pool.reserve(static_cast<std::size_t>(n));
        for (int k = 0; k < n; ++k) pool.emplace_back(work, k);
    }   // jthreads join here
    return !stopped;
}

}  // namespace benoit::core
