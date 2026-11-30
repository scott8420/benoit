#include "core/Render.hpp"

#include <algorithm>
#include <thread>

namespace benoit::core {

bool render(const View& v, int w, int h, Image& out, const RenderOptions& opt) {
    w = std::max(w, 1);
    h = std::max(h, 1);
    out.w = w;
    out.h = h;
    out.px.assign(static_cast<std::size_t>(w) * h, 0);

    const Palette& pal = palette_named(v.palette);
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
                const double mu = escape(v.family, p.x, p.y, v.jr, v.ji, iters);
                const std::uint32_t c = pack(pal.shade(mu, 1.0));
                for (int y = y0; y < y1; ++y)
                    std::fill_n(out.px.begin() + static_cast<std::ptrdiff_t>(y) * w + x0, x1 - x0, c);
            }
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
