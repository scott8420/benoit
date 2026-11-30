#include "core/Pifs.hpp"
#include "core/Trap.hpp"   // sample()

#include <algorithm>
#include <cmath>
#include <list>
#include <mutex>
#include <thread>

namespace benoit::core {

namespace {
int nthreads(int t) { return t > 0 ? t : std::max(1, static_cast<int>(std::thread::hardware_concurrency())); }

template <class F>
void parallel_rows(int rows, int threads, F&& f) {
    const int n = std::clamp(nthreads(threads), 1, std::max(rows, 1));
    if (n == 1) { for (int r = 0; r < rows; ++r) f(r); return; }
    std::vector<std::jthread> pool;
    for (int k = 0; k < n; ++k)
        pool.emplace_back([&, k] { for (int r = k; r < rows; r += n) f(r); });
}

// The 8 symmetries of a B x B square: bit 2 = transpose, bit 0 = mirror x,
// bit 1 = mirror y. Continuous version (for decode at any size) and pixel one.
inline void orient(int k, double B, double& x, double& y) {
    if (k & 4) std::swap(x, y);
    if (k & 1) x = B - x;
    if (k & 2) y = B - y;
}
inline void orient_px(int k, int B, int& x, int& y) {
    if (k & 4) std::swap(x, y);
    if (k & 1) x = B - 1 - x;
    if (k & 2) y = B - 1 - y;
}

struct Planes {
    int w = 0, h = 0;
    std::vector<float> c[3], y;   // R, G, B and luma
};
Planes planes_of(const Image& im) {
    Planes p;
    p.w = im.w; p.h = im.h;
    const std::size_t n = static_cast<std::size_t>(im.w) * im.h;
    for (auto& v : p.c) v.resize(n);
    p.y.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint32_t q = im.px[i];
        const float r = (q >> 16) & 255, g = (q >> 8) & 255, b = q & 255;
        p.c[0][i] = r; p.c[1][i] = g; p.c[2][i] = b;
        p.y[i] = 0.299f * r + 0.587f * g + 0.114f * b;
    }
    return p;
}

std::uint64_t fnv(const Image& im) {
    std::uint64_t h = 1469598103934665603ULL;
    const auto mix = [&](std::uint64_t v) { h ^= v; h *= 1099511628211ULL; };
    mix(static_cast<std::uint64_t>(im.w)); mix(static_cast<std::uint64_t>(im.h));
    for (auto p : im.px) mix(p);
    return h;
}
}  // namespace

Image resized(const Image& photo, int w, int h) {
    Image out;
    out.w = std::max(w, 1); out.h = std::max(h, 1);
    out.px.resize(static_cast<std::size_t>(out.w) * out.h);
    if (photo.empty()) return out;
    const double sx = static_cast<double>(photo.w) / out.w, sy = static_cast<double>(photo.h) / out.h;
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            if (sx <= 1.0 && sy <= 1.0) {   // growing: bilinear
                out.px[static_cast<std::size_t>(y) * out.w + x] =
                    pack(sample(photo, (x + 0.5) / out.w, (y + 0.5) / out.h));
                continue;
            }
            // shrinking: the average of the pixels under this one
            const int x0 = static_cast<int>(x * sx), x1 = std::max(x0 + 1, static_cast<int>((x + 1) * sx));
            const int y0 = static_cast<int>(y * sy), y1 = std::max(y0 + 1, static_cast<int>((y + 1) * sy));
            double r = 0, g = 0, b = 0;
            int n = 0;
            for (int yy = y0; yy < std::min(y1, photo.h); ++yy)
                for (int xx = x0; xx < std::min(x1, photo.w); ++xx) {
                    const auto q = photo.at(xx, yy);
                    r += (q >> 16) & 255; g += (q >> 8) & 255; b += q & 255; ++n;
                }
            n = std::max(n, 1);
            out.px[static_cast<std::size_t>(y) * out.w + x] =
                pack({static_cast<std::uint8_t>(std::lround(r / n)), static_cast<std::uint8_t>(std::lround(g / n)),
                      static_cast<std::uint8_t>(std::lround(b / n))});
        }
    return out;
}

Rgb pifs_refine(const PifsCode& code, const Image& base, double ex, double ey, int levels) {
    if (code.empty() || base.empty()) return {128, 128, 128};
    const int B = code.block, bw = code.w / B, bh = code.h / B;
    double S[3] = {1, 1, 1}, O[3] = {0, 0, 0};
    for (int l = 0; l < levels; ++l) {
        const int bx = std::clamp(static_cast<int>(std::floor(ex / B)), 0, bw - 1);
        const int by = std::clamp(static_cast<int>(std::floor(ey / B)), 0, bh - 1);
        const PifsBlock& b = code.blocks[static_cast<std::size_t>(by) * bw + bx];
        double u = std::clamp(ex - bx * B, 0.0, static_cast<double>(B));
        double v = std::clamp(ey - by * B, 0.0, static_cast<double>(B));
        orient(b.turn, B, u, v);
        for (int c = 0; c < 3; ++c) { O[c] += S[c] * b.o[c]; S[c] *= b.s[c]; }
        ex = b.dx + 2 * u;
        ey = b.dy + 2 * v;
    }
    const Rgb q = sample(base, ex / code.w, ey / code.h);
    const double in[3] = {static_cast<double>(q.r), static_cast<double>(q.g), static_cast<double>(q.b)};
    std::uint8_t o[3];
    for (int c = 0; c < 3; ++c) o[c] = static_cast<std::uint8_t>(std::clamp(std::lround(S[c] * in[c] + O[c]), 0L, 255L));
    return {o[0], o[1], o[2]};
}

double image_difference(const Image& a, const Image& b) {
    if (a.w != b.w || a.h != b.h || a.empty()) return 255.0;
    double sum = 0;
    for (std::size_t i = 0; i < a.px.size(); ++i)
        for (int s : {16, 8, 0})
            sum += std::abs(static_cast<int>((a.px[i] >> s) & 255) - static_cast<int>((b.px[i] >> s) & 255));
    return sum / (3.0 * a.px.size());
}

PifsCode pifs_encode(const Image& photo, int block, int threads, const std::atomic<bool>* cancel) {
    PifsCode code;
    if (photo.empty()) return code;
    block = std::clamp(block, 2, 32);
    const double k = std::min(1.0, static_cast<double>(kEncodeSide) / std::max(photo.w, photo.h));
    int ew = std::max(1, static_cast<int>(std::lround(photo.w * k)));
    int eh = std::max(1, static_cast<int>(std::lround(photo.h * k)));
    ew = (ew / block) * block;
    eh = (eh / block) * block;
    if (ew < 2 * block || eh < 2 * block) return code;
    const Planes P = planes_of(resized(photo, ew, eh));
    const int B = block, n = B * B;

    // The domain pool: 2B x 2B blocks on a B grid, each averaged down to B x B.
    struct Dom { int x, y; std::vector<float> y_, c[3]; double sum = 0, sum2 = 0; };
    std::vector<Dom> doms;
    for (int dy = 0; dy + 2 * B <= eh; dy += B)
        for (int dx = 0; dx + 2 * B <= ew; dx += B) {
            Dom d; d.x = dx; d.y = dy;
            d.y_.resize(n);
            for (auto& c : d.c) c.resize(n);
            for (int j = 0; j < B; ++j)
                for (int i = 0; i < B; ++i) {
                    const std::size_t a = static_cast<std::size_t>(dy + 2 * j) * ew + dx + 2 * i;
                    const auto avg = [&](const std::vector<float>& v) {
                        return 0.25f * (v[a] + v[a + 1] + v[a + ew] + v[a + ew + 1]);
                    };
                    d.y_[j * B + i] = avg(P.y);
                    for (int c = 0; c < 3; ++c) d.c[c][j * B + i] = avg(P.c[c]);
                }
            for (float v : d.y_) { d.sum += v; d.sum2 += static_cast<double>(v) * v; }
            doms.push_back(std::move(d));
        }

    // The 8 orientations as index tables: range pixel p compares with domain pixel tab[k][p].
    std::vector<int> tab[8];
    for (int t = 0; t < 8; ++t) {
        tab[t].resize(n);
        for (int j = 0; j < B; ++j)
            for (int i = 0; i < B; ++i) { int x = i, y = j; orient_px(t, B, x, y); tab[t][j * B + i] = y * B + x; }
    }

    const int bw = ew / B, bh = eh / B;
    code.w = ew; code.h = eh; code.block = B;
    code.blocks.resize(static_cast<std::size_t>(bw) * bh);
    std::atomic<bool> stop{false};
    const auto fit = [&](const std::vector<float>& d, const float* r, const std::vector<int>& t, double& s, double& o) {
        double sd = 0, sd2 = 0, sr = 0, sdr = 0;
        for (int p = 0; p < n; ++p) { const double dv = d[t[p]]; sd += dv; sd2 += dv * dv; sr += r[p]; sdr += dv * r[p]; }
        const double den = n * sd2 - sd * sd;
        s = den > 1e-9 ? (n * sdr - sd * sr) / den : 0.0;
        s = std::clamp(s, -kMaxContrast, kMaxContrast);
        o = (sr - s * sd) / n;
    };
    parallel_rows(bh, threads, [&](int by) {
        if (stop) return;
        if (cancel && cancel->load(std::memory_order_relaxed)) { stop = true; return; }
        std::vector<float> r(n), rc[3];
        for (auto& v : rc) v.resize(n);
        for (int bx = 0; bx < bw; ++bx) {
            double sr = 0, sr2 = 0;
            for (int j = 0; j < B; ++j)
                for (int i = 0; i < B; ++i) {
                    const std::size_t a = static_cast<std::size_t>(by * B + j) * ew + bx * B + i;
                    r[j * B + i] = P.y[a];
                    for (int c = 0; c < 3; ++c) rc[c][j * B + i] = P.c[c][a];
                    sr += P.y[a]; sr2 += static_cast<double>(P.y[a]) * P.y[a];
                }
            PifsBlock& out = code.blocks[static_cast<std::size_t>(by) * bw + bx];
            // Flat in every channel needs no search: a colour alone. (Luma alone
            // misses a red/green edge of equal brightness.)
            double var = sr2 / n - (sr / n) * (sr / n);
            for (int c = 0; c < 3; ++c) {
                double m = 0, m2 = 0;
                for (float v : rc[c]) { m += v; m2 += static_cast<double>(v) * v; }
                var = std::max(var, m2 / n - (m / n) * (m / n));
            }
            int best_d = 0, best_t = 0;
            if (var > 4.0) {
                // The search runs on luma; the few best candidates are then
                // judged on all three channels, so a domain that matches the
                // brightness but not the colour (pink fringes) loses.
                constexpr int K = 6;
                struct Cand { double err; int d, t; };
                Cand top[K];
                for (auto& c : top) c = {1e300, 0, 0};
                for (std::size_t di = 0; di < doms.size(); ++di) {
                    const Dom& d = doms[di];
                    const double den = n * d.sum2 - d.sum * d.sum;
                    for (int t = 0; t < 8; ++t) {
                        double sdr = 0;
                        const auto& tt = tab[t];
                        for (int p = 0; p < n; ++p) sdr += static_cast<double>(d.y_[tt[p]]) * r[p];
                        double s = den > 1e-9 ? (n * sdr - d.sum * sr) / den : 0.0;
                        s = std::clamp(s, -kMaxContrast, kMaxContrast);
                        const double o = (sr - s * d.sum) / n;
                        const double err = sr2 + s * s * d.sum2 + n * o * o - 2 * s * sdr - 2 * o * sr + 2 * s * o * d.sum;
                        if (err < top[K - 1].err) {
                            int i = K - 1;
                            while (i > 0 && top[i - 1].err > err) { top[i] = top[i - 1]; --i; }
                            top[i] = {err, static_cast<int>(di), t};
                        }
                    }
                }
                double best = 1e300;
                for (const Cand& c : top) {
                    if (c.err >= 1e300) break;
                    const Dom& d = doms[static_cast<std::size_t>(c.d)];
                    double e = 0;
                    for (int ch = 0; ch < 3; ++ch) {
                        double s = 0, o = 0;
                        fit(d.c[ch], rc[ch].data(), tab[c.t], s, o);
                        for (int p = 0; p < n; ++p) {
                            const double q = s * d.c[ch][tab[c.t][p]] + o - rc[ch][p];
                            e += q * q;
                        }
                    }
                    if (e < best) { best = e; best_d = c.d; best_t = c.t; }
                }
            }
            const Dom& d = doms[static_cast<std::size_t>(best_d)];
            out.dx = static_cast<std::uint16_t>(d.x);
            out.dy = static_cast<std::uint16_t>(d.y);
            out.turn = static_cast<std::uint8_t>(best_t);
            for (int c = 0; c < 3; ++c) {
                double s = 0, o = 0;
                if (var > 4.0) fit(d.c[c], rc[c].data(), tab[best_t], s, o);
                else { double m = 0; for (float v : rc[c]) m += v; o = m / n; }
                out.s[c] = static_cast<float>(s);
                out.o[c] = static_cast<float>(o);
            }
        }
    });
    if (stop) return {};
    return code;
}

bool pifs_decode(const PifsCode& code, int out_w, int out_h, int iterations, Image& out,
                 int threads, const std::atomic<bool>* cancel) {
    out_w = std::max(out_w, 1);
    out_h = std::max(out_h, 1);
    out.w = out_w; out.h = out_h;
    out.px.assign(static_cast<std::size_t>(out_w) * out_h, pack({128, 128, 128}));
    if (code.empty()) return true;
    const int B = code.block, bw = code.w / B;
    const double fx = static_cast<double>(out_w) / code.w, fy = static_cast<double>(out_h) / code.h;
    const std::size_t N = static_cast<std::size_t>(out_w) * out_h;

    // Where each output pixel reads from (in output pixels), and with which block.
    struct Tap { float x, y; std::uint32_t b; };
    std::vector<Tap> taps(N);
    parallel_rows(out_h, threads, [&](int Y) {
        for (int X = 0; X < out_w; ++X) {
            const double ex = (X + 0.5) / fx, ey = (Y + 0.5) / fy;   // encode pixels
            const int bx = std::min(static_cast<int>(ex / B), bw - 1);
            const int by = std::min(static_cast<int>(ey / B), code.h / B - 1);
            const std::uint32_t bi = static_cast<std::uint32_t>(by * bw + bx);
            const PifsBlock& b = code.blocks[bi];
            double u = ex - bx * B, v = ey - by * B;   // in the range block, 0..B
            orient(b.turn, B, u, v);
            // The domain is twice the size: 2u, 2v into it.
            taps[static_cast<std::size_t>(Y) * out_w + X] = {static_cast<float>((b.dx + 2 * u) * fx),
                                                             static_cast<float>((b.dy + 2 * v) * fy), bi};
        }
    });

    std::vector<float> cur[3], nxt[3];
    for (int c = 0; c < 3; ++c) { cur[c].assign(N, 128.f); nxt[c].resize(N); }
    // The domain is averaged 2:1 -- four bilinear taps half an encode pixel apart.
    const float hx = static_cast<float>(0.5 * fx), hy = static_cast<float>(0.5 * fy);
    const auto bil = [&](const std::vector<float>& p, float x, float y) {
        x = std::clamp(x - 0.5f, 0.f, static_cast<float>(out_w - 1));
        y = std::clamp(y - 0.5f, 0.f, static_cast<float>(out_h - 1));
        const int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
        const int x1 = std::min(x0 + 1, out_w - 1), y1 = std::min(y0 + 1, out_h - 1);
        const float ax = x - x0, ay = y - y0;
        const float t = p[static_cast<std::size_t>(y0) * out_w + x0] * (1 - ax) + p[static_cast<std::size_t>(y0) * out_w + x1] * ax;
        const float b = p[static_cast<std::size_t>(y1) * out_w + x0] * (1 - ax) + p[static_cast<std::size_t>(y1) * out_w + x1] * ax;
        return t * (1 - ay) + b * ay;
    };
    for (int it = 0; it < iterations; ++it) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return false;
        parallel_rows(out_h, threads, [&](int Y) {
            for (int X = 0; X < out_w; ++X) {
                const std::size_t i = static_cast<std::size_t>(Y) * out_w + X;
                const Tap& t = taps[i];
                const PifsBlock& b = code.blocks[t.b];
                for (int c = 0; c < 3; ++c) {
                    const auto& p = cur[c];
                    const float d = 0.25f * (bil(p, t.x - hx, t.y - hy) + bil(p, t.x + hx, t.y - hy) +
                                             bil(p, t.x - hx, t.y + hy) + bil(p, t.x + hx, t.y + hy));
                    nxt[c][i] = std::clamp(b.s[c] * d + b.o[c], 0.f, 255.f);
                }
            }
        });
        for (int c = 0; c < 3; ++c) std::swap(cur[c], nxt[c]);
    }
    for (std::size_t i = 0; i < N; ++i)
        out.px[i] = pack({static_cast<std::uint8_t>(std::lround(cur[0][i])), static_cast<std::uint8_t>(std::lround(cur[1][i])),
                          static_cast<std::uint8_t>(std::lround(cur[2][i]))});
    return true;
}

// ── the caches ─────────────────────────────────────────────────────────────
namespace {
std::mutex g_mx;
struct CodeKey { std::uint64_t hash; int block; bool operator==(const CodeKey&) const = default; };
std::list<std::pair<CodeKey, std::shared_ptr<const PifsCode>>> g_codes;   // most recent first
struct DecKey { const PifsCode* code; int w, h, it; bool operator==(const DecKey&) const = default; };
struct Dec { DecKey key; std::shared_ptr<const PifsCode> code; std::shared_ptr<const Image> img; };
std::list<Dec> g_decs;   // each entry holds its code alive, so the key's address can't be reused
}  // namespace

std::shared_ptr<const PifsCode> pifs_code_cached(const Image& photo, int block, const std::atomic<bool>* cancel) {
    const CodeKey key{fnv(photo), block};
    {
        std::lock_guard lk(g_mx);
        for (auto it = g_codes.begin(); it != g_codes.end(); ++it)
            if (it->first == key) { g_codes.splice(g_codes.begin(), g_codes, it); return it->second; }
    }
    auto code = std::make_shared<PifsCode>(pifs_encode(photo, block, 0, cancel));
    if (code->empty() && cancel && cancel->load()) return nullptr;
    std::lock_guard lk(g_mx);
    g_codes.emplace_front(key, code);
    while (g_codes.size() > 4) g_codes.pop_back();
    return code;
}

std::shared_ptr<const Image> pifs_decode_cached(const std::shared_ptr<const PifsCode>& code, int w, int h,
                                                int iterations, const std::atomic<bool>* cancel) {
    if (!code) return nullptr;
    const DecKey key{code.get(), w, h, iterations};
    {
        std::lock_guard lk(g_mx);
        for (auto it = g_decs.begin(); it != g_decs.end(); ++it)
            if (it->key == key) { g_decs.splice(g_decs.begin(), g_decs, it); return it->img; }
    }
    auto img = std::make_shared<Image>();
    if (!pifs_decode(*code, w, h, iterations, *img, 0, cancel)) return nullptr;
    std::lock_guard lk(g_mx);
    g_decs.push_front({key, code, img});
    while (g_decs.size() > 6) g_decs.pop_back();
    return img;
}

}  // namespace benoit::core
