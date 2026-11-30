#include "core/Ifs.hpp"
#include "core/Trap.hpp"   // sample()

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <thread>

namespace benoit::core {

namespace {
// splitmix64 -> a fast, seedable generator; no <random> state to drag along.
struct Rng {
    std::uint64_t s;
    std::uint64_t next() {
        std::uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double unit() { return (next() >> 11) * (1.0 / 9007199254740992.0); }   // [0, 1)
};

// Pick map i with probability w[i]: cumulative table + a short scan (<= 32).
int pick(const std::vector<double>& cum, double r) {
    int i = 0;
    const int n = static_cast<int>(cum.size());
    while (i < n - 1 && r >= cum[i]) ++i;
    return i;
}

Map conj_fit(const Map& m, double s, double pcx, double pcy) {
    // T(p) = s (p - pc): M' = T M T^-1 keeps the linear part, moves the shift.
    Map r = m;
    r.e = s * (m.a * pcx + m.b * pcy + m.e - pcx);
    r.f = s * (m.c * pcx + m.d * pcy + m.f - pcy);
    return r;
}

Ifs fitted(std::vector<Map> native, double frame_h) {
    Ifs s;
    s.maps = std::move(native);
    s.frame_h = frame_h;
    const Box b = ifs_bounds(s, 40000);
    const double bw = std::max(b.x1 - b.x0, 1e-9), bh = std::max(b.y1 - b.y0, 1e-9);
    const double k = 0.92 * std::min(1.0 / bw, frame_h / bh);
    for (auto& m : s.maps) m = conj_fit(m, k, 0.5 * (b.x0 + b.x1), 0.5 * (b.y0 + b.y1));
    return s;
}
}  // namespace

std::vector<double> ifs_weights(const Ifs& s) {
    std::vector<double> w;
    double total = 0;
    for (const auto& m : s.maps) { w.push_back(std::fabs(m.det())); total += w.back(); }
    if (w.empty()) return w;
    if (total <= 0) { std::fill(w.begin(), w.end(), 1.0); total = static_cast<double>(w.size()); }
    double sum = 0;
    for (auto& x : w) { x = std::max(x, kMinWeight * total); sum += x; }
    for (auto& x : w) x /= sum;
    return w;
}

double map_stretch(const Map& m) {
    // Largest singular value of [[a b][c d]].
    const double p = m.a * m.a + m.b * m.b + m.c * m.c + m.d * m.d;
    const double q = m.det();
    return std::sqrt(0.5 * (p + std::sqrt(std::max(0.0, p * p - 4 * q * q))));
}

bool ifs_ok(const Ifs& s) {
    if (s.maps.empty() || s.maps.size() > kMaxMaps) return false;
    for (const auto& m : s.maps)
        if (!(map_stretch(m) < 1.0)) return false;
    return true;
}

Box ifs_bounds(const Ifs& s, int n) {
    Box b;
    if (s.maps.empty()) return b;
    const auto w = ifs_weights(s);
    std::vector<double> cum(w.size());
    double acc = 0;
    for (std::size_t i = 0; i < w.size(); ++i) cum[i] = (acc += w[i]);
    Rng rng{12345};
    double x = 0, y = 0;
    bool first = true;
    for (int k = 0; k < n + 50; ++k) {
        const Map& m = s.maps[pick(cum, rng.unit())];
        const double nx = m.a * x + m.b * y + m.e;
        y = m.c * x + m.d * y + m.f;
        x = nx;
        if (!std::isfinite(x) || !std::isfinite(y)) return Box{};
        if (k < 50) continue;   // settle onto the attractor first
        if (first) { b = {x, y, x, y}; first = false; }
        b.x0 = std::min(b.x0, x); b.x1 = std::max(b.x1, x);
        b.y0 = std::min(b.y0, y); b.y1 = std::max(b.y1, y);
    }
    return b;
}

const std::vector<std::string>& ifs_presets() {
    static const std::vector<std::string> all = {"Fern", "Tree", "Sierpinski", "Quarters"};
    return all;
}

Ifs ifs_preset(const std::string& name, double frame_h) {
    frame_h = std::clamp(frame_h, kMinFrameH, kMaxFrameH);
    if (name == "Tree") {
        // A trunk and four branches, each a turned, shrunk copy of the whole.
        return fitted({{0.05, 0.0, 0.0, 0.6, 0.0, 0.0},
                       {0.05, 0.0, 0.0, -0.5, 0.0, 1.0},
                       {0.46, -0.32, 0.39, 0.38, 0.0, 0.6},
                       {0.47, -0.15, 0.17, 0.42, 0.0, 1.1},
                       {0.43, 0.28, -0.25, 0.45, 0.0, 1.0},
                       {0.42, 0.26, -0.35, 0.31, 0.0, 0.7}},
                      frame_h);
    }
    if (name == "Sierpinski") {
        return fitted({{0.5, 0, 0, 0.5, 0.0, 0.0},
                       {0.5, 0, 0, 0.5, 0.5, 0.0},
                       {0.5, 0, 0, 0.5, 0.25, 0.433012701892219}},
                      frame_h);
    }
    if (name == "Quarters") {
        // Exactly the frame, in four: no fitting (it would shrink it).
        Ifs s;
        s.frame_h = frame_h;
        const double q = 0.25 * frame_h;
        s.maps = {{0.5, 0, 0, 0.5, -0.25, q}, {0.5, 0, 0, 0.5, 0.25, q},
                  {0.5, 0, 0, 0.5, -0.25, -q}, {0.5, 0, 0, 0.5, 0.25, -q}};
        return s;
    }
    // Barnsley's fern (1988): stem, the frond's copy of itself, two leaves.
    return fitted({{0.00, 0.00, 0.00, 0.16, 0.0, 0.00},
                   {0.85, 0.04, -0.04, 0.85, 0.0, 1.60},
                   {0.20, -0.26, 0.23, 0.22, 0.0, 1.60},
                   {-0.15, 0.28, 0.26, 0.24, 0.0, 0.44}},
                  frame_h);
}

Map reframed(const Map& m, double from_h, double to_h) {
    // S = diag(1, k): M' = S M S^-1.
    const double k = to_h / from_h;
    Map r = m;
    r.b = m.b / k;
    r.c = m.c * k;
    r.f = m.f * k;
    return r;
}

Ifs reframed(Ifs s, double to_h) {
    to_h = std::clamp(to_h, kMinFrameH, kMaxFrameH);
    for (auto& m : s.maps) m = reframed(m, s.frame_h, to_h);
    s.frame_h = to_h;
    return s;
}

Map new_map(const Ifs&) { return {0.5, 0.0, 0.0, 0.5, 0.0, 0.0}; }

Quad map_quad(const Map& m, double frame_h) {
    const double hx = 0.5, hy = 0.5 * frame_h;
    const double cx[4] = {-hx, hx, hx, -hx}, cy[4] = {hy, hy, -hy, -hy};
    Quad q;
    for (int i = 0; i < 4; ++i) {
        q.x[i] = m.a * cx[i] + m.b * cy[i] + m.e;
        q.y[i] = m.c * cx[i] + m.d * cy[i] + m.f;
    }
    return q;
}

Map moved(Map m, double dx, double dy) { m.e += dx; m.f += dy; return m; }

Map scaled(Map m, double k) { m.a *= k; m.b *= k; m.c *= k; m.d *= k; return m; }

Map turned(Map m, double t) {
    const double cs = std::cos(t), sn = std::sin(t);
    const Map r = m;
    m.a = cs * r.a - sn * r.c;  m.b = cs * r.b - sn * r.d;
    m.c = sn * r.a + cs * r.c;  m.d = sn * r.b + cs * r.d;
    return m;
}

Map flipped(Map m) { m.a = -m.a; m.c = -m.c; return m; }   // L * diag(-1, 1)

double map_angle(const Map& m) { return std::atan2(m.c, m.a); }

bool chaos_game(const Ifs& s, const Palette& pal, double cx, double cy, double span,
                int w, int h, Image& out, const ChaosOptions& opt) {
    w = std::max(w, 1);
    h = std::max(h, 1);
    const int step = std::max(opt.step, 1);
    const int sw = (w + step - 1) / step, sh = (h + step - 1) / step;
    const std::size_t cells = static_cast<std::size_t>(sw) * sh;

    // Per cell: hits, and the sums of their colours. Shared by every thread
    // through atomic adds -- the points land all over, so they rarely collide.
    std::vector<std::uint32_t> cnt(cells, 0), rs(cells, 0), gs(cells, 0), bs(cells, 0);

    const bool by_photo = s.colour == Ifs::Colour::Photo && opt.photo && !opt.photo->empty();
    const int nmaps = static_cast<int>(s.maps.size());
    bool stopped = false;
    if (nmaps > 0 && ifs_ok(s)) {
        const auto wts = ifs_weights(s);
        std::vector<double> cum(wts.size());
        double acc = 0;
        for (std::size_t i = 0; i < wts.size(); ++i) cum[i] = (acc += wts[i]);
        cum.back() = 1.0;
        // Colour::Maps: each map's place on the palette, 256 shades.
        std::vector<Rgb> lut(256);
        for (int i = 0; i < 256; ++i) lut[i] = pal.at(i / 256.0);

        const double k = sh / span;   // cells per plane unit
        int n = opt.threads > 0 ? opt.threads : static_cast<int>(std::thread::hardware_concurrency());
        n = std::clamp(n, 1, 64);
        // Enough hits for a smooth picture; a zoomed view gets few of the
        // attractor's points, so stop at a total budget too.
        const double target = opt.hits_per_pixel * static_cast<double>(cells) / n;
        const double budget = std::max(target * 40.0, 2e5);
        std::atomic<bool> stop{false};
        const auto work = [&](int t) {
            Rng rng{0x5eedULL * static_cast<std::uint64_t>(t + 1)};
            double x = 0, y = 0, tc = 0;
            double hits = 0;
            for (double it = 0; it < budget && hits < target; ++it) {
                if ((static_cast<std::uint64_t>(it) & 0xffff) == 0 && opt.cancel &&
                    opt.cancel->load(std::memory_order_relaxed)) { stop = true; return; }
                const int i = pick(cum, rng.unit());
                const Map& m = s.maps[i];
                const double nx = m.a * x + m.b * y + m.e;
                y = m.c * x + m.d * y + m.f;
                x = nx;
                tc = 0.5 * (tc + (nmaps > 1 ? static_cast<double>(i) / (nmaps - 1) : 0.0));
                if (it < 30) continue;   // settle onto the attractor
                const double px = (x - cx) * k + 0.5 * sw, py = (cy - y) * k + 0.5 * sh;
                if (!(px >= 0 && px < sw && py >= 0 && py < sh)) continue;
                const std::size_t at = static_cast<std::size_t>(py) * sw + static_cast<std::size_t>(px);
                Rgb c;
                if (by_photo) c = sample(*opt.photo, x + 0.5, 0.5 - y / s.frame_h);
                else          c = lut[std::min(255, static_cast<int>(tc * 256.0))];
                std::atomic_ref<std::uint32_t>(cnt[at]).fetch_add(1, std::memory_order_relaxed);
                std::atomic_ref<std::uint32_t>(rs[at]).fetch_add(c.r, std::memory_order_relaxed);
                std::atomic_ref<std::uint32_t>(gs[at]).fetch_add(c.g, std::memory_order_relaxed);
                std::atomic_ref<std::uint32_t>(bs[at]).fetch_add(c.b, std::memory_order_relaxed);
                hits += 1;
            }
        };
        if (n == 1) work(0);
        else {
            std::vector<std::jthread> pool;
            for (int t = 0; t < n; ++t) pool.emplace_back(work, t);
        }
        stopped = stop;
    }
    if (stopped) return false;

    // Strength: log of the hits against a "full" level -- the 60th percentile
    // of the lit cells, so a few very dense cells don't dim everything else.
    std::vector<std::uint32_t> lit;
    lit.reserve(cells / 4);
    for (auto c : cnt) if (c) lit.push_back(c);
    double full = 1;
    if (!lit.empty()) {
        auto nth = lit.begin() + static_cast<std::ptrdiff_t>(lit.size() * 6 / 10);
        std::nth_element(lit.begin(), nth, lit.end());
        full = std::max<double>(*nth, 1);
    }
    const double lf = std::log1p(full);
    const Rgb bg = pal.inside;
    std::vector<std::uint32_t> small(cells);
    for (std::size_t i = 0; i < cells; ++i) {
        if (!cnt[i]) { small[i] = pack(bg); continue; }
        const double a = std::min(1.0, std::log1p(cnt[i]) / lf);
        const double inv = 1.0 / cnt[i];
        const auto mix = [&](std::uint32_t sum, std::uint8_t b) {
            return static_cast<std::uint8_t>(std::lround(b + (sum * inv - b) * a));
        };
        small[i] = pack({mix(rs[i], bg.r), mix(gs[i], bg.g), mix(bs[i], bg.b)});
    }
    out.w = w;
    out.h = h;
    out.px.assign(static_cast<std::size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out.px[static_cast<std::size_t>(y) * w + x] = small[static_cast<std::size_t>(y / step) * sw + x / step];
    return true;
}

}  // namespace benoit::core
