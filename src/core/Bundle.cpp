#include "core/Bundle.hpp"
#include "core/Fractal.hpp"
#include "core/Palette.hpp"
#include "json.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace benoit::core {

namespace {
std::string hex(Rgb c) {
    char b[8];
    std::snprintf(b, sizeof b, "#%02x%02x%02x", c.r, c.g, c.b);
    return b;
}
std::optional<Rgb> unhex(const nlohmann::json& j) {
    if (!j.is_string()) return std::nullopt;
    const std::string s = j.get<std::string>();
    if (s.size() != 7 || s[0] != '#') return std::nullopt;
    unsigned r = 0, g = 0, b = 0;
    if (std::sscanf(s.c_str() + 1, "%2x%2x%2x", &r, &g, &b) != 3) return std::nullopt;
    return Rgb{static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b)};
}
bool finite_num(const nlohmann::json& j) { return j.is_number() && std::isfinite(j.get<double>()); }
template <class T>
void take(const nlohmann::json& o, const char* k, T& out) {
    if (!o.contains(k)) return;
    const auto& j = o[k];
    if constexpr (std::is_same_v<T, bool>) { if (j.is_boolean()) out = j.get<bool>(); }
    else if constexpr (std::is_same_v<T, std::string>) { if (j.is_string()) out = j.get<std::string>(); }
    else if constexpr (std::is_same_v<T, int>) { if (j.is_number_integer()) out = j.get<int>(); }
    else { if (finite_num(j)) out = j.get<double>(); }
}
bool palette_ok(const Palette& p) {
    if (p.stops.size() < 2 || p.stops.size() > kMaxStops || p.stops.front().t != 0.0) return false;
    for (std::size_t i = 1; i < p.stops.size(); ++i)
        if (!(p.stops[i].t > p.stops[i - 1].t) || p.stops[i].t >= 1.0) return false;
    return p.density >= kMinDensity && p.density <= kMaxDensity;
}
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

std::string encode_view(const View& v) {
    // ordered_json: the file reads in the order written -- format first.
    nlohmann::ordered_json j;
    j["format"]    = kBundleFormat;
    j["app"]       = "Benoit";
    j["family"]    = std::string(family_name(v.family));
    j["cx"] = v.cx;  j["cy"] = v.cy;  j["span"] = v.span;
    j["jr"] = v.jr;  j["ji"] = v.ji;
    j["max_iter"]  = v.max_iter;
    j["auto_iter"] = v.auto_iter;
    nlohmann::ordered_json p;
    p["name"] = v.palette.name;
    p["stops"] = nlohmann::ordered_json::array();
    for (const auto& s : v.palette.stops) p["stops"].push_back({s.t, hex(s.c)});
    p["inside"]  = hex(v.palette.inside);
    p["density"] = v.palette.density;
    j["palette"] = p;
    nlohmann::ordered_json t;
    t["on"] = v.trap.on;  t["photo"] = v.trap.photo;
    t["x"] = v.trap.x;    t["y"] = v.trap.y;  t["size"] = v.trap.size;
    j["trap"] = t;
    nlohmann::ordered_json f;   // s006
    f["frame_h"] = v.ifs.frame_h;
    f["colour"]  = v.ifs.colour == Ifs::Colour::Photo ? "photo" : "maps";
    f["maps"]    = nlohmann::ordered_json::array();
    for (const auto& m : v.ifs.maps) f["maps"].push_back({m.a, m.b, m.c, m.d, m.e, m.f});
    j["ifs"] = f;
    nlohmann::ordered_json dc;   // s007
    dc["block"] = v.decode.block;
    dc["iterations"] = v.decode.iterations;
    j["decode"] = dc;
    nlohmann::ordered_json bl;   // s008
    bl["on"] = v.blend.on;
    bl["base"] = v.blend.base == MaskBase::Photo ? "photo" : v.blend.base == MaskBase::Fractal ? "fractal" : "subject";
    bl["strokes"] = nlohmann::ordered_json::array();
    for (const auto& st : v.blend.strokes) {
        nlohmann::ordered_json o;
        o["fractal"] = st.fractal;
        o["radius"] = st.radius;
        o["hardness"] = st.hardness;
        o["pts"] = st.pts;
        bl["strokes"].push_back(o);
    }
    j["blend"] = bl;
    nlohmann::ordered_json tr;   // s010
    tr["speed"] = v.track.speed;
    tr["loop"]  = v.track.loop;
    tr["keys"]  = nlohmann::ordered_json::array();
    for (const auto& k : v.track.keys) tr["keys"].push_back({k.cx, k.cy, k.span, k.jr, k.ji, k.heading, k.pitch});
    j["track"] = tr;
    nlohmann::ordered_json ld;   // s013
    ld["style"] = std::string(land_style_name(v.land.style));
    ld["seed"] = v.land.seed;
    ld["rough"] = v.land.rough;   ld["relief"] = v.land.relief;
    ld["water"] = v.land.water;   ld["snow"] = v.land.snow;
    ld["sun_az"] = v.land.sun_az; ld["sun_el"] = v.land.sun_el;
    ld["heading"] = v.land.heading; ld["pitch"] = v.land.pitch;
    ld["haze"] = v.land.haze;     ld["follow"] = v.land.follow;
    ld["photo_colours"] = v.land.photo_colours;
    ld["erosion"] = v.land.erosion; ld["rivers"] = v.land.rivers; ld["clouds"] = v.land.clouds;   // s015
    ld["figures"] = nlohmann::ordered_json::array();   // s014: [kind, x, y, size, flip]
    for (const auto& f : v.land.figures)
        ld["figures"].push_back({std::string(figure_kind_name(f.kind)), f.x, f.y, f.size, f.flip});
    j["land"] = ld;
    nlohmann::ordered_json sp;   // s017
    sp["kind"] = std::string(space_kind_name(v.space.kind));
    sp["seed"] = v.space.seed;
    sp["gas"] = v.space.gas;     sp["dust"] = v.space.dust;   sp["stars"] = v.space.stars;
    sp["swirl"] = v.space.swirl; sp["glow"] = v.space.glow;   sp["core"] = v.space.core;
    sp["colours"] = std::string(space_colours_name(v.space.colours));
    sp["spikes"] = v.space.spikes;
    sp["arms"] = v.space.arms;   sp["twist"] = v.space.twist;   // s018
    sp["tilt"] = v.space.tilt;   sp["turn"] = v.space.turn;
    sp["sun"] = v.space.sun;   // s019
    sp["planets"] = nlohmann::ordered_json::array();   // s020: [kind, x, y, r, atmos, rings, moon, seed, ring_see, moon_dx, moon_dy, detail]
    for (const auto& p : v.space.planets)
        sp["planets"].push_back({std::string(planet_kind_name(p.kind)), p.x, p.y, p.r, p.atmos, p.rings, p.moon, p.seed, p.ring_see, p.moon_dx, p.moon_dy, p.detail});
    for (auto [name, c] : {std::pair<const char*, Rgb>{"custom_ha", v.space.custom_ha}, {"custom_o3", v.space.custom_o3},
                           {"custom_s2", v.space.custom_s2}})
        sp[name] = {c.r, c.g, c.b};
    j["space"] = sp;
    return j.dump(2) + "\n";
}

std::optional<View> decode_view(const std::string& text, std::string* error) {
    const auto fail = [&](const std::string& why) -> std::optional<View> {
        if (error) *error = why;
        return std::nullopt;
    };
    nlohmann::json j;
    try { j = nlohmann::json::parse(text); } catch (const std::exception&) { return fail("view.json is not valid JSON"); }
    if (!j.is_object()) return fail("view.json is not a view");
    int format = 0;
    take(j, "format", format);
    if (format < 1) return fail("view.json has no format number");
    if (format > kBundleFormat) return fail("saved by a newer Benoit (format " + std::to_string(format) + ")");

    View v;
    std::string fam;
    take(j, "family", fam);
    bool known = false;
    for (auto f : families())
        if (family_name(f) == fam) { v.family = f; known = true; }
    if (!known) return fail("unknown family “" + fam + "”");
    take(j, "cx", v.cx);  take(j, "cy", v.cy);
    double span = -1;
    take(j, "span", span);
    if (!(span > 0)) return fail("the view has no size");
    v.span = std::clamp(span, kMinSpan, kMaxSpan);
    take(j, "jr", v.jr);  take(j, "ji", v.ji);
    take(j, "max_iter", v.max_iter);
    v.max_iter = std::clamp(v.max_iter, kMinIter, kMaxIter);
    take(j, "auto_iter", v.auto_iter);

    if (j.contains("palette") && j["palette"].is_object()) {
        const auto& p = j["palette"];
        Palette pal;
        take(p, "name", pal.name);
        if (p.contains("stops") && p["stops"].is_array())
            for (const auto& s : p["stops"]) {
                if (!s.is_array() || s.size() != 2 || !finite_num(s[0])) { pal.stops.clear(); break; }
                const auto c = unhex(s[1]);
                if (!c) { pal.stops.clear(); break; }
                pal.stops.push_back({s[0].get<double>(), *c});
            }
        if (p.contains("inside")) { if (auto c = unhex(p["inside"])) pal.inside = *c; }
        take(p, "density", pal.density);
        v.palette = palette_ok(pal) ? pal : palette_named(pal.name);
    }
    if (j.contains("trap") && j["trap"].is_object()) {
        const auto& t = j["trap"];
        take(t, "on", v.trap.on);
        take(t, "photo", v.trap.photo);
        take(t, "x", v.trap.x);
        take(t, "y", v.trap.y);
        take(t, "size", v.trap.size);
        v.trap.size = std::clamp(v.trap.size, kMinTrapSize, kMaxTrapSize);
        if (v.trap.photo.empty()) v.trap.on = false;
    }
    if (j.contains("ifs") && j["ifs"].is_object()) {   // s006; absent in s005 files
        const auto& f = j["ifs"];
        Ifs s;
        take(f, "frame_h", s.frame_h);
        s.frame_h = std::clamp(s.frame_h, kMinFrameH, kMaxFrameH);
        std::string c = "photo";
        take(f, "colour", c);
        s.colour = c == "maps" ? Ifs::Colour::Maps : Ifs::Colour::Photo;
        if (f.contains("maps") && f["maps"].is_array())
            for (const auto& m : f["maps"]) {
                if (!m.is_array() || m.size() != 6) { s.maps.clear(); break; }
                bool ok = true;
                for (const auto& x : m) ok = ok && finite_num(x);
                if (!ok) { s.maps.clear(); break; }
                s.maps.push_back({m[0].get<double>(), m[1].get<double>(), m[2].get<double>(),
                                  m[3].get<double>(), m[4].get<double>(), m[5].get<double>()});
            }
        // Maps that would not draw (none, too many, one that grows) -> the fern.
        v.ifs = ifs_ok(s) ? s : ifs_preset("Fern", s.frame_h);
        v.ifs.colour = s.colour;
    }
    if (j.contains("decode") && j["decode"].is_object()) {   // s007
        const auto& dc = j["decode"];
        int b = v.decode.block, it = v.decode.iterations;
        take(dc, "block", b);
        take(dc, "iterations", it);
        if (std::find(std::begin(kDecodeBlocks), std::end(kDecodeBlocks), b) != std::end(kDecodeBlocks)) v.decode.block = b;
        v.decode.iterations = std::clamp(it, kMinDecodeIter, kMaxDecodeIter);
    }
    if (j.contains("space") && j["space"].is_object()) {   // s017
        const auto& sp = j["space"];
        Space& S = v.space;
        std::string k, c;
        take(sp, "kind", k);
        space_kind_from_name(k, S.kind);
        take(sp, "colours", c);
        space_colours_from_name(c, S.colours);
        double seed = S.seed;
        take(sp, "seed", seed);
        S.seed = static_cast<std::uint32_t>(std::clamp(seed, 0.0, 4294967295.0));
        for (auto [name, field] : {std::pair<const char*, double*>{"gas", &S.gas}, {"dust", &S.dust}, {"stars", &S.stars},
                                   {"swirl", &S.swirl}, {"glow", &S.glow}, {"core", &S.core}}) {
            take(sp, name, *field);
            *field = std::clamp(*field, 0.0, 1.0);
        }
        take(sp, "spikes", S.spikes);
        double arms = S.arms;   // s018
        take(sp, "arms", arms);
        S.arms = static_cast<int>(std::lround(std::clamp(arms, 2.0, 6.0)));
        take(sp, "twist", S.twist); S.twist = std::clamp(S.twist, 0.0, 1.0);
        take(sp, "tilt", S.tilt);   S.tilt = std::clamp(S.tilt, 0.0, 1.0);
        take(sp, "turn", S.turn);   S.turn = std::fmod(std::fmod(S.turn, 360.0) + 360.0, 360.0);
        take(sp, "sun", S.sun);   // s019
        S.sun = std::fmod(std::fmod(S.sun, 360.0) + 360.0, 360.0);
        S.planets.clear();
        std::string pk;   // s019's one planet, saved before s020
        take(sp, "planet", pk);
        PlanetKind k1 = PlanetKind::None;
        if (planet_kind_from_name(pk, k1) && k1 != PlanetKind::None) {
            Planet p;
            p.kind = k1;
            take(sp, "planet_x", p.x); take(sp, "planet_y", p.y); take(sp, "planet_r", p.r);
            take(sp, "atmos", p.atmos); take(sp, "rings", p.rings); take(sp, "moon", p.moon);
            p.seed = S.seed;
            S.planets.push_back(p);
        }
        if (sp.contains("planets") && sp["planets"].is_array())   // s020
            for (const auto& o : sp["planets"]) {
                if (!o.is_array() || o.size() < 8 || !o[0].is_string() || S.planets.size() >= kMaxPlanets) continue;
                bool ok = true;
                for (int i = 1; i <= 5; ++i) ok = ok && finite_num(o[i]);
                if (!ok || !o[6].is_boolean() || !finite_num(o[7])) continue;
                Planet p;
                if (!planet_kind_from_name(o[0].get<std::string>(), p.kind) || p.kind == PlanetKind::None) continue;
                p.x = o[1].get<double>(); p.y = o[2].get<double>(); p.r = o[3].get<double>();
                p.atmos = o[4].get<double>(); p.rings = o[5].get<double>(); p.moon = o[6].get<bool>();
                p.seed = static_cast<std::uint32_t>(std::clamp(o[7].get<double>(), 0.0, 4294967295.0));
                if (o.size() > 8 && finite_num(o[8])) p.ring_see = o[8].get<double>();
                if (o.size() > 10 && finite_num(o[9]) && finite_num(o[10])) {
                    p.moon_dx = std::clamp(o[9].get<double>(), -12.0, 12.0);
                    p.moon_dy = std::clamp(o[10].get<double>(), -12.0, 12.0);
                }
                if (o.size() > 11 && finite_num(o[11])) p.detail = std::clamp(o[11].get<double>(), 0.0, 1.0);
                S.planets.push_back(p);
            }
        for (auto& p : S.planets) {
            p.ring_see = std::clamp(p.ring_see, 0.0, 1.0);
            p.r = std::clamp(p.r, kMinPlanet, kMaxPlanet);
            p.atmos = std::clamp(p.atmos, 0.0, 1.0);
            p.rings = std::clamp(p.rings, 0.0, 1.0);
        }
        for (auto [name, c] : {std::pair<const char*, Rgb*>{"custom_ha", &S.custom_ha}, {"custom_o3", &S.custom_o3},
                               {"custom_s2", &S.custom_s2}})
            if (sp.contains(name) && sp[name].is_array() && sp[name].size() == 3 && finite_num(sp[name][0]) &&
                finite_num(sp[name][1]) && finite_num(sp[name][2]))
                *c = {static_cast<std::uint8_t>(std::clamp(sp[name][0].get<double>(), 0.0, 255.0)),
                      static_cast<std::uint8_t>(std::clamp(sp[name][1].get<double>(), 0.0, 255.0)),
                      static_cast<std::uint8_t>(std::clamp(sp[name][2].get<double>(), 0.0, 255.0))};
    }
    if (j.contains("land") && j["land"].is_object()) {   // s013
        const auto& ld = j["land"];
        Land& L = v.land;
        std::string st = "Ridged";
        take(ld, "style", st);
        L.style = st == "Rolling" ? LandStyle::Rolling : st == "Alien" ? LandStyle::Alien : LandStyle::Ridged;
        double seed = L.seed;
        take(ld, "seed", seed);
        L.seed = static_cast<std::uint32_t>(std::clamp(seed, 0.0, 4294967295.0));
        take(ld, "rough", L.rough);     L.rough = std::clamp(L.rough, 0.0, 1.0);
        take(ld, "relief", L.relief);   L.relief = std::clamp(L.relief, 0.3, 3.0);
        take(ld, "water", L.water);     L.water = std::clamp(L.water, 0.0, 0.9);
        take(ld, "snow", L.snow);       L.snow = std::clamp(L.snow, 0.0, 1.0);
        take(ld, "sun_az", L.sun_az);   L.sun_az = std::fmod(std::fmod(L.sun_az, 360.0) + 360.0, 360.0);
        take(ld, "sun_el", L.sun_el);   L.sun_el = std::clamp(L.sun_el, -5.0, 89.0);
        take(ld, "heading", L.heading); L.heading = std::fmod(std::fmod(L.heading, 360.0) + 360.0, 360.0);
        take(ld, "pitch", L.pitch);     L.pitch = std::clamp(L.pitch, -80.0, 60.0);
        take(ld, "haze", L.haze);       L.haze = std::clamp(L.haze, 0.0, 1.0);
        take(ld, "follow", L.follow);   L.follow = std::clamp(L.follow, 0.0, 1.0);
        take(ld, "photo_colours", L.photo_colours);
        // s015: a land saved before there was weather keeps its old look.
        L.erosion = L.rivers = L.clouds = 0;
        take(ld, "erosion", L.erosion); L.erosion = std::clamp(L.erosion, 0.0, 1.0);
        take(ld, "rivers", L.rivers);   L.rivers = std::clamp(L.rivers, 0.0, 1.0);
        take(ld, "clouds", L.clouds);   L.clouds = std::clamp(L.clouds, 0.0, 1.0);
        if (ld.contains("figures") && ld["figures"].is_array())
            for (const auto& o : ld["figures"]) {
                if (!o.is_array() || o.size() < 4 || !o[0].is_string() || L.figures.size() >= kMaxFigures) continue;
                if (!finite_num(o[1]) || !finite_num(o[2]) || !finite_num(o[3])) continue;
                Figure f;
                const std::string k = o[0].get<std::string>();
                for (FigureKind fk : {FigureKind::Photo, FigureKind::Standing, FigureKind::Walking, FigureKind::Traveller})
                    if (figure_kind_name(fk) == k) f.kind = fk;
                f.x = o[1].get<double>(); f.y = o[2].get<double>();
                f.size = std::clamp(o[3].get<double>(), kMinFigure, kMaxFigure);
                f.flip = o.size() > 4 && o[4].is_boolean() && o[4].get<bool>();
                L.figures.push_back(f);
            }
    }
    if (j.contains("blend") && j["blend"].is_object()) {   // s008
        const auto& bl = j["blend"];
        take(bl, "on", v.blend.on);
        std::string base = "subject";
        take(bl, "base", base);
        v.blend.base = base == "photo" ? MaskBase::Photo : base == "fractal" ? MaskBase::Fractal : MaskBase::Subject;
        if (bl.contains("strokes") && bl["strokes"].is_array())
            for (const auto& o : bl["strokes"]) {
                if (!o.is_object() || !o.contains("pts") || !o["pts"].is_array()) continue;
                Stroke st;
                take(o, "fractal", st.fractal);
                double r = st.radius, hd = st.hardness;
                take(o, "radius", r);
                take(o, "hardness", hd);
                if (!std::isfinite(r) || !std::isfinite(hd)) continue;
                st.radius = static_cast<float>(std::clamp(r, kMinBrush, kMaxBrush));
                st.hardness = static_cast<float>(std::clamp(hd, 0.0, 1.0));
                bool ok = o["pts"].size() % 2 == 0 && !o["pts"].empty() && o["pts"].size() / 2 <= kMaxStrokePoints;
                for (const auto& x : o["pts"]) ok = ok && finite_num(x);
                if (!ok) continue;
                for (const auto& x : o["pts"]) st.pts.push_back(static_cast<float>(x.get<double>()));
                v.blend.strokes.push_back(std::move(st));
            }
    }
    if (j.contains("track") && j["track"].is_object()) {   // s010
        const auto& tr = j["track"];
        take(tr, "speed", v.track.speed);
        v.track.speed = std::clamp(v.track.speed, kMinFlightSpeed, kMaxFlightSpeed);
        take(tr, "loop", v.track.loop);
        if (tr.contains("keys") && tr["keys"].is_array())
            for (const auto& k : tr["keys"]) {
                if (!k.is_array() || (k.size() != 5 && k.size() != 7) || v.track.keys.size() >= kMaxKeys) continue;   // s016: + heading, pitch
                bool ok = true;
                for (const auto& x : k) ok = ok && finite_num(x);
                if (!ok || !(k[2].get<double>() > 0)) continue;
                v.track.keys.push_back({k[0].get<double>(), k[1].get<double>(),
                                        std::clamp(k[2].get<double>(), kMinSpan, kMaxSpan),
                                        k[3].get<double>(), k[4].get<double>(),
                                        k.size() == 7 ? std::fmod(std::fmod(k[5].get<double>(), 360.0) + 360.0, 360.0) : 0.0,
                                        k.size() == 7 ? std::clamp(k[6].get<double>(), -80.0, 60.0) : 0.0});
            }
    }
    return v;
}

std::string bundle_path(const std::string& chosen) {
    std::string p = chosen;
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    const std::string ext = kBundleExt;
    if (p.size() >= ext.size() && lower(p.substr(p.size() - ext.size())) == ext) return p;
    return p + ext;
}

bool is_bundle(const std::string& dir) {
    std::error_code ec;
    return fs::is_regular_file(fs::path(dir) / kViewFile, ec);
}

std::string bundle_name(const std::string& dir) {
    fs::path p(dir);
    if (!p.has_filename()) p = p.parent_path();
    std::string n = p.filename().string();
    const std::string ext = kBundleExt;
    if (n.size() > ext.size() && lower(n.substr(n.size() - ext.size())) == ext) n.resize(n.size() - ext.size());
    return n;
}

BundleResult save_bundle(const std::string& dir_in, const View& v) {
    BundleResult r;
    r.view = v;
    const fs::path dir(dir_in);
    std::error_code ec;
    if (fs::exists(dir, ec) && !fs::is_directory(dir, ec)) { r.error = "a file is in the way"; return r; }
    if (fs::is_directory(dir, ec) && !is_bundle(dir_in) && !fs::is_empty(dir, ec)) {
        r.error = "that folder is not empty and is not a Benoit bundle";
        return r;
    }
    fs::create_directories(dir, ec);
    if (ec) { r.error = "could not make the folder: " + ec.message(); return r; }

    View disk = v;   // trap.photo as written to view.json
    if (!v.trap.photo.empty()) {
        const fs::path src(v.trap.photo);
        const std::string ext = lower(src.extension().string());
        const fs::path dst = dir / ("photo" + ext);
        std::error_code e2;
        const bool inside = fs::equivalent(src, dst, e2);
        if (!inside) {
            if (fs::is_regular_file(src, e2)) {
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, e2);
                if (e2) { r.error = "could not copy the photo: " + e2.message(); return r; }
            } else {
                r.note = "the photo " + src.filename().string() + " was missing, so it is not in the bundle";
            }
        }
        if (r.note.empty()) {
            disk.trap.photo = dst.filename().string();
            r.view.trap.photo = fs::absolute(dst, e2).lexically_normal().string();
            // Older photos (another extension) would only confuse a reader.
            for (const auto& e : fs::directory_iterator(dir, e2)) {
                const auto name = e.path().filename().string();
                if (name.rfind("photo.", 0) == 0 && e.path().filename() != dst.filename())
                    fs::remove(e.path(), e2);
            }
        }
    }
    const fs::path tmp = dir / (std::string(kViewFile) + ".tmp");
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) { r.error = "could not write view.json"; return r; }
        f << encode_view(disk);
        f.flush();
        if (!f) { r.error = "could not write view.json"; fs::remove(tmp, ec); return r; }
    }
    fs::rename(tmp, dir / kViewFile, ec);
    if (ec) { r.error = "could not write view.json: " + ec.message(); fs::remove(tmp, ec); return r; }
    r.ok = true;
    return r;
}

BundleResult load_bundle(const std::string& dir_in) {
    BundleResult r;
    const fs::path dir(dir_in);
    std::ifstream f(dir / kViewFile, std::ios::binary);
    if (!f) { r.error = "no view.json in that folder -- not a Benoit bundle"; return r; }
    std::stringstream ss;
    ss << f.rdbuf();
    std::string why;
    auto v = decode_view(ss.str(), &why);
    if (!v) { r.error = why; return r; }
    if (!v->trap.photo.empty()) {
        fs::path p(v->trap.photo);
        if (p.is_relative()) p = dir / p;
        std::error_code ec;
        v->trap.photo = fs::absolute(p, ec).lexically_normal().string();
        if (!fs::is_regular_file(v->trap.photo, ec))
            r.note = "the photo " + p.filename().string() + " is missing";
    }
    r.view = *v;
    r.ok = true;
    return r;
}

}  // namespace benoit::core
