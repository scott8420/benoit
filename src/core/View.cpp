#include "core/View.hpp"
#include "core/Palette.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace benoit::core {

int auto_iterations(double span) {
    const double m = std::max(3.0 / span, 1.0);
    const double l = std::log10(m);
    return std::clamp(static_cast<int>(std::lround(256.0 + 250.0 * std::pow(l, 1.5))), kMinIter, kMaxIter);
}

int View::iterations() const { return auto_iter ? auto_iterations(span) : max_iter; }

View home_of(const View& v) { return home_of(v, v.family); }

View home_of(const View& v, Family f) {
    View h = v;
    h.family = f;
    switch (f) {
    case Family::Mandelbrot:  h.cx = -0.6;  h.cy = 0.0;  h.span = 3.0; break;
    case Family::Julia:       h.cx = 0.0;   h.cy = 0.0;  h.span = 3.0; break;
    case Family::BurningShip: h.cx = -0.4;  h.cy = 0.5;  h.span = 3.2; break;
    case Family::Tricorn:     h.cx = -0.3;  h.cy = 0.0;  h.span = 3.6; break;
    case Family::Multibrot3:  h.cx = 0.0;   h.cy = 0.0;  h.span = 3.0; break;
    case Family::Newton:      h.cx = 0.0;   h.cy = 0.0;  h.span = 3.0; break;
    }
    return h;
}

View julia_preview(const View& v, double x, double y) {
    View j = home_of(v, Family::Julia);
    j.jr = x;
    j.ji = y;
    j.auto_iter = true;
    return j;
}

Pt to_plane(const View& v, double px, double py, int w, int h) {
    const double k = v.span / std::max(h, 1);
    return {v.cx + (px - 0.5 * w) * k, v.cy - (py - 0.5 * h) * k};
}

Pt to_pixel(const View& v, double x, double y, int w, int h) {
    const double k = std::max(h, 1) / v.span;
    return {(x - v.cx) * k + 0.5 * w, (v.cy - y) * k + 0.5 * h};
}

View zoomed_at(View v, double px, double py, int w, int h, double factor) {
    if (!(factor > 0)) return v;
    const Pt at = to_plane(v, px, py, w, h);
    const double span = std::clamp(v.span / factor, kMinSpan, kMaxSpan);
    if (span == v.span) return v;
    // Keep `at` under the pointer: the centre moves toward it by the ratio.
    const double r = span / v.span;
    v.cx   = at.x + (v.cx - at.x) * r;
    v.cy   = at.y + (v.cy - at.y) * r;
    v.span = span;
    return v;
}

View panned_by(View v, double dx, double dy, int w, int h) {
    (void)w;
    const double k = v.span / std::max(h, 1);
    v.cx -= dx * k;
    v.cy += dy * k;
    return v;
}

View boxed(View v, double x0, double y0, double x1, double y1, int w, int h, bool out) {
    const double bw = std::fabs(x1 - x0), bh = std::fabs(y1 - y0);
    if (bw < kMinBox || bh < kMinBox || w <= 0 || h <= 0) return v;
    const double bx = 0.5 * (x0 + x1), by = 0.5 * (y0 + y1);
    if (!out) {
        const Pt c = to_plane(v, bx, by, w, h);
        v.span = std::clamp(v.span * std::max(bw / w, bh / h), kMinSpan, kMaxSpan);
        v.cx = c.x;
        v.cy = c.y;
        return v;
    }
    const double span = std::clamp(v.span / std::min(bw / w, bh / h), kMinSpan, kMaxSpan);
    // The old centre must land on the box centre at the new span.
    const double k = span / h;
    v.cx = v.cx - (bx - 0.5 * w) * k;
    v.cy = v.cy + (by - 0.5 * h) * k;
    v.span = span;
    return v;
}

bool fp32_can_draw(const View& v, int h_px) {
    if (h_px <= 0) return false;
    const double pixel = v.span / h_px;
    const double at = std::max({1.0, std::fabs(v.cx), std::fabs(v.cy), std::fabs(v.jr), std::fabs(v.ji)});
    return pixel >= 4e-7 * at;
}

// ── the store ──────────────────────────────────────────────────────────────
std::optional<View> Document::get(const Id& id) const {
    const auto it = m_items.find(id);
    if (it == m_items.end()) return std::nullopt;
    return it->second;
}

void Document::put(const Id& id, const std::optional<View>& v) {
    if (m_loading == 0 && m_door && !m_door()) ++m_strays;   // the gate
    if (v) m_items[id] = *v;
    else   m_items.erase(id);
    if (m_changed) m_changed();
}

View Document::view() const {
    const auto v = get(kView);
    return v ? *v : View{};
}

// ── the verbs ──────────────────────────────────────────────────────────────
namespace doc {

namespace {
const std::vector<Document::Id> kIds = {Document::kView};

// One write of the view through the door. Inside a gesture this just writes.
bool write(DocJournal& j, Document& d, const std::string& label, const View& next,
           const std::string& merge = {}) {
    if (next == d.view()) return false;   // a no-op is not a step
    return j.run(label, kIds, [&] { d.put(Document::kView, next); }, merge);
}

std::string complex_text(double re, double im) {
    return std::format("{:.4g} {} {:.4g}i", re, im < 0 ? "−" : "+", std::fabs(im));
}

View g_pan_start;   // the view at press (one drag at a time per process)
}  // namespace

bool zoom_at(DocJournal& j, Document& d, double px, double py, int w, int h, double factor) {
    return write(j, d, factor >= 1 ? "Zoom in" : "Zoom out",
                 zoomed_at(d.view(), px, py, w, h, factor), "zoom");
}

bool pan_by(DocJournal& j, Document& d, double dx, double dy, int w, int h) {
    return write(j, d, "Pan", panned_by(d.view(), dx, dy, w, h), "pan");
}

void pan_begin(DocJournal& j, Document& d) {
    g_pan_start = d.view();
    j.begin("Pan", kIds);
}

void pan_to(DocJournal& j, Document& d, double total_dx, double total_dy, int w, int h) {
    write(j, d, "Pan", panned_by(g_pan_start, total_dx, total_dy, w, h));
}

bool pan_end(DocJournal& j) { return j.commit(); }
void pan_cancel(DocJournal& j) { j.cancel(); }

bool set_family(DocJournal& j, Document& d, Family f) {
    const View v = d.view();
    if (v.family == f) return false;
    return write(j, d, std::string(family_name(f)), home_of(v, f));
}

bool julia_at(DocJournal& j, Document& d, double px, double py, int w, int h) {
    View v = d.view();
    if (v.family != Family::Mandelbrot) return false;
    const Pt c = to_plane(v, px, py, w, h);
    v.jr = c.x;
    v.ji = c.y;
    return write(j, d, "Julia at " + complex_text(c.x, c.y), home_of(v, Family::Julia));
}

bool zoom_to_box(DocJournal& j, Document& d, double x0, double y0, double x1, double y1,
                 int w, int h, bool out) {
    return write(j, d, out ? "Zoom out to box" : "Zoom to box",
                 boxed(d.view(), x0, y0, x1, y1, w, h, out));
}

bool set_iterations(DocJournal& j, Document& d, int n) {
    View v = d.view();
    v.max_iter  = std::clamp(n, kMinIter, kMaxIter);
    v.auto_iter = false;
    return write(j, d, "Iterations " + std::to_string(v.max_iter), v, "iter");
}

bool set_auto_iterations(DocJournal& j, Document& d, bool on) {
    View v = d.view();
    if (v.auto_iter == on) return false;
    if (!on) v.max_iter = v.iterations();   // keep what you were seeing
    v.auto_iter = on;
    return write(j, d, on ? "Auto iterations" : "Fixed iterations", v);
}

bool set_palette(DocJournal& j, Document& d, const std::string& name) {
    View v = d.view();
    v.palette = palette_named(name).name;   // unknown -> the default, never junk
    return write(j, d, "Palette " + v.palette, v);
}

bool home(DocJournal& j, Document& d) {
    return write(j, d, "Home", home_of(d.view()));
}

const std::vector<Verb>& verbs() {
    constexpr int W = 800, H = 600;
    static const std::vector<Verb> table = {
        {"zoom_at",        [](DocJournal& j, Document& d) { zoom_at(j, d, 200, 150, W, H, 2.0); }},
        {"pan_by",         [](DocJournal& j, Document& d) { pan_by(j, d, 40, -30, W, H); }},
        {"pan_drag",       [](DocJournal& j, Document& d) {
             pan_begin(j, d); pan_to(j, d, 10, 5, W, H); pan_to(j, d, 120, 60, W, H); pan_end(j); }},
        {"set_family",     [](DocJournal& j, Document& d) { set_family(j, d, Family::BurningShip); }},
        {"julia_at",       [](DocJournal& j, Document& d) { julia_at(j, d, 300, 250, W, H); }},
        {"set_iterations", [](DocJournal& j, Document& d) { set_iterations(j, d, 1000); }},
        {"set_auto_off",   [](DocJournal& j, Document& d) { set_auto_iterations(j, d, false); }},
        {"set_auto_on",    [](DocJournal& j, Document& d) { set_iterations(j, d, 64); set_auto_iterations(j, d, true); }},
        {"zoom_to_box",    [](DocJournal& j, Document& d) { zoom_to_box(j, d, 100, 80, 300, 200, W, H, false); }},
        {"zoom_out_box",   [](DocJournal& j, Document& d) { zoom_to_box(j, d, 500, 300, 700, 450, W, H, true); }},
        {"set_palette",    [](DocJournal& j, Document& d) { set_palette(j, d, "Ocean"); }},
        {"home",           [](DocJournal& j, Document& d) { zoom_at(j, d, 0, 0, W, H, 4.0); home(j, d); }},
    };
    return table;
}

}  // namespace doc
}  // namespace benoit::core
