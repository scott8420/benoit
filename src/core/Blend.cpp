#include "core/Blend.hpp"
#include "core/Trap.hpp"   // sample()
#include "core/View.hpp"

#include <algorithm>
#include <cmath>
#include <thread>

namespace benoit::core {

const char* mask_base_name(MaskBase b) {
    switch (b) {
    case MaskBase::Photo:   return "Photo";
    case MaskBase::Fractal: return "Fractal";
    case MaskBase::Subject: return "Around the subject";
    }
    return "Photo";
}

float BlendMask::sample(double u, double v) const {
    if (empty()) return 0.0f;
    const double x = std::clamp(u * w - 0.5, 0.0, w - 1.0), y = std::clamp(v * h - 0.5, 0.0, h - 1.0);
    const int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
    const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const float fx = static_cast<float>(x - x0), fy = static_cast<float>(y - y0);
    const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * fx;
    const float bot = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * fx;
    return top + (bot - top) * fy;
}

Frame photo_frame(const View& v, double aspect) {
    if (aspect <= 0) aspect = 1.0;
    if (v.family == Family::Ifs || v.family == Family::Decode) return {0.0, 0.0, 1.0, v.ifs.frame_h};
    return {v.trap.x, v.trap.y, v.trap.size, v.trap.size * aspect};
}

namespace {
int mask_h(double aspect, int w) { return std::max(1, static_cast<int>(std::lround(w * std::max(aspect, 1e-3)))); }

// A separable box blur, radius r, edges clamped.
void box_blur(BlendMask& m, int r) {
    if (r <= 0) return;
    std::vector<float> tmp(m.a.size());
    const auto pass = [&](const std::vector<float>& src, std::vector<float>& dst, bool horiz) {
        const int n = horiz ? m.w : m.h, lines = horiz ? m.h : m.w;
        for (int l = 0; l < lines; ++l) {
            const auto idx = [&](int i) {
                i = std::clamp(i, 0, n - 1);
                return horiz ? static_cast<std::size_t>(l) * m.w + i : static_cast<std::size_t>(i) * m.w + l;
            };
            double sum = 0;
            for (int i = -r; i <= r; ++i) sum += src[idx(i)];
            for (int i = 0; i < n; ++i) {
                dst[idx(i)] = static_cast<float>(sum / (2 * r + 1));
                sum += src[idx(i + r + 1)] - src[idx(i - r)];
            }
        }
    };
    pass(m.a, tmp, true);
    pass(tmp, m.a, false);
}

float falloff(double d, double R, double hard) {
    if (d >= R) return 0.0f;
    const double inner = std::clamp(hard, 0.0, 0.999) * R;
    if (d <= inner) return 1.0f;
    const double t = (R - d) / (R - inner);   // 0 at the rim .. 1 at the core
    return static_cast<float>(t * t * (3 - 2 * t));
}
}  // namespace

BlendMask mask_base(MaskBase base, double aspect, const Mask* subject, int w) {
    BlendMask m;
    m.w = std::max(w, 1);
    m.h = mask_h(aspect, m.w);
    const bool have = subject && !subject->empty();
    if (base == MaskBase::Subject && have) {
        m.a.resize(static_cast<std::size_t>(m.w) * m.h);
        for (int y = 0; y < m.h; ++y) {
            const int sy = std::min(subject->h - 1, y * subject->h / m.h);
            for (int x = 0; x < m.w; ++x) {
                const int sx = std::min(subject->w - 1, x * subject->w / m.w);
                m.a[static_cast<std::size_t>(y) * m.w + x] = subject->at(sx, sy) ? 0.0f : 1.0f;
            }
        }
        // Soften the subject's edge: about two subject cells of feather.
        const int r = std::max(1, m.w / std::max(subject->w, 1));
        box_blur(m, r);
        box_blur(m, r);
        return m;
    }
    // No subject found (or none asked for): Subject falls back to all photo.
    m.a.assign(static_cast<std::size_t>(m.w) * m.h, base == MaskBase::Fractal ? 1.0f : 0.0f);
    return m;
}

void paint_stroke(BlendMask& m, const Stroke& s) {
    if (m.empty() || s.pts.size() < 2) return;
    const double R = std::max(0.5, s.radius * static_cast<double>(m.w));
    const std::size_t n = s.pts.size() / 2;
    // The stroke's strength per pixel: the strongest touch of any segment.
    int bx0 = m.w, by0 = m.h, bx1 = -1, by1 = -1;
    for (std::size_t i = 0; i < n; ++i) {
        const double x = s.pts[2 * i] * m.w, y = s.pts[2 * i + 1] * m.h;
        bx0 = std::min(bx0, static_cast<int>(std::floor(x - R)));
        by0 = std::min(by0, static_cast<int>(std::floor(y - R)));
        bx1 = std::max(bx1, static_cast<int>(std::ceil(x + R)));
        by1 = std::max(by1, static_cast<int>(std::ceil(y + R)));
    }
    bx0 = std::max(bx0, 0); by0 = std::max(by0, 0);
    bx1 = std::min(bx1, m.w - 1); by1 = std::min(by1, m.h - 1);
    if (bx1 < bx0 || by1 < by0) return;
    const int bw = bx1 - bx0 + 1, bh = by1 - by0 + 1;
    std::vector<float> touch(static_cast<std::size_t>(bw) * bh, 0.0f);
    for (std::size_t i = 0; i < n; ++i) {
        const double ax = s.pts[2 * i] * m.w, ay = s.pts[2 * i + 1] * m.h;
        const std::size_t j = i + 1 < n ? i + 1 : i;
        const double qx = s.pts[2 * j] * m.w, qy = s.pts[2 * j + 1] * m.h;
        const double dx = qx - ax, dy = qy - ay, len2 = dx * dx + dy * dy;
        const int x0 = std::max(bx0, static_cast<int>(std::floor(std::min(ax, qx) - R)));
        const int x1 = std::min(bx1, static_cast<int>(std::ceil(std::max(ax, qx) + R)));
        const int y0 = std::max(by0, static_cast<int>(std::floor(std::min(ay, qy) - R)));
        const int y1 = std::min(by1, static_cast<int>(std::ceil(std::max(ay, qy) + R)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const double px = x + 0.5 - ax, py = y + 0.5 - ay;
                const double t = len2 > 0 ? std::clamp((px * dx + py * dy) / len2, 0.0, 1.0) : 0.0;
                const double ex = px - t * dx, ey = py - t * dy;
                const float f = falloff(std::sqrt(ex * ex + ey * ey), R, s.hardness);
                float& c = touch[static_cast<std::size_t>(y - by0) * bw + (x - bx0)];
                c = std::max(c, f);
            }
    }
    const float target = s.fractal ? 1.0f : 0.0f;
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            const float f = touch[static_cast<std::size_t>(y) * bw + x];
            if (f <= 0) continue;
            float& a = m.a[static_cast<std::size_t>(y + by0) * m.w + (x + bx0)];
            a += (target - a) * f;
        }
}

BlendMask blend_mask(const Blend& b, double aspect, const Mask* subject, int w) {
    BlendMask m = mask_base(b.base, aspect, subject, w);
    for (const auto& s : b.strokes) paint_stroke(m, s);
    return m;
}

const BlendMask& MaskCache::get(const Blend& b, double aspect, const Mask* subject) {
    if (m_valid && b.base == m_full.base && b.strokes == m_full.strokes && aspect == m_aspect &&
        subject == m_subject)
        return m_mask;
    const bool same_ground = m_valid && aspect == m_aspect && subject == m_subject && b.base == m_prefix.base;
    // The usual case while painting: the strokes before the last are the ones
    // we already have -- paint only the last one again.
    const std::size_t n = b.strokes.size();
    bool prefix_ok = same_ground && n >= 1 && m_prefix.strokes.size() == n - 1;
    for (std::size_t i = 0; prefix_ok && i + 1 < n; ++i) prefix_ok = m_prefix.strokes[i] == b.strokes[i];
    if (!prefix_ok) {
        m_prefix.base = b.base;
        m_prefix.strokes.assign(b.strokes.begin(), n ? b.strokes.end() - 1 : b.strokes.end());
        m_before = blend_mask(m_prefix, aspect, subject);
    }
    m_mask = m_before;
    if (n) paint_stroke(m_mask, b.strokes.back());
    m_full = b;
    m_aspect = aspect;
    m_subject = subject;
    m_valid = true;
    return m_mask;
}

void blend_layer(const View& v, int w, int h, const Image& photo, const BlendMask& m, Image& out, int threads) {
    out.w = std::max(w, 1); out.h = std::max(h, 1);
    out.px.assign(static_cast<std::size_t>(out.w) * out.h, 0);
    if (photo.empty() || m.empty()) return;
    const Frame f = photo_frame(v, static_cast<double>(photo.h) / photo.w);
    const double left = f.cx - f.w / 2, top = f.cy + f.h / 2;
    const auto row = [&](int y) {
        for (int x = 0; x < out.w; ++x) {
            const Pt p = to_plane(v, x + 0.5, y + 0.5, out.w, out.h);
            const double u = (p.x - left) / f.w, t = (top - p.y) / f.h;
            if (u < 0 || u >= 1 || t < 0 || t >= 1) continue;
            const float a = 1.0f - std::clamp(m.sample(u, t), 0.0f, 1.0f);
            if (a <= 0.002f) continue;
            const Rgb c = sample(photo, u, t);
            const auto pm = [a](std::uint8_t k) { return static_cast<std::uint32_t>(std::lround(k * a)); };
            out.px[static_cast<std::size_t>(y) * out.w + x] =
                static_cast<std::uint32_t>(std::lround(a * 255)) << 24 | pm(c.r) << 16 | pm(c.g) << 8 | pm(c.b);
        }
    };
    const int n = std::clamp(threads > 0 ? threads : static_cast<int>(std::thread::hardware_concurrency()), 1, out.h);
    std::vector<std::jthread> pool;
    for (int k = 0; k < n; ++k)
        pool.emplace_back([&, k] { for (int y = k; y < out.h; y += n) row(y); });
}

void composite(Image& base, const Image& layer) {
    if (base.w != layer.w || base.h != layer.h) return;
    for (std::size_t i = 0; i < base.px.size(); ++i) {
        const std::uint32_t l = layer.px[i];
        const std::uint32_t a = l >> 24;
        if (a == 0) continue;
        const std::uint32_t b = base.px[i];
        std::uint32_t o = 0;
        for (int s : {16, 8, 0}) {
            const std::uint32_t lc = (l >> s) & 255, bc = (b >> s) & 255;
            o |= std::min<std::uint32_t>(255, lc + (bc * (255 - a) + 127) / 255) << s;
        }
        base.px[i] = o;
    }
}

}  // namespace benoit::core
