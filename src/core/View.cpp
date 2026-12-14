#include "core/View.hpp"
#include "core/Palette.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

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
    case Family::Ifs:
    case Family::Decode:      h.cx = 0.0;   h.cy = 0.0;  h.span = 1.1 * std::max(v.ifs.frame_h, 0.7); break;
    case Family::Landscape:   // the camera at the map's origin, looking north, a little above the ground
        h.cx = 0.0; h.cy = 0.0; h.span = 0.25; h.land.heading = 0; h.land.pitch = -4; break;
    case Family::Space:       h.cx = 0.0;   h.cy = 0.0;  h.span = 3.0; break;   // s017: the whole scene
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
    if (v.family == Family::Landscape) {   // s013: the wheel climbs and dives
        v.span = std::clamp(v.span / factor, kMinAltitude, kMaxAltitude);
        return v;
    }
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
    if (v.family == Family::Landscape) {
        // s013: grab the ground -- drag down walks forward, drag right moves
        // left -- in the camera's own directions, faster the higher it is.
        const double k = 4.0 * std::max(v.span, 0.03) / std::max(h, 1);
        const double hd = v.land.heading * std::numbers::pi / 180.0;
        const double fwd = dy * k, side = -dx * k;
        v.cx += std::sin(hd) * fwd + std::cos(hd) * side;
        v.cy += std::cos(hd) * fwd - std::sin(hd) * side;
        return v;
    }
    const double k = v.span / std::max(h, 1);
    v.cx -= dx * k;
    v.cy += dy * k;
    return v;
}

View boxed(View v, double x0, double y0, double x1, double y1, int w, int h, bool out) {
    const double bw = std::fabs(x1 - x0), bh = std::fabs(y1 - y0);
    if (bw < kMinBox || bh < kMinBox || w <= 0 || h <= 0) return v;
    if (v.family == Family::Landscape) return v;   // s013: no box in a world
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
    if (v.family == Family::Ifs || v.family == Family::Decode || v.family == Family::Landscape ||
        v.family == Family::Space) return false;   // s006/7/13/17: the CPU's
    const double pixel = v.span / h_px;
    const double at = std::max({1.0, std::fabs(v.cx), std::fabs(v.cy), std::fabs(v.jr), std::fabs(v.ji)});
    if (pixel < 4e-7 * at) return false;
    // s005: the trap's test runs in fp32 too; a trap far smaller than where
    // it sits would come out blocky.
    if (v.trap.on && v.family != Family::Newton &&
        v.trap.size < 1e-4 * std::max({1.0, std::fabs(v.trap.x), std::fabs(v.trap.y)}))
        return false;
    return true;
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
    v.palette = palette_named(name);   // unknown -> the default, never junk
    return write(j, d, "Palette " + v.palette.name, v);
}

namespace {
bool edit_palette(DocJournal& j, Document& d, const std::string& label, const Palette& p,
                  const std::string& merge = {}) {
    View v = d.view();
    v.palette = p;
    return write(j, d, label, v, merge);
}
}  // namespace

bool set_photo(DocJournal& j, Document& d, const std::string& path, double aspect) {
    View v = d.view();
    if (path.empty()) return false;
    // s006: the IFS frame takes the photo's shape; the maps keep their place on it.
    if (aspect > 0) v.ifs = reframed(v.ifs, aspect);
    if (v.trap.photo.empty()) {   // the first photo lands where you are looking
        v.trap.x = v.cx;
        v.trap.y = v.cy;
        v.trap.size = std::clamp(v.span / 3.0, kMinTrapSize, kMaxTrapSize);
    }
    v.trap.photo = path;
    v.trap.on = true;
    const auto slash = path.find_last_of('/');
    return write(j, d, "Photo \u201c" + (slash == std::string::npos ? path : path.substr(slash + 1)) + "\u201d", v);
}
bool trap_on(DocJournal& j, Document& d, bool on) {
    View v = d.view();
    if (on && v.trap.photo.empty()) return false;   // nothing to trap with
    v.trap.on = on;
    return write(j, d, on ? "Orbit trap on" : "Orbit trap off", v);
}
bool trap_size(DocJournal& j, Document& d, double size) {
    View v = d.view();
    v.trap.size = std::clamp(size, kMinTrapSize, kMaxTrapSize);
    return write(j, d, "Trap size", v, "trapsize");
}
bool trap_here(DocJournal& j, Document& d) {
    View v = d.view();
    v.trap.x = v.cx;
    v.trap.y = v.cy;
    v.trap.size = std::clamp(v.span / 3.0, kMinTrapSize, kMaxTrapSize);
    return write(j, d, "Trap here", v);
}

// ── s006: the IFS ─────────────────────────────────────────────────────────
bool ifs_preset(DocJournal& j, Document& d, const std::string& name) {
    View v = d.view();
    v.ifs.maps = core::ifs_preset(name, v.ifs.frame_h).maps;
    return write(j, d, "Maps: " + name, v);
}
int ifs_add_map(DocJournal& j, Document& d) {
    View v = d.view();
    if (v.ifs.maps.size() >= kMaxMaps) return -1;
    v.ifs.maps.push_back(new_map(v.ifs));
    if (!write(j, d, "Add map", v)) return -1;
    return static_cast<int>(v.ifs.maps.size()) - 1;
}
bool ifs_remove_map(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.ifs.maps.size() || v.ifs.maps.size() <= 1) return false;   // never none
    v.ifs.maps.erase(v.ifs.maps.begin() + static_cast<std::ptrdiff_t>(i));
    return write(j, d, "Remove map", v);
}
bool ifs_set_map(DocJournal& j, Document& d, std::size_t i, const Map& m, const std::string& label) {
    View v = d.view();
    if (i >= v.ifs.maps.size()) return false;
    if (!(map_stretch(m) < 1.0)) return false;   // would not shrink: the picture would fly apart
    for (double x : {m.a, m.b, m.c, m.d, m.e, m.f}) if (!std::isfinite(x)) return false;
    v.ifs.maps[i] = m;
    return write(j, d, label, v, "map" + std::to_string(i));
}
bool decode_block(DocJournal& j, Document& d, int block) {
    View v = d.view();
    if (std::find(std::begin(kDecodeBlocks), std::end(kDecodeBlocks), block) == std::end(kDecodeBlocks)) return false;
    v.decode.block = block;
    return write(j, d, block == 4 ? "Fine blocks" : block == 8 ? "Medium blocks" : "Coarse blocks", v);
}
bool decode_iterations(DocJournal& j, Document& d, int n) {
    View v = d.view();
    v.decode.iterations = std::clamp(n, kMinDecodeIter, kMaxDecodeIter);
    return write(j, d, "Decode steps", v, "decodeiter");
}

bool land_style(DocJournal& j, Document& d, LandStyle s) {
    View v = d.view();
    v.land.style = s;
    return write(j, d, std::string(land_style_name(s)) + " land", v);
}
bool land_seed(DocJournal& j, Document& d, std::uint32_t seed) {
    View v = d.view();
    v.land.seed = seed;
    return write(j, d, "New land", v);
}
bool land_set(DocJournal& j, Document& d, const std::string& name, double x) {
    View v = d.view();
    Land& L = v.land;
    if (!std::isfinite(x)) return false;
    std::string label;
    if (name == "rough")        { L.rough  = std::clamp(x, 0.0, 1.0);   label = "Roughness"; }
    else if (name == "relief")  { L.relief = std::clamp(x, 0.3, 3.0);   label = "Mountain height"; }
    else if (name == "water")   { L.water  = std::clamp(x, 0.0, 0.9);   label = "Water level"; }
    else if (name == "snow")    { L.snow   = std::clamp(x, 0.0, 1.0);   label = "Snow line"; }
    else if (name == "sun_az")  { L.sun_az = std::fmod(std::fmod(x, 360.0) + 360.0, 360.0); label = "Sun direction"; }
    else if (name == "sun_el")  { L.sun_el = std::clamp(x, -5.0, 89.0); label = "Sun height"; }
    else if (name == "heading") { L.heading = std::fmod(std::fmod(x, 360.0) + 360.0, 360.0); label = "Turn"; }
    else if (name == "pitch")   { L.pitch  = std::clamp(x, -80.0, 60.0); label = "Look up / down"; }
    else if (name == "haze")    { L.haze   = std::clamp(x, 0.0, 1.0);   label = "Haze"; }
    else if (name == "follow")  { L.follow = std::clamp(x, 0.0, 1.0);   label = "Follow the photo"; }
    else if (name == "erosion") { L.erosion = std::clamp(x, 0.0, 1.0);  label = "Erosion"; }    // s015
    else if (name == "rivers")  { L.rivers = std::clamp(x, 0.0, 1.0);   label = "Rivers"; }
    else if (name == "clouds")  { L.clouds = std::clamp(x, 0.0, 1.0);   label = "Clouds"; }
    else return false;
    return write(j, d, label, v, "land" + name);
}
bool land_photo_colours(DocJournal& j, Document& d, bool on) {
    View v = d.view();
    v.land.photo_colours = on;
    return write(j, d, on ? "Colours from the photo" : "Natural colours", v);
}

bool space_seed(DocJournal& j, Document& d, std::uint32_t seed) {
    View v = d.view();
    v.space.seed = seed;
    return write(j, d, "New scene", v);
}
bool space_set(DocJournal& j, Document& d, const std::string& name, double x) {
    View v = d.view();
    Space& S = v.space;
    if (!std::isfinite(x)) return false;
    const double u = std::clamp(x, 0.0, 1.0);
    std::string label;
    if (name == "arms")       { S.arms = static_cast<int>(std::lround(std::clamp(x, 2.0, 6.0))); label = "Arms"; }   // s018
    else if (name == "sun")   { S.sun = std::fmod(std::fmod(x, 360.0) + 360.0, 360.0); label = "Sun"; }   // s019
    else if (name == "turn")  { S.turn = std::fmod(std::fmod(x, 360.0) + 360.0, 360.0); label = "Turn"; }
    else if (name == "twist") { S.twist = u; label = "Twist"; }
    else if (name == "tilt")  { S.tilt = u; label = "Tilt"; }
    else if (name == "gas")   { S.gas = u;   label = "Gas"; }
    else if (name == "dust")  { S.dust = u;  label = "Dust"; }
    else if (name == "stars") { S.stars = u; label = "Stars"; }
    else if (name == "swirl") { S.swirl = u; label = "Swirl"; }
    else if (name == "glow")  { S.glow = u;  label = "Glow"; }
    else if (name == "core")  { S.core = u;  label = "Young stars"; }
    else return false;
    return write(j, d, label, v, "space" + name);
}
bool space_kind(DocJournal& j, Document& d, SpaceKind k) {
    View v = d.view();
    v.space.kind = k;
    return write(j, d, std::string(space_kind_name(k)), v);
}
// s020: many planets, each its own.
int planet_add(DocJournal& j, Document& d) {
    View v = d.view();
    auto& ps = v.space.planets;
    if (ps.size() >= kMaxPlanets) return -1;
    Planet p;
    // The first in the middle; later ones smaller and to one side, round the
    // view, so a new planet never lands exactly on an old one.
    const std::size_t n = ps.size();
    static constexpr double sizes[] = {1.0, 0.45, 0.7, 0.3};
    static constexpr double spots[][2] = {{0, 0}, {-0.55, 0.25}, {0.55, -0.25}, {-0.5, -0.3}, {0.5, 0.3},
                                          {0, 0.35}, {0, -0.35}, {-0.7, 0}};
    p.x = v.cx + spots[n % 8][0] * v.span;
    p.y = v.cy + spots[n % 8][1] * v.span;
    p.r = std::clamp(0.3 * v.span * sizes[n % 4], kMinPlanet, kMaxPlanet);
    // A new surface each time, and a new kind round the list.
    std::uint32_t seed = v.space.seed * 7u + 1u;
    for (const auto& q : ps) seed = std::max(seed, q.seed + 1u);
    p.seed = seed;
    static constexpr PlanetKind kinds[] = {PlanetKind::Rocky, PlanetKind::Ocean, PlanetKind::Gas, PlanetKind::Ice};
    p.kind = kinds[ps.size() % 4];
    if (p.kind == PlanetKind::Gas) p.rings = 0.5;
    ps.push_back(p);
    return write(j, d, "Add planet", v) ? static_cast<int>(ps.size()) - 1 : -1;
}
bool planet_remove(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.space.planets.size()) return false;
    v.space.planets.erase(v.space.planets.begin() + static_cast<std::ptrdiff_t>(i));
    return write(j, d, "Remove planet", v);
}
bool planet_kind(DocJournal& j, Document& d, std::size_t i, PlanetKind k) {
    View v = d.view();
    if (i >= v.space.planets.size() || k == PlanetKind::None) return false;
    v.space.planets[i].kind = k;
    return write(j, d, std::string(planet_kind_name(k)) + " planet", v);
}
bool planet_set(DocJournal& j, Document& d, std::size_t i, const std::string& name, double x) {
    View v = d.view();
    if (i >= v.space.planets.size() || !std::isfinite(x)) return false;
    Planet& P = v.space.planets[i];
    std::string label;
    if (name == "size")       { P.r = std::clamp(x, kMinPlanet, kMaxPlanet); label = "Planet size"; }
    else if (name == "atmos") { P.atmos = std::clamp(x, 0.0, 1.0); label = "Atmosphere"; }
    else if (name == "rings") { P.rings = std::clamp(x, 0.0, 1.0); label = "Rings"; }
    else if (name == "ring_see") { P.ring_see = std::clamp(x, 0.0, 1.0); label = "Ring see-through"; }
    else if (name == "detail") { P.detail = std::clamp(x, 0.0, 1.0); label = "Planet detail"; }
    else if (name == "moon_angle" || name == "moon_dist") {   // s020: where the moon is, from the panel
        double mx = 0, my = 0, mr = 0;
        moon_spot(P, mx, my, mr);
        double ang = std::atan2(my - P.y, mx - P.x), dist = std::hypot(mx - P.x, my - P.y) / P.r;
        if (name == "moon_angle") { ang = x * std::numbers::pi / 180.0; label = "Moon angle"; }
        else                      { dist = std::clamp(x, 1.3, 12.0); label = "Moon distance"; }
        P.moon_dx = dist * std::cos(ang);
        P.moon_dy = dist * std::sin(ang);
        if (P.moon_dx == 0 && P.moon_dy == 0) P.moon_dx = 1e-9;   // (0,0) means the seed's spot
    }
    else return false;
    return write(j, d, label, v, "planet" + std::to_string(i) + name);
}
bool planet_moon(DocJournal& j, Document& d, std::size_t i, bool on) {
    View v = d.view();
    if (i >= v.space.planets.size()) return false;
    v.space.planets[i].moon = on;
    return write(j, d, on ? "A moon" : "No moon", v);
}
bool planet_here(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.space.planets.size()) return false;
    Planet& P = v.space.planets[i];
    P.x = v.cx; P.y = v.cy;
    P.r = std::clamp(0.3 * v.span, kMinPlanet, kMaxPlanet);
    return write(j, d, "Center planet", v);
}
void planet_drag_begin(DocJournal& j) { j.begin("Move planet", kIds); }
bool planet_move(DocJournal& j, Document& d, std::size_t i, double x, double y) {
    View v = d.view();
    if (i >= v.space.planets.size() || !std::isfinite(x) || !std::isfinite(y)) return false;
    v.space.planets[i].x = x;
    v.space.planets[i].y = y;
    return write(j, d, "Move planet", v, "planetmove" + std::to_string(i));
}
bool planet_drag_end(DocJournal& j) { return j.commit(); }
void moon_drag_begin(DocJournal& j) { j.begin("Move moon", kIds); }
bool moon_move(DocJournal& j, Document& d, std::size_t i, double x, double y) {
    View v = d.view();
    if (i >= v.space.planets.size() || !std::isfinite(x) || !std::isfinite(y)) return false;
    Planet& P = v.space.planets[i];
    double dx = (x - P.x) / P.r, dy = (y - P.y) / P.r;
    // Never inside the planet, never so far it leaves the picture's reach.
    const double d0 = std::hypot(dx, dy);
    const double want = std::clamp(d0, 1.3, 12.0);
    if (d0 < 1e-9) { dx = want; dy = 0; } else { dx *= want / d0; dy *= want / d0; }
    P.moon_dx = dx; P.moon_dy = dy;
    return write(j, d, "Move moon", v, "moonmove" + std::to_string(i));
}
void planet_drag_cancel(DocJournal& j) { j.cancel(); }
bool space_colours(DocJournal& j, Document& d, SpaceColours c) {
    View v = d.view();
    v.space.colours = c;
    return write(j, d, std::string(space_colours_name(c)) + " colours", v);
}
bool space_spikes(DocJournal& j, Document& d, bool on) {
    View v = d.view();
    v.space.spikes = on;
    return write(j, d, on ? "Star spikes" : "No star spikes", v);
}

bool space_custom(DocJournal& j, Document& d, int which, Rgb c) {
    View v = d.view();
    Rgb* slot = which == 0 ? &v.space.custom_ha : which == 1 ? &v.space.custom_o3 : which == 2 ? &v.space.custom_s2 : nullptr;
    if (!slot) return false;
    *slot = c;
    v.space.colours = SpaceColours::Custom;
    static const char* names[] = {"Hydrogen colour", "Oxygen colour", "Sulphur colour"};
    return write(j, d, names[which], v, "spacecustom" + std::to_string(which));
}

int figure_add(DocJournal& j, Document& d, const Figure& f) {
    View v = d.view();
    if (v.land.figures.size() >= kMaxFigures) return -1;
    if (!std::isfinite(f.x) || !std::isfinite(f.y) || !std::isfinite(f.size)) return -1;
    Figure g = f;
    g.size = std::clamp(g.size, kMinFigure, kMaxFigure);
    v.land.figures.push_back(g);
    if (!write(j, d, f.kind == FigureKind::Photo ? "Add the photo's person" : "Add a figure", v)) return -1;
    return static_cast<int>(v.land.figures.size()) - 1;
}
void figure_drag_begin(DocJournal& j) { j.begin("Move figure", kIds); }
bool figure_set(DocJournal& j, Document& d, std::size_t i, const Figure& f) {
    View v = d.view();
    if (i >= v.land.figures.size()) return false;
    if (!std::isfinite(f.x) || !std::isfinite(f.y) || !std::isfinite(f.size)) return false;
    Figure g = f;
    g.size = std::clamp(g.size, kMinFigure, kMaxFigure);
    v.land.figures[i] = g;
    return write(j, d, "Move figure", v, "figure" + std::to_string(i));
}
bool figure_drag_end(DocJournal& j) { return j.commit(); }
void figure_drag_cancel(DocJournal& j) { j.cancel(); }
bool figure_size(DocJournal& j, Document& d, std::size_t i, double size) {
    View v = d.view();
    if (i >= v.land.figures.size() || !std::isfinite(size)) return false;
    v.land.figures[i].size = std::clamp(size, kMinFigure, kMaxFigure);
    return write(j, d, "Figure size", v, "figsize" + std::to_string(i));
}
bool figure_flip(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.land.figures.size()) return false;
    v.land.figures[i].flip = !v.land.figures[i].flip;
    return write(j, d, "Mirror figure", v);
}
bool figure_remove(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.land.figures.size()) return false;
    v.land.figures.erase(v.land.figures.begin() + static_cast<std::ptrdiff_t>(i));
    return write(j, d, "Remove figure", v);
}
bool figures_clear(DocJournal& j, Document& d) {
    View v = d.view();
    if (v.land.figures.empty()) return false;
    v.land.figures.clear();
    return write(j, d, "Remove all figures", v);
}

bool blend_on(DocJournal& j, Document& d, bool on) {
    View v = d.view();
    v.blend.on = on;
    return write(j, d, on ? "Blend the photo in" : "Blend off", v);
}
bool blend_base(DocJournal& j, Document& d, MaskBase base) {
    View v = d.view();
    v.blend.base = base;
    return write(j, d, std::string("Mask from: ") + mask_base_name(base), v);
}
void stroke_begin(DocJournal& j, Document& d, const Stroke& brush, double u, double v) {
    j.begin(brush.fractal ? "Paint the fractal" : "Paint the photo back", kIds);
    View w = d.view();
    Stroke s = brush;
    s.radius = static_cast<float>(std::clamp(static_cast<double>(s.radius), kMinBrush, kMaxBrush));
    s.hardness = std::clamp(s.hardness, 0.0f, 1.0f);
    s.pts = {static_cast<float>(u), static_cast<float>(v)};
    w.blend.on = true;
    const std::string label = s.fractal ? "Paint the fractal" : "Paint the photo back";
    w.blend.strokes.push_back(std::move(s));
    write(j, d, label, w);
}
void stroke_to(DocJournal& j, Document& d, double u, double v) {
    View w = d.view();
    if (w.blend.strokes.empty() || !std::isfinite(u) || !std::isfinite(v)) return;
    auto& pts = w.blend.strokes.back().pts;
    if (pts.size() / 2 >= kMaxStrokePoints) return;
    pts.push_back(static_cast<float>(u));
    pts.push_back(static_cast<float>(v));
    write(j, d, w.blend.strokes.back().fractal ? "Paint the fractal" : "Paint the photo back", w);
}
bool stroke_end(DocJournal& j) { return j.commit(); }
void stroke_cancel(DocJournal& j) { j.cancel(); }
bool blend_clear(DocJournal& j, Document& d) {
    View v = d.view();
    v.blend.strokes.clear();
    return write(j, d, "Clear the mask", v);
}

int track_add_key(DocJournal& j, Document& d) {
    View v = d.view();
    const Key k = key_of(v);
    if (v.track.keys.size() >= kMaxKeys || (!v.track.keys.empty() && v.track.keys.back() == k)) return -1;
    v.track.keys.push_back(k);
    if (!write(j, d, "Add key " + std::to_string(v.track.keys.size()), v)) return -1;
    return static_cast<int>(v.track.keys.size()) - 1;
}
bool track_remove_key(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.track.keys.size()) return false;
    v.track.keys.erase(v.track.keys.begin() + static_cast<std::ptrdiff_t>(i));
    return write(j, d, "Remove key " + std::to_string(i + 1), v);
}
bool track_replace_key(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.track.keys.size()) return false;
    v.track.keys[i] = key_of(v);
    return write(j, d, "Set key " + std::to_string(i + 1), v);
}
bool track_move_key(DocJournal& j, Document& d, std::size_t i, int dir) {
    View v = d.view();
    const long long to = static_cast<long long>(i) + dir;
    if (i >= v.track.keys.size() || to < 0 || to >= static_cast<long long>(v.track.keys.size())) return false;
    std::swap(v.track.keys[i], v.track.keys[static_cast<std::size_t>(to)]);
    return write(j, d, "Move key " + std::to_string(i + 1), v);
}
bool track_speed(DocJournal& j, Document& d, double speed) {
    View v = d.view();
    if (!std::isfinite(speed)) return false;
    v.track.speed = std::clamp(speed, kMinFlightSpeed, kMaxFlightSpeed);
    return write(j, d, "Flight speed", v, "flightspeed");
}
bool track_loop(DocJournal& j, Document& d, bool on) {
    View v = d.view();
    v.track.loop = on;
    return write(j, d, on ? "Loop the flight" : "Fly once", v);
}
bool track_clear(DocJournal& j, Document& d) {
    View v = d.view();
    v.track.keys.clear();
    return write(j, d, "Clear the keys", v);
}

bool track_go_to(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.track.keys.size()) return false;
    const Key& k = v.track.keys[i];
    v.cx = k.cx; v.cy = k.cy; v.span = std::clamp(k.span, kMinSpan, kMaxSpan);
    v.jr = k.jr; v.ji = k.ji;
    if (v.family == Family::Landscape) { v.land.heading = k.heading; v.land.pitch = k.pitch; }   // s016
    return write(j, d, "Go to key " + std::to_string(i + 1), v);
}

bool track_random(DocJournal& j, Document& d, std::uint64_t seed) {
    View v = d.view();
    v.track = random_track(v, seed);
    return write(j, d, "Random flight", v);
}

bool ifs_flip(DocJournal& j, Document& d, std::size_t i) {
    View v = d.view();
    if (i >= v.ifs.maps.size()) return false;
    v.ifs.maps[i] = flipped(v.ifs.maps[i]);
    return write(j, d, "Flip map", v);
}
bool ifs_set_maps(DocJournal& j, Document& d, const std::vector<Map>& maps, const std::string& label) {
    View v = d.view();
    Ifs s = v.ifs;
    s.maps = maps;
    if (!ifs_ok(s)) return false;
    v.ifs = s;
    return write(j, d, label, v);
}
void map_drag_begin(DocJournal& j, const std::string& label) { j.begin(label, kIds); }
bool map_drag_end(DocJournal& j) { return j.commit(); }
void map_drag_cancel(DocJournal& j) { j.cancel(); }

bool ifs_colour(DocJournal& j, Document& d, Ifs::Colour c) {
    View v = d.view();
    v.ifs.colour = c;
    return write(j, d, c == Ifs::Colour::Photo ? "Colour from the photo" : "Colour by map", v);
}

bool palette_add_stop(DocJournal& j, Document& d) {
    return edit_palette(j, d, "Add colour stop", with_stop_added(d.view().palette));
}
bool palette_remove_stop(DocJournal& j, Document& d, std::size_t i) {
    return edit_palette(j, d, "Remove colour stop", with_stop_removed(d.view().palette, i));
}
bool palette_move_stop(DocJournal& j, Document& d, std::size_t i, double t) {
    return edit_palette(j, d, "Move colour stop", with_stop_moved(d.view().palette, i, t),
                        "stop:" + std::to_string(i));
}
bool palette_stop_colour(DocJournal& j, Document& d, std::size_t i, Rgb c) {
    return edit_palette(j, d, "Stop colour", with_stop_colour(d.view().palette, i, c));
}
bool palette_density(DocJournal& j, Document& d, double density) {
    return edit_palette(j, d, "Band density", with_density(d.view().palette, density), "density");
}
bool palette_inside(DocJournal& j, Document& d, Rgb c) {
    return edit_palette(j, d, "Inside colour", with_inside(d.view().palette, c));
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
        {"set_photo",      [](DocJournal& j, Document& d) { set_photo(j, d, "/tmp/photo.png"); }},
        {"trap_on",        [](DocJournal& j, Document& d) { set_photo(j, d, "/tmp/p.png"); trap_on(j, d, false); trap_on(j, d, true); }},
        {"trap_size",      [](DocJournal& j, Document& d) { trap_size(j, d, 0.3); }},
        {"trap_here",      [](DocJournal& j, Document& d) { zoom_at(j, d, 100, 100, W, H, 3.0); trap_here(j, d); }},
        {"ifs_preset",     [](DocJournal& j, Document& d) { ifs_preset(j, d, "Tree"); }},
        {"ifs_add_map",    [](DocJournal& j, Document& d) { ifs_add_map(j, d); }},
        {"ifs_remove_map", [](DocJournal& j, Document& d) { ifs_remove_map(j, d, 1); }},
        {"ifs_set_map",    [](DocJournal& j, Document& d) {
             Map m = d.view().ifs.maps[0]; m.e += 0.1; ifs_set_map(j, d, 0, m, "Move map"); }},
        {"ifs_colour",     [](DocJournal& j, Document& d) { ifs_colour(j, d, Ifs::Colour::Maps); }},
        {"ifs_flip",       [](DocJournal& j, Document& d) { ifs_flip(j, d, 2); }},
        {"decode_block",   [](DocJournal& j, Document& d) { decode_block(j, d, 16); }},
        {"decode_iterations", [](DocJournal& j, Document& d) { decode_iterations(j, d, 3); decode_iterations(j, d, 5); }},
        {"ifs_set_maps",   [](DocJournal& j, Document& d) {
             ifs_set_maps(j, d, core::ifs_preset("Quarters", d.view().ifs.frame_h).maps, "Auto-fit"); }},
        {"map_drag",       [](DocJournal& j, Document& d) {
             const Map m0 = d.view().ifs.maps[1];
             map_drag_begin(j, "Turn map");
             for (int k = 1; k <= 4; ++k) ifs_set_map(j, d, 1, turned(m0, 0.1 * k), "Turn map");
             map_drag_end(j); }},
        {"palette_add_stop",    [](DocJournal& j, Document& d) { palette_add_stop(j, d); }},
        {"palette_remove_stop", [](DocJournal& j, Document& d) { palette_remove_stop(j, d, 1); }},
        {"palette_move_stop",   [](DocJournal& j, Document& d) { palette_move_stop(j, d, 1, 0.25); }},
        {"palette_stop_colour", [](DocJournal& j, Document& d) { palette_stop_colour(j, d, 0, Rgb{1, 2, 3}); }},
        {"palette_density",     [](DocJournal& j, Document& d) { palette_density(j, d, 2.5); }},
        {"palette_inside",      [](DocJournal& j, Document& d) { palette_inside(j, d, Rgb{9, 9, 9}); }},
        {"blend_on",       [](DocJournal& j, Document& d) { blend_on(j, d, true); }},
        {"blend_base",     [](DocJournal& j, Document& d) { blend_base(j, d, MaskBase::Fractal); }},
        {"stroke",         [](DocJournal& j, Document& d) {
             Stroke b; b.radius = 0.1f;
             stroke_begin(j, d, b, 0.2, 0.3); stroke_to(j, d, 0.4, 0.35); stroke_to(j, d, 0.6, 0.5); stroke_end(j); }},
        {"blend_clear",    [](DocJournal& j, Document& d) {
             Stroke b; stroke_begin(j, d, b, 0.5, 0.5); stroke_end(j); blend_clear(j, d); }},
        {"track_add_key",  [](DocJournal& j, Document& d) { track_add_key(j, d); }},
        {"track_remove_key", [](DocJournal& j, Document& d) {
             track_add_key(j, d); zoom_at(j, d, 300, 200, W, H, 3.0); track_add_key(j, d); track_remove_key(j, d, 0); }},
        {"track_replace_key", [](DocJournal& j, Document& d) {
             track_add_key(j, d); zoom_at(j, d, 300, 200, W, H, 3.0); track_replace_key(j, d, 0); }},
        {"track_move_key", [](DocJournal& j, Document& d) {
             track_add_key(j, d); zoom_at(j, d, 300, 200, W, H, 3.0); track_add_key(j, d); track_move_key(j, d, 1, -1); }},
        {"track_speed",    [](DocJournal& j, Document& d) { track_speed(j, d, 2.5); }},
        {"track_loop",     [](DocJournal& j, Document& d) { track_loop(j, d, true); }},
        {"track_go_to",    [](DocJournal& j, Document& d) {
             zoom_at(j, d, 300, 200, W, H, 3.0); track_add_key(j, d); home(j, d); track_go_to(j, d, 0); }},
        {"track_random",   [](DocJournal& j, Document& d) { track_random(j, d, 42); }},
        {"track_clear",    [](DocJournal& j, Document& d) { track_add_key(j, d); track_clear(j, d); }},
        {"land_style",     [](DocJournal& j, Document& d) { set_family(j, d, Family::Landscape); land_style(j, d, LandStyle::Alien); }},
        {"land_seed",      [](DocJournal& j, Document& d) { land_seed(j, d, 77); }},
        {"land_set",       [](DocJournal& j, Document& d) { land_set(j, d, "water", 0.4); land_set(j, d, "water", 0.45); }},
        {"land_photo_colours", [](DocJournal& j, Document& d) { land_photo_colours(j, d, false); }},
        {"figure_add",     [](DocJournal& j, Document& d) { figure_add(j, d, Figure{FigureKind::Walking, 0.1, 0.5, 0.01, false}); }},
        {"figure_drag",    [](DocJournal& j, Document& d) {
             figure_add(j, d, Figure{});
             figure_drag_begin(j);
             for (int k = 1; k <= 3; ++k) { Figure f = d.view().land.figures[0]; f.x += 0.01 * k; figure_set(j, d, 0, f); }
             figure_drag_end(j); }},
        {"figure_size",    [](DocJournal& j, Document& d) { figure_add(j, d, Figure{}); figure_size(j, d, 0, 0.02); figure_size(j, d, 0, 0.03); }},
        {"figure_flip",    [](DocJournal& j, Document& d) { figure_add(j, d, Figure{}); figure_flip(j, d, 0); }},
        {"figure_remove",  [](DocJournal& j, Document& d) { figure_add(j, d, Figure{}); figure_add(j, d, Figure{}); figure_remove(j, d, 0); }},
        {"figures_clear",  [](DocJournal& j, Document& d) { figure_add(j, d, Figure{}); figures_clear(j, d); }},
        {"space_seed",     [](DocJournal& j, Document& d) { set_family(j, d, Family::Space); space_seed(j, d, 9); }},
        {"space_set",      [](DocJournal& j, Document& d) { space_set(j, d, "dust", 0.8); space_set(j, d, "dust", 0.9); }},
        {"space_colours",  [](DocJournal& j, Document& d) { space_colours(j, d, SpaceColours::Hubble); }},
        {"space_spikes",   [](DocJournal& j, Document& d) { space_spikes(j, d, false); }},
        {"space_kind",     [](DocJournal& j, Document& d) { space_kind(j, d, SpaceKind::Galaxy); }},
        {"space_arms",     [](DocJournal& j, Document& d) { space_set(j, d, "arms", 4); space_set(j, d, "tilt", 0.6); }},
        {"planet_add",     [](DocJournal& j, Document& d) { set_family(j, d, Family::Space); planet_add(j, d); }},
        {"planet_remove",  [](DocJournal& j, Document& d) { planet_add(j, d); planet_add(j, d); planet_remove(j, d, 0); }},
        {"planet_kind",    [](DocJournal& j, Document& d) { planet_add(j, d); planet_kind(j, d, 0, PlanetKind::Ice); }},
        {"planet_set",     [](DocJournal& j, Document& d) { planet_add(j, d); planet_set(j, d, 0, "rings", 0.4); planet_set(j, d, 0, "rings", 0.6); }},
        {"planet_moon",    [](DocJournal& j, Document& d) { planet_add(j, d); planet_moon(j, d, 0, true); }},
        {"planet_here",    [](DocJournal& j, Document& d) { planet_add(j, d); zoom_at(j, d, 300, 200, W, H, 3.0); planet_here(j, d, 0); }},
        {"planet_drag",    [](DocJournal& j, Document& d) {
             planet_add(j, d);
             planet_drag_begin(j);
             for (int k = 1; k <= 3; ++k) planet_move(j, d, 0, 0.1 * k, -0.05 * k);
             planet_drag_end(j); }},
        {"moon_drag",      [](DocJournal& j, Document& d) {
             planet_add(j, d); planet_moon(j, d, 0, true);
             moon_drag_begin(j);
             for (int k = 1; k <= 3; ++k) moon_move(j, d, 0, d.view().space.planets[0].x + 0.2 * k, d.view().space.planets[0].y);
             planet_drag_end(j); }},
        {"space_custom",   [](DocJournal& j, Document& d) { space_custom(j, d, 1, Rgb{10, 200, 90}); }},
        {"home",           [](DocJournal& j, Document& d) { zoom_at(j, d, 0, 0, W, H, 4.0); home(j, d); }},
    };
    return table;
}

}  // namespace doc
}  // namespace benoit::core
