#include "core/Collage.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace benoit::core {

namespace {
int ch(std::uint32_t p, int s) { return static_cast<int>((p >> s) & 0xff); }

// The photo's colour at a grid cell's centre (nearest pixel: the grid is small).
std::uint32_t grid_px(const Image& im, int gx, int gy, int gw, int gh) {
    const int x = std::min(im.w - 1, static_cast<int>((gx + 0.5) * im.w / gw));
    const int y = std::min(im.h - 1, static_cast<int>((gy + 0.5) * im.h / gh));
    return im.at(x, y);
}

struct Cell { double u0, v0, u1, v1; };

double coverage(const Mask& m, const Cell& c) {
    const int x0 = std::clamp(static_cast<int>(std::floor(c.u0 * m.w)), 0, m.w - 1);
    const int x1 = std::clamp(static_cast<int>(std::ceil(c.u1 * m.w)), x0 + 1, m.w);
    const int y0 = std::clamp(static_cast<int>(std::floor(c.v0 * m.h)), 0, m.h - 1);
    const int y1 = std::clamp(static_cast<int>(std::ceil(c.v1 * m.h)), y0 + 1, m.h);
    int on = 0, all = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) { on += m.at(x, y); ++all; }
    return all ? static_cast<double>(on) / all : 0.0;
}

Map cell_map(const Cell& c, double frame_h) {
    const double s = c.u1 - c.u0;
    return {s, 0.0, 0.0, s, 0.5 * (c.u0 + c.u1) - 0.5, (0.5 - 0.5 * (c.v0 + c.v1)) * frame_h};
}
}  // namespace

Mask subject_mask(const Image& photo, int max_side) {
    Mask m;
    if (photo.empty()) return m;
    const double k = std::min(1.0, static_cast<double>(max_side) / std::max(photo.w, photo.h));
    m.w = std::max(1, static_cast<int>(std::lround(photo.w * k)));
    m.h = std::max(1, static_cast<int>(std::lround(photo.h * k)));
    m.on.assign(static_cast<std::size_t>(m.w) * m.h, 0);

    // The background: the median colour of the border cells.
    std::array<std::vector<int>, 3> border;
    const auto take = [&](int x, int y) {
        const auto p = grid_px(photo, x, y, m.w, m.h);
        border[0].push_back(ch(p, 16)); border[1].push_back(ch(p, 8)); border[2].push_back(ch(p, 0));
    };
    for (int x = 0; x < m.w; ++x) { take(x, 0); take(x, m.h - 1); }
    for (int y = 1; y < m.h - 1; ++y) { take(0, y); take(m.w - 1, y); }
    int bg[3];
    for (int c = 0; c < 3; ++c) {
        auto& v = border[c];
        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
        bg[c] = v[v.size() / 2];
    }

    // Distance from the background, 0..441; Otsu's threshold splits it in two.
    std::vector<int> dist(m.on.size());
    std::array<int, 442> hist{};
    for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x) {
            const auto p = grid_px(photo, x, y, m.w, m.h);
            const double dr = ch(p, 16) - bg[0], dg = ch(p, 8) - bg[1], db = ch(p, 0) - bg[2];
            const int d = std::min(441, static_cast<int>(std::lround(std::sqrt(dr * dr + dg * dg + db * db))));
            dist[static_cast<std::size_t>(y) * m.w + x] = d;
            ++hist[d];
        }
    const double total = static_cast<double>(dist.size());
    double sum = 0;
    for (int i = 0; i < 442; ++i) sum += static_cast<double>(i) * hist[i];
    double sum_b = 0, w_b = 0, best = -1;
    int thr = 40;
    for (int t = 0; t < 442; ++t) {
        w_b += hist[t];
        if (w_b == 0) continue;
        const double w_f = total - w_b;
        if (w_f == 0) break;
        sum_b += static_cast<double>(t) * hist[t];
        const double mb = sum_b / w_b, mf = (sum - sum_b) / w_f;
        const double between = w_b * w_f * (mb - mf) * (mb - mf);
        if (between > best) { best = between; thr = t; }
    }
    thr = std::max(thr, 24);   // a near-flat photo: only clear differences count
    for (std::size_t i = 0; i < dist.size(); ++i) m.on[i] = dist[i] > thr ? 1 : 0;
    return m;
}

std::vector<Map> auto_fit(const Mask& m, double frame_h, std::size_t max_maps) {
    constexpr int    kDepth = 4;      // down to 1/16 of the subject
    constexpr double kTake = 0.8, kDrop = 0.12;
    if (m.empty()) return ifs_preset("Quarters", frame_h).maps;
    // The subject's box, in uv (0..1, v down).
    int x0 = m.w, y0 = m.h, x1 = -1, y1 = -1;
    for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x)
            if (m.at(x, y)) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 < 0) return ifs_preset("Quarters", frame_h).maps;
    const Cell box{static_cast<double>(x0) / m.w, static_cast<double>(y0) / m.h,
                   static_cast<double>(x1 + 1) / m.w, static_cast<double>(y1 + 1) / m.h};
    // uv -> plane
    const auto px = [](double u) { return u - 0.5; };
    const auto py = [frame_h](double v) { return (0.5 - v) * frame_h; };
    const double bcx = px(0.5 * (box.u0 + box.u1)), bcy = py(0.5 * (box.v0 + box.v1));
    const double bw = box.u1 - box.u0;

    struct Found { Cell c; double cov; };
    std::vector<Found> taken;
    // Quadtree over the box, in cells of the box's own shape: each taken cell
    // gets a copy of the whole subject, shrunk into it.
    const double um = 0.5 * (box.u0 + box.u1), vm = 0.5 * (box.v0 + box.v1);
    std::vector<Cell> todo = {{box.u0, box.v0, um, vm}, {um, box.v0, box.u1, vm},
                              {box.u0, vm, um, box.v1}, {um, vm, box.u1, box.v1}};
    for (int depth = 1; depth <= kDepth && !todo.empty(); ++depth) {
        std::vector<Cell> next;
        for (const Cell& c : todo) {
            const double cov = coverage(m, c);
            if (cov < kDrop) continue;
            if (cov >= kTake || depth == kDepth) {
                if (depth == kDepth && cov < 0.5) continue;
                taken.push_back({c, cov});
                continue;
            }
            const double cu = 0.5 * (c.u0 + c.u1), cv = 0.5 * (c.v0 + c.v1);
            next.push_back({c.u0, c.v0, cu, cv});
            next.push_back({cu, c.v0, c.u1, cv});
            next.push_back({c.u0, cv, cu, c.v1});
            next.push_back({cu, cv, c.u1, c.v1});
        }
        todo = std::move(next);
    }
    if (taken.empty()) return ifs_preset("Quarters", frame_h).maps;
    // Too many: keep the biggest (then the fullest); they carry the shape.
    std::stable_sort(taken.begin(), taken.end(), [](const Found& a, const Found& b) {
        const double sa = a.c.u1 - a.c.u0, sb = b.c.u1 - b.c.u0;
        return sa != sb ? sa > sb : a.cov > b.cov;
    });
    if (taken.size() > max_maps) taken.resize(max_maps);
    std::vector<Map> maps;
    for (const auto& f : taken) {
        const double k = (f.c.u1 - f.c.u0) / bw;   // the subject shrunk into the cell
        const double cx = px(0.5 * (f.c.u0 + f.c.u1)), cy = py(0.5 * (f.c.v0 + f.c.v1));
        maps.push_back({k, 0.0, 0.0, k, cx - k * bcx, cy - k * bcy});
    }
    return maps;
}

CollageScore collage_score(const Ifs& s, const Mask& m) {
    // The theorem's own test: does the union of the maps' images OF THE
    // SUBJECT match the subject? For every grid cell q and map w: is
    // w^-1(q) on the subject? (A flat map -- det 0, the fern's stem -- has an
    // image of no area and is skipped.)
    CollageScore r;
    if (m.empty() || s.maps.empty()) return r;
    struct Inv { double a, b, c, d, e, f; };
    std::vector<Inv> inv;
    for (const auto& w : s.maps) {
        const double det = w.det();
        if (std::fabs(det) < 1e-12) continue;
        inv.push_back({w.d / det, -w.b / det, -w.c / det, w.a / det, w.e, w.f});
    }
    const auto on_subject = [&](double x, double y) {
        const double u = x + 0.5, v = 0.5 - y / s.frame_h;
        if (u < 0 || u >= 1 || v < 0 || v >= 1) return false;
        return m.at(std::min(m.w - 1, static_cast<int>(u * m.w)), std::min(m.h - 1, static_cast<int>(v * m.h)));
    };
    double subject = 0, subject_covered = 0, image = 0, image_bg = 0;
    for (int gy = 0; gy < m.h; ++gy)
        for (int gx = 0; gx < m.w; ++gx) {
            const double x = (gx + 0.5) / m.w - 0.5;
            const double y = (0.5 - (gy + 0.5) / m.h) * s.frame_h;
            bool in_image = false;
            for (const auto& w : inv) {
                const double dx = x - w.e, dy = y - w.f;
                if (on_subject(w.a * dx + w.b * dy, w.c * dx + w.d * dy)) { in_image = true; break; }
            }
            const bool on = m.at(gx, gy);
            subject += on;
            if (in_image) { ++image; image_bg += !on; subject_covered += on; }
        }
    r.covered = subject > 0 ? subject_covered / subject : 0;
    r.spill   = image > 0 ? image_bg / image : 0;
    return r;
}

}  // namespace benoit::core
