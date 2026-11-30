// benoit_selftest -- the headless core harness.
//
// A seed is only trustworthy if its paradigms are EXERCISED, not just described
// (CANON: "a claim in the doc isn't a fact until a consumer exercises it"). This
// runs the GTK-free core with no display, so a future you can trust the pump and
// the mapping before wiring any widget on top:
//   * Recents  -- move-to-front + trim + the JSON round-trip with stale-prune;
//   * TextMap  -- forward(selection) -> inverse(map_range) round-trips byte-exact
//                 across single-line / multi-line / cross-paragraph / UTF-8, and
//                 chrome lines are never landed on.
//
//   cmake --build build --target benoit_selftest && ./build/benoit_selftest

#include "core/Drawers.hpp"
#include "core/Fractal.hpp"
#include "core/Palette.hpp"
#include "core/Render.hpp"
#include "core/View.hpp"
#include "core/Recents.hpp"
#include "core/Shortcuts.hpp"
#include "core/Stones.hpp"
#include "core/Undo.hpp"
#include "core/TextMap.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace core = benoit::core;

namespace {
int g_pass = 0, g_fail = 0;
void check(const std::string& name, bool ok, const std::string& detail = "") {
    if (ok) { ++g_pass; std::cout << "  PASS  " << name; }
    else    { ++g_fail; std::cout << "  FAIL  " << name; }
    if (!detail.empty()) std::cout << "  (" << detail << ")";
    std::cout << "\n";
}

// The FORWARD mapping, mirroring what a viewer's selection() would do: a
// (al,ac)-(cl,cc) mark -> V byte endpoints -> codepoint range + quote. Returns
// the byte endpoints too, so the round-trip through map_range can be exact.
struct Fwd { int cp_start, cp_end, bstart, bend; std::string quote, V; };
Fwd forward(const std::vector<core::FlatLine>& flat, int al, int ac, int cl, int cc) {
    std::vector<int> off;
    std::string V = core::visible_text(flat, off);
    int bstart = off[static_cast<std::size_t>(al)] +
                 std::min(ac, static_cast<int>(flat[static_cast<std::size_t>(al)].text.size()));
    int bend   = off[static_cast<std::size_t>(cl)] +
                 std::min(cc, static_cast<int>(flat[static_cast<std::size_t>(cl)].text.size()));
    std::string quote = V.substr(static_cast<std::size_t>(bstart),
                                 static_cast<std::size_t>(bend - bstart));
    int cps = core::utf8_length(V.substr(0, static_cast<std::size_t>(bstart)));
    int cpe = cps + core::utf8_length(quote);
    return {cps, cpe, bstart, bend, quote, V};
}

// Assert map_range inverts forward(): endpoints mapped back through byte_off
// reproduce the forward byte endpoints and reconstruct the same quote.
void roundtrip(const std::vector<core::FlatLine>& flat,
               int al, int ac, int cl, int cc, const std::string& what) {
    Fwd f = forward(flat, al, ac, cl, cc);
    std::vector<int> off;
    (void)core::visible_text(flat, off);
    core::LineCol s, e;
    const bool ok = core::map_range(flat, f.cp_start, f.cp_end, s, e);
    check("textmap: " + what + " maps", ok);
    if (!ok) return;
    const int rb0 = off[static_cast<std::size_t>(s.line)] + s.col;
    const int rb1 = off[static_cast<std::size_t>(e.line)] + e.col;
    check("textmap: " + what + " round-trips byte-exact",
          rb0 == f.bstart && rb1 == f.bend,
          std::to_string(rb0) + "," + std::to_string(rb1) +
          " vs " + std::to_string(f.bstart) + "," + std::to_string(f.bend));
    check("textmap: " + what + " reconstructs quote",
          f.V.substr(static_cast<std::size_t>(rb0),
                     static_cast<std::size_t>(rb1 - rb0)) == f.quote);
}
}  // namespace

int main() {
    std::cout << "benoit_selftest -- the fractal model, undo, recents, textmap, shortcuts\n";

    // ── Undo -- the one door, two pictures, gestures, merging (s046) ──────────
    {
        std::cout << "\n-- undo --\n";
        using core::Stones;
        using core::Stone;
        using Clock = core::StoneJournal::Clock;
        using SnapMap = std::vector<std::pair<std::string, Stone>>;
        const auto snap = [](const Stones& s) {
            SnapMap out;
            for (const auto& id : s.ids()) out.emplace_back(id, *s.get(id));
            return out;
        };
        const auto names = [](const Stones& s) {
            std::string out;
            for (const auto& id : s.ids()) out += s.get(id)->name + ",";
            return out;
        };
        // A fixture: three stones, LOADED (not a user choice -- not undoable).
        struct Fix {
            Stones s;
            core::StoneJournal j{s};
            std::vector<std::string> sel;
            Fix() {
                s.set_door([this] { return j.open(); });
                j.set_selection_source([this] { return sel; });
                Stones::Loading load(s);
                for (const char* n : {"Ruby", "Jade", "Onyx"}) {
                    const auto id = s.fresh_id();
                    s.put(id, Stone{n, 3, s.pos_after({})});
                }
            }
        };

        // THE GATE. Every verb the page offers, from a fresh fixture: nothing
        // written with the door shut; at least one step; undoing them all puts
        // the model back exactly; redoing them all reproduces the result.
        for (const auto& v : core::stones::verbs()) {
            Fix f;
            const auto first = f.s.ids().front();
            const auto before = snap(f.s);
            v.run(f.j, f.s, first);
            const auto after = snap(f.s);
            const auto steps = f.j.size();
            check("gate/" + v.name + ": through the one door", f.s.strays() == 0,
                  std::to_string(f.s.strays()) + " stray write(s)");
            check("gate/" + v.name + ": is a step", steps > 0 && !(after == before));
            for (std::size_t i = 0; i < steps; ++i) f.j.undo();
            check("gate/" + v.name + ": undo puts it back exactly", snap(f.s) == before);
            for (std::size_t i = 0; i < steps; ++i) f.j.redo();
            check("gate/" + v.name + ": redo reproduces it", snap(f.s) == after);
        }
        {   // ...and the gate bites: a write around the door is counted.
            Fix f;
            const auto id = f.s.ids().front();
            f.s.put(id, Stone{"sneaky", 3, 0.5});
            check("gate: a write around the door is a stray", f.s.strays() == 1);
        }

        {   // Delete comes back whole, in its place, under its id, selected.
            Fix f;
            const auto ids = f.s.ids();
            f.sel = {ids[1]};
            core::stones::remove(f.j, f.s, ids[1]);
            f.sel = {ids[2]};      // the UI selects the neighbour...
            f.j.reselect(f.sel);   // ...and tells the step
            check("delete: gone", names(f.s) == "Ruby,Onyx,", names(f.s));
            check("delete: the label names it", f.j.undo_label() == "Delete “Jade”", f.j.undo_label());
            const auto r = f.j.undo();
            check("delete: undo -- back in its place", names(f.s) == "Ruby,Jade,Onyx,", names(f.s));
            check("delete: undo -- the same id", f.s.ids()[1] == ids[1]);
            check("delete: undo hands back its selection", r.selection == std::vector<std::string>{ids[1]});
            const auto r2 = f.j.redo();
            check("delete: redo -- gone again, the neighbour selected",
                  names(f.s) == "Ruby,Onyx," && r2.selection == std::vector<std::string>{ids[2]});
        }

        {   // Created records: undo removes, redo brings back the same id.
            Fix f;
            const auto first = f.s.ids()[0];
            const auto made = core::stones::add(f.j, f.s, "Opal", first);
            check("add: just after the one given", names(f.s) == "Ruby,Opal,Jade,Onyx,", names(f.s));
            f.j.undo();
            check("add: undone", !f.s.get(made));
            f.j.redo();
            check("add: redone, same id, same place", f.s.get(made) && names(f.s) == "Ruby,Opal,Jade,Onyx,");
        }

        {   // A no-op is not a step.
            Fix f;
            const auto id = f.s.ids()[0];
            core::stones::rename(f.j, f.s, id, "Ruby");
            core::stones::remove(f.j, f.s, "nope");
            core::stones::move_up(f.j, f.s, id);   // already first
            check("no-op: nothing kept", f.j.size() == 0 && !f.j.can_undo());
        }

        {   // Merging: arrows on the slider fold into one step inside the window.
            Fix f;
            const auto id = f.s.ids()[0];
            const auto t0 = Clock::now();
            core::stones::resize(f.j, f.s, id, 4);
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 5; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::milliseconds(400));
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 6; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::milliseconds(800));
            check("merge: three presses, one step", f.j.size() == 1, std::to_string(f.j.size()));
            f.j.run("Size", {id}, [&] { auto v = *f.s.get(id); v.size = 7; f.s.put(id, v); }, "size:" + id,
                    t0 + std::chrono::seconds(10));
            check("merge: after the window, a new step", f.j.size() == 2);
            f.j.undo();
            f.j.undo();
            check("merge: two undos, back to the start", f.s.get(id)->size == 3);
            // Another stone's key never merges into this one's step.
            Fix g;
            const auto a = g.s.ids()[0], b = g.s.ids()[1];
            core::stones::resize(g.j, g.s, a, 5);
            core::stones::resize(g.j, g.s, b, 5);
            check("merge: a different key is a different step", g.j.size() == 2);
            // Nor into a step that was undone.
            core::stones::resize(g.j, g.s, b, 6);
            g.j.undo();
            core::stones::resize(g.j, g.s, b, 7);
            check("merge: never into an undone step", g.j.size() == 2 && g.j.can_undo() && !g.j.can_redo());
            // Back to where it started inside the window: the step goes away.
            Fix h;
            const auto c = h.s.ids()[0];
            core::stones::resize(h.j, h.s, c, 4);
            core::stones::resize(h.j, h.s, c, 3);
            check("merge: there and back again is no step", h.j.size() == 0);
        }

        {   // A gesture is one step, however many writes the drag made.
            Fix f;
            const auto id = f.s.ids()[0];
            core::stones::drag_begin(f.j, f.s, id);
            for (int n = 4; n <= 9; ++n) core::stones::drag_to(f.j, f.s, id, n);
            check("gesture: open while dragging", f.j.in_gesture() && f.j.size() == 0);
            core::stones::drag_end(f.j);
            check("gesture: a six-write drag is one step", f.j.size() == 1 && f.s.get(id)->size == 9);
            f.j.undo();
            check("gesture: one undo, back to the start", f.s.get(id)->size == 3);
            // Escape mid-drag: back, and nothing kept.
            core::stones::drag_begin(f.j, f.s, id);
            core::stones::drag_to(f.j, f.s, id, 7);
            f.j.cancel();
            check("gesture: cancel puts it back and keeps nothing",
                  f.s.get(id)->size == 3 && !f.j.in_gesture() && f.j.can_redo());
            // Ctrl+Z mid-drag: the drag becomes a step, then is undone.
            core::stones::drag_begin(f.j, f.s, id);
            core::stones::drag_to(f.j, f.s, id, 2);
            f.j.undo();
            check("gesture: undo mid-drag closes the drag, then undoes it",
                  !f.j.in_gesture() && f.s.get(id)->size == 3 && f.j.can_redo());
            check("gesture: no stray writes", f.s.strays() == 0);
        }

        {   // A new step forgets the redo branch; Move keeps both stones in one step.
            Fix f;
            const auto ids = f.s.ids();
            core::stones::move_down(f.j, f.s, ids[0]);
            check("move: one step for both stones", f.j.size() == 1 && names(f.s) == "Jade,Ruby,Onyx,", names(f.s));
            f.j.undo();
            check("move: undone", names(f.s) == "Ruby,Jade,Onyx,");
            core::stones::rename(f.j, f.s, ids[2], "Coal");
            check("redo branch: a new step forgets it", !f.j.can_redo() && f.j.size() == 1);
        }

        {   // The cap: the oldest step falls off; the newest still undoes.
            Fix f;
            const auto id = f.s.ids()[0];
            for (std::size_t i = 0; i < core::StoneJournal::kMax + 20; ++i)
                core::stones::rename(f.j, f.s, id, "n" + std::to_string(i));
            check("cap: kMax steps kept", f.j.size() == core::StoneJournal::kMax);
            f.j.undo();
            check("cap: the newest still undoes", f.s.get(id)->name == "n" + std::to_string(core::StoneJournal::kMax + 18));
        }

        {   // on_change: the UI hears every journal change (labels, greying).
            Fix f;
            int heard = 0;
            f.j.set_on_change([&] { ++heard; });
            core::stones::rename(f.j, f.s, f.s.ids()[0], "X");
            f.j.undo();
            f.j.redo();
            f.j.clear();
            check("on_change: step, undo, redo, clear -- four", heard == 4, std::to_string(heard));
        }
    }

    // ── s002: the fractal model -- families, palettes, the view, its verbs ───
    {
        std::cout << "\n-- fractal --\n";
        using core::Family;
        const auto M = [](double x, double y, int it = 500) {
            return core::escape(Family::Mandelbrot, x, y, 0, 0, it);
        };
        check("fractal: 0 is inside the Mandelbrot", M(0, 0) == core::kInside);
        check("fractal: -1 (period-2 bulb) is inside", M(-1, 0) == core::kInside);
        check("fractal: -2 (the tip) is inside", M(-2, 0) == core::kInside);
        check("fractal: i is inside (a Misiurewicz point)", M(0, 1) == core::kInside);
        check("fractal: 1 escapes, fast", M(1, 0) > 0 && M(1, 0) < 5, std::to_string(M(1, 0)));
        check("fractal: 0.26 (just past the cusp) escapes", M(0.26, 0, 2000) > 0);
        check("fractal: farther out escapes sooner", M(2, 2) < M(0.5, 0.5));
        {   // Smooth: two very close points just outside give close counts.
            const double a = M(-0.75, 0.1), b = M(-0.75, 0.1 + 1e-7);
            check("fractal: smooth count is continuous", a > 0 && std::fabs(a - b) < 0.01,
                  std::to_string(a) + " vs " + std::to_string(b));
        }
        {   // The cardioid/bulb shortcut never claims a point that escapes.
            int wrong = 0;
            for (int i = 0; i < 200; ++i)
                for (int k = 0; k < 150; ++k) {
                    const double x = -2.2 + 2.8 * i / 199.0, y = -1.2 + 2.4 * k / 149.0;
                    if (core::in_main_bulbs(x, y)) {
                        // iterate by hand, without the shortcut
                        double zr = 0, zi = 0; bool out = false;
                        for (int n = 0; n < 5000 && !out; ++n) {
                            const double t = zr * zr - zi * zi + x;
                            zi = 2 * zr * zi + y; zr = t;
                            out = zr * zr + zi * zi > 4;
                        }
                        if (out) ++wrong;
                    }
                }
            check("fractal: bulb shortcut agrees with brute force (30k points)", wrong == 0,
                  std::to_string(wrong) + " wrong");
        }
        {
            const auto J = [](double x, double y, double cr, double ci) {
                return core::escape(Family::Julia, x, y, cr, ci, 500);
            };
            check("fractal: Julia c=0 -- inside the unit disc stays", J(0.5, 0.5, 0, 0) == core::kInside);
            check("fractal: Julia c=0 -- outside escapes", J(1.1, 0, 0, 0) > 0);
            check("fractal: Julia c=-1 -- 0 is periodic (inside)", J(0, 0, -1, 0) == core::kInside);
        }
        check("fractal: Burning Ship 0 is inside",
              core::escape(Family::BurningShip, 0, 0, 0, 0, 500) == core::kInside);
        check("fractal: Burning Ship -1.75 (the little ship) is inside",
              core::escape(Family::BurningShip, -1.76, 0.0, 0, 0, 500) == core::kInside);
        check("fractal: Burning Ship 1 escapes",
              core::escape(Family::BurningShip, 1, 0, 0, 0, 500) > 0);
        // s004 families.
        check("fractal: Tricorn 0 is inside", core::escape(Family::Tricorn, 0, 0, 0, 0, 500) == core::kInside);
        check("fractal: Tricorn 1 escapes", core::escape(Family::Tricorn, 1, 0, 0, 0, 500) > 0);
        check("fractal: Tricorn is the Mandelbrot's mirror twin on the real axis",
              (core::escape(Family::Tricorn, -1, 0, 0, 0, 500) == core::kInside) ==
              (core::escape(Family::Mandelbrot, -1, 0, 0, 0, 500) == core::kInside));
        check("fractal: Multibrot3 0 is inside", core::escape(Family::Multibrot3, 0, 0, 0, 0, 500) == core::kInside);
        check("fractal: Multibrot3 1 escapes", core::escape(Family::Multibrot3, 1, 0, 0, 0, 500) > 0);
        check("fractal: Multibrot3 is symmetric under z -> -z (c and -c agree)",
              (core::escape(Family::Multibrot3, 0.3, 0.4, 0, 0, 500) == core::kInside) ==
              (core::escape(Family::Multibrot3, -0.3, -0.4, 0, 0, 500) == core::kInside));
        {
            const double mu = core::escape(Family::Multibrot3, 0.6, 0.2, 0, 0, 500);
            const double mv = core::escape(Family::Multibrot3, 0.6, 0.2 + 1e-7, 0, 0, 500);
            check("fractal: Multibrot3 smooth count is continuous (base 3)",
                  mu > 0 && std::fabs(mu - mv) < 0.01, std::to_string(mu) + " vs " + std::to_string(mv));
        }
        {
            int root = -1;
            check("newton: 1.3 lands on the root 1", core::newton(1.3, 0, 100, root) >= 0 && root == 0);
            check("newton: near e^(2pi i/3) lands there", core::newton(-0.4, 0.9, 100, root) >= 0 && root == 1);
            check("newton: near e^(-2pi i/3) lands there", core::newton(-0.4, -0.9, 100, root) >= 0 && root == 2);
            check("newton: 0 (where the derivative vanishes) never settles",
                  core::newton(0, 0, 100, root) == core::kInside);
            check("newton: a root itself lands at once", core::newton(1, 0, 100, root) < 1.5 && root == 0);
            const double a = core::newton(1.7, 0.3, 100, root), b = core::newton(1.7, 0.3 + 1e-7, 100, root);
            check("newton: smooth count is continuous", std::fabs(a - b) < 0.01,
                  std::to_string(a) + " vs " + std::to_string(b));
            check("newton: escape() routes Newton too",
                  core::escape(Family::Newton, 1.3, 0, 0, 0, 100) == core::newton(1.3, 0, 100, root));
            // Three-fold symmetry: rotating the start by 120 degrees moves to the next root.
            int r0 = -1, r1 = -1;
            const double th = 2.0943951023931957, x = 0.8, y = 0.45;
            core::newton(x, y, 100, r0);
            core::newton(x * std::cos(th) - y * std::sin(th), x * std::sin(th) + y * std::cos(th), 100, r1);
            check("newton: rotating the start by 120 degrees moves to the next root", r1 == (r0 + 1) % 3);
        }
        {
            core::View n = core::home_of(core::View{}, Family::Newton);
            const auto& pal = core::palette_named(n.palette);
            const auto c0 = core::colour_at(n, pal, 1.3, 0, 100), c1 = core::colour_at(n, pal, -0.4, 0.9, 100);
            check("newton: different roots, different colours", !(c0 == c1));
            check("newton: the critical point is the inside colour", core::colour_at(n, pal, 0, 0, 100) == pal.inside);
        }
        {
            bool round = true;
            for (auto f : core::families()) {
                Family g = Family::Julia;
                round = round && core::family_from_name(core::family_name(f), g) && g == f;
            }
            Family keep = Family::Julia;
            check("fractal: family names round-trip; unknown is refused",
                  round && !core::family_from_name("Nope", keep) && keep == Family::Julia);
        }
    }

    {
        std::cout << "\n-- palette --\n";
        bool ok = true;
        for (const auto& p : core::palettes()) {
            ok = ok && p.stops.size() >= 2 && p.stops.front().t == 0.0;
            for (std::size_t i = 1; i < p.stops.size(); ++i)
                ok = ok && p.stops[i - 1].t < p.stops[i].t && p.stops[i].t < 1.0;
        }
        check("palette: every built-in has sorted stops from 0", ok);
        core::Palette bw{"bw", {{0.0, {0, 0, 0}}, {0.5, {200, 100, 50}}}, {1, 2, 3}};
        check("palette: a stop's own colour at its t", bw.at(0.5) == core::Rgb{200, 100, 50});
        check("palette: halfway between stops", bw.at(0.25) == core::Rgb{100, 50, 25});
        check("palette: wraps (t = 1.25 is t = 0.25)", bw.at(1.25) == bw.at(0.25));
        check("palette: the last stop runs back round to the first", bw.at(0.75) == core::Rgb{100, 50, 25});
        check("palette: negative t wraps too", bw.at(-0.75) == bw.at(0.25));
        check("palette: inside colour for kInside", bw.shade(core::kInside, 1) == core::Rgb{1, 2, 3});
        check("palette: unknown name -> the default",
              core::palette_named("Nope").name == core::palettes().front().name);
        check("palette: pack is 0x00RRGGBB", core::pack({0x12, 0x34, 0x56}) == 0x123456u);
    }

    {
        std::cout << "\n-- view --\n";
        constexpr int W = 800, H = 600;
        core::View v;
        {
            const auto p = core::to_plane(v, 400, 300, W, H);
            check("view: the window centre is the view centre", p.x == v.cx && p.y == v.cy);
            const auto top = core::to_plane(v, 400, 0, W, H);
            check("view: up on screen is +i in the plane", top.y > v.cy && std::fabs(top.y - (v.cy + v.span / 2)) < 1e-12);
            const auto q = core::to_pixel(v, p.x + 0.3, p.y - 0.2, W, H);
            const auto back = core::to_plane(v, q.x, q.y, W, H);
            check("view: pixel <-> plane round-trips",
                  std::fabs(back.x - (p.x + 0.3)) < 1e-12 && std::fabs(back.y - (p.y - 0.2)) < 1e-12);
        }
        {
            const auto under = core::to_plane(v, 123, 456, W, H);
            const auto z = core::zoomed_at(v, 123, 456, W, H, 3.0);
            const auto still = core::to_plane(z, 123, 456, W, H);
            check("view: zoom keeps the point under the pointer",
                  std::fabs(still.x - under.x) < 1e-12 && std::fabs(still.y - under.y) < 1e-12);
            check("view: zoom x3 divides the span by 3", std::fabs(z.span - v.span / 3) < 1e-15);
            core::View deep = v;
            for (int i = 0; i < 200; ++i) deep = core::zoomed_at(deep, 400, 300, W, H, 2.0);
            check("view: zoom stops at kMinSpan (no deep zoom)", deep.span == core::kMinSpan);
            check("view: at the limit, zooming further changes nothing",
                  core::zoomed_at(deep, 10, 10, W, H, 2.0) == deep);
            core::View wide = v;
            for (int i = 0; i < 50; ++i) wide = core::zoomed_at(wide, 400, 300, W, H, 0.5);
            check("view: zoom out stops at kMaxSpan", wide.span == core::kMaxSpan);
        }
        {
            const auto a = core::to_plane(v, 100, 100, W, H);
            const auto p = core::panned_by(v, 40, -25, W, H);
            const auto b = core::to_plane(p, 140, 75, W, H);
            check("view: pan -- the picture follows the pointer",
                  std::fabs(a.x - b.x) < 1e-12 && std::fabs(a.y - b.y) < 1e-12);
        }
        {
            core::View j = v;
            j.max_iter = 999; j.palette = "Moss"; j.cx = 5;
            const auto h = core::home_of(j, core::Family::Julia);
            check("view: home keeps iterations, palette, Julia c",
                  h.max_iter == 999 && h.palette == "Moss" && h.jr == j.jr && h.cx == 0.0);
        }
    }

    {
        std::cout << "\n-- s003: box zoom + auto iterations --\n";
        constexpr int W = 800, H = 600;
        core::View v;
        {   // IN: the box's corners end up inside the window, its centre at the centre.
            const auto a = core::to_plane(v, 100, 80, W, H), b = core::to_plane(v, 300, 200, W, H);
            const auto z = core::boxed(v, 300, 200, 100, 80, W, H, false);   // corners either way round
            const auto pa = core::to_pixel(z, a.x, a.y, W, H), pb = core::to_pixel(z, b.x, b.y, W, H);
            const auto c = core::to_plane(v, 200, 140, W, H);
            check("box in: centred on the box", std::fabs(z.cx - c.x) < 1e-12 && std::fabs(z.cy - c.y) < 1e-12);
            check("box in: the whole box is visible",
                  pa.x >= -1e-6 && pa.y >= -1e-6 && pb.x <= W + 1e-6 && pb.y <= H + 1e-6);
            check("box in: and it touches two edges (fills, not shrinks)",
                  std::fabs(pa.x) < 1e-6 || std::fabs(pa.y) < 1e-6);
            check("box in: span shrinks by the box's larger fraction",
                  std::fabs(z.span - v.span * std::max(200.0 / W, 120.0 / H)) < 1e-15);
        }
        {   // OUT: the old window lands inside the box, old centre on the box centre.
            const auto z = core::boxed(v, 500, 300, 700, 450, W, H, true);
            const auto tl = core::to_plane(v, 0, 0, W, H), br = core::to_plane(v, W, H, W, H);
            const auto ptl = core::to_pixel(z, tl.x, tl.y, W, H), pbr = core::to_pixel(z, br.x, br.y, W, H);
            const auto pc = core::to_pixel(z, v.cx, v.cy, W, H);
            check("box out: old centre lands on the box centre",
                  std::fabs(pc.x - 600) < 1e-6 && std::fabs(pc.y - 375) < 1e-6);
            check("box out: the old window fits in the box",
                  ptl.x >= 500 - 1e-6 && ptl.y >= 300 - 1e-6 && pbr.x <= 700 + 1e-6 && pbr.y <= 450 + 1e-6);
            check("box out: zooms out", z.span > v.span);
            const auto back = core::boxed(z, ptl.x, ptl.y, pbr.x, pbr.y, W, H, false);
            check("box in on the shrunk window undoes box out (same span, same centre)",
                  std::fabs(back.span - v.span) < 1e-12 && std::fabs(back.cx - v.cx) < 1e-12 &&
                  std::fabs(back.cy - v.cy) < 1e-12);
        }
        check("box: a twitch (under kMinBox) changes nothing",
              core::boxed(v, 10, 10, 14, 200, W, H, false) == v && core::boxed(v, 10, 10, 200, 13, W, H, true) == v);
        {
            core::View deep = v;
            for (int i = 0; i < 60; ++i) deep = core::boxed(deep, 0, 0, 40, 30, W, H, false);
            check("box: in stops at kMinSpan", deep.span == core::kMinSpan);
        }
        {
            core::View h; 
            check("fp32: the home view is the GPU's", core::fp32_can_draw(h, 1000));
            core::View d = h; d.span = 3.0 / 1e4;
            check("fp32: x1e4 at 1000 px is past it -- the CPU's", !core::fp32_can_draw(d, 1000));
            d.span = 3.0 / 5e3;
            check("fp32: x5e3 at 1000 px is still the GPU's", core::fp32_can_draw(d, 1000));
            core::View far = h; far.cx = -1.9; far.span = 3.0 / 4e3;
            check("fp32: farther from 0, fp32 runs out sooner", !core::fp32_can_draw(far, 1000));
            check("fp32: no pixels, no GPU", !core::fp32_can_draw(h, 0));
        }
        {
            core::View m; m.palette = "Ocean"; m.auto_iter = false; m.max_iter = 50; m.span = 1e-3;
            const auto j = core::julia_preview(m, -0.75, 0.11);
            check("preview: the Julia set for the point, at home, in the palette, auto iterations",
                  j.family == core::Family::Julia && j.jr == -0.75 && j.ji == 0.11 &&
                  j.cx == 0.0 && j.span == 3.0 && j.palette == "Ocean" && j.auto_iter);
        }
        check("auto iter: 256 at home", core::auto_iterations(3.0) == 256, std::to_string(core::auto_iterations(3.0)));
        check("auto iter: rises with zoom",
              core::auto_iterations(3e-3) > core::auto_iterations(3.0) &&
              core::auto_iterations(3e-6) > core::auto_iterations(3e-3) &&
              core::auto_iterations(core::kMinSpan) > core::auto_iterations(3e-6));
        check("auto iter: stays in [kMinIter, kMaxIter], never below 256 zoomed out",
              core::auto_iterations(core::kMinSpan) <= core::kMaxIter && core::auto_iterations(core::kMaxSpan) == 256);
        check("auto iter: the default view is auto", v.auto_iter && v.iterations() == 256);
        {
            using core::Document; using core::View;
            Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { Document::Loading l(d); d.put(Document::kView, View{}); }
            core::doc::zoom_at(j, d, 400, 300, W, H, 1000.0);
            const int seen = d.view().iterations();
            check("auto iter: zooming in raises the count", seen > 256, std::to_string(seen));
            core::doc::set_auto_iterations(j, d, false);
            check("auto iter: turning auto off keeps the count you saw",
                  !d.view().auto_iter && d.view().iterations() == seen);
            core::doc::set_auto_iterations(j, d, true);
            core::doc::set_iterations(j, d, 777);
            check("auto iter: typing a count fixes it", !d.view().auto_iter && d.view().iterations() == 777);
            j.undo();
            check("auto iter: undo hands auto back", d.view().auto_iter);
            check("auto iter: the renderer uses iterations(), not max_iter",
                  d.view().iterations() == core::auto_iterations(d.view().span));
        }
    }

    {
        std::cout << "\n-- view verbs (undo gate) --\n";
        using core::Document;
        using core::View;
        constexpr int W = 800, H = 600;
        struct DFix {
            Document d;
            core::DocJournal j{d};
            DFix() {
                d.set_door([this] { return j.open(); });
                Document::Loading load(d);
                d.put(Document::kView, View{});
            }
        };
        // THE GATE, for the explorer: every verb the window offers.
        for (const auto& v : core::doc::verbs()) {
            DFix f;
            const View before = f.d.view();
            v.run(f.j, f.d);
            const View after = f.d.view();
            const auto steps = f.j.size();
            check("gate/" + v.name + ": through the one door", f.d.strays() == 0,
                  std::to_string(f.d.strays()) + " stray write(s)");
            // steps > 0 is enough: the journal keeps no step that changed
            // nothing. (Not after != before -- "home" is walked as zoom, then
            // home, which nets out to where it started: two real steps.)
            check("gate/" + v.name + ": is a step", steps > 0);
            for (std::size_t i = 0; i < steps; ++i) f.j.undo();
            check("gate/" + v.name + ": undo puts it back exactly", f.d.view() == before);
            for (std::size_t i = 0; i < steps; ++i) f.j.redo();
            check("gate/" + v.name + ": redo reproduces it", f.d.view() == after);
        }
        {
            DFix f;
            f.d.put(Document::kView, View{});
            check("gate: a write around the door is a stray", f.d.strays() == 1);
        }
        {   // A burst of wheel notches is one step.
            DFix f;
            for (int i = 0; i < 6; ++i) core::doc::zoom_at(f.j, f.d, 300, 200, W, H, 1.25);
            check("verbs: six wheel notches = one step", f.j.size() == 1, std::to_string(f.j.size()));
            f.j.undo();
            check("verbs: ...and one undo takes them all back", f.d.view() == View{});
        }
        {   // A drag is one step however far it goes; cancel keeps nothing.
            DFix f;
            core::doc::pan_begin(f.j, f.d);
            for (int i = 1; i <= 30; ++i) core::doc::pan_to(f.j, f.d, i * 5.0, i * 2.0, W, H);
            core::doc::pan_end(f.j);
            check("verbs: a 30-move drag = one step", f.j.size() == 1);
            const View expect = core::panned_by(View{}, 150, 60, W, H);
            check("verbs: the drag lands where the total offset says",
                  std::fabs(f.d.view().cx - expect.cx) < 1e-15 && std::fabs(f.d.view().cy - expect.cy) < 1e-15);
            DFix g;
            core::doc::pan_begin(g.j, g.d);
            core::doc::pan_to(g.j, g.d, 50, 50, W, H);
            core::doc::pan_cancel(g.j);
            check("verbs: a cancelled drag puts the view back, keeps nothing",
                  g.d.view() == View{} && g.j.size() == 0);
            DFix h;
            core::doc::pan_begin(h.j, h.d);
            core::doc::pan_end(h.j);
            check("verbs: a click without a move is not a step", h.j.size() == 0);
        }
        {   // Julia-at: from the Mandelbrot only; c is the point; undo comes home.
            DFix f;
            const auto c = core::to_plane(View{}, 250, 180, W, H);
            check("verbs: julia_at opens the Julia set", core::doc::julia_at(f.j, f.d, 250, 180, W, H)
                  && f.d.view().family == core::Family::Julia);
            check("verbs: ...for the point under the pointer", f.d.view().jr == c.x && f.d.view().ji == c.y);
            check("verbs: ...and refuses from a Julia set", !core::doc::julia_at(f.j, f.d, 10, 10, W, H));
            check("verbs: the step names the point", f.j.undo_label().rfind("Julia at ", 0) == 0, f.j.undo_label());
            f.j.undo();
            check("verbs: undo returns to the very Mandelbrot view", f.d.view() == View{});
        }
        {   // No-ops are not steps.
            DFix f;
            core::doc::set_family(f.j, f.d, core::Family::Mandelbrot);
            core::doc::set_palette(f.j, f.d, View{}.palette);
            core::doc::set_auto_iterations(f.j, f.d, true);
            core::doc::home(f.j, f.d);
            check("verbs: same family / palette / auto / home -- no steps", f.j.size() == 0);
            core::doc::set_iterations(f.j, f.d, 1);
            check("verbs: iterations clamp to kMinIter", f.d.view().max_iter == core::kMinIter);
            core::doc::set_iterations(f.j, f.d, 1 << 30);
            check("verbs: iterations clamp to kMaxIter", f.d.view().max_iter == core::kMaxIter);
            check("verbs: iteration nudges merge", f.j.size() == 1);
            core::doc::set_palette(f.j, f.d, "No such palette");
            check("verbs: an unknown palette falls back to the default, never junk",
                  f.d.view().palette == core::palettes().front().name);
        }
    }

    {
        std::cout << "\n-- render --\n";
        core::View v;   // the home Mandelbrot
        core::Image a, b;
        core::RenderOptions one; one.threads = 1;
        core::RenderOptions many; many.threads = 7;
        check("render: single-thread render completes", core::render(v, 96, 64, a, one));
        check("render: seven threads complete", core::render(v, 96, 64, b, many));
        check("render: threads change nothing (pixel-identical)", a.px == b.px);
        check("render: image is w x h", a.w == 96 && a.h == 64 && a.px.size() == 96u * 64u);
        const auto inside = core::pack(core::palette_named(v.palette).inside);
        // Pixel at the plane's 0 (inside the cardioid) vs a corner (far outside).
        const auto zero = core::to_pixel(v, 0, 0, 96, 64);
        check("render: the cardioid is the inside colour",
              a.at(static_cast<int>(zero.x), static_cast<int>(zero.y)) == inside);
        check("render: a corner is not", a.at(0, 0) != inside);
        core::Image p;
        core::RenderOptions prev; prev.step = 4;
        core::render(v, 96, 64, p, prev);
        check("render: a step-4 preview fills 4x4 blocks",
              p.at(0, 0) == p.at(3, 3) && p.at(4, 0) == p.at(7, 3));
        std::atomic<bool> stop{true};
        core::RenderOptions cancelled; cancelled.cancel = &stop;
        core::Image c;
        check("render: a cancelled render says so", !core::render(v, 96, 64, c, cancelled));
        core::View jul = core::home_of(v, core::Family::Julia);
        core::Image j1, j2;
        core::render(jul, 50, 40, j1, one);
        core::render(jul, 50, 40, j2, many);
        check("render: Julia, threaded == single", j1.px == j2.px);
    }

    // ── Drawers: at most one open, the scrim iff one is open ─────────────────
    {
        std::cout << "[drawers]\n";
        using Side = core::Drawers::Side;
        core::Drawers d;
        check("drawers: start closed, no scrim", d.open() == Side::None && !d.scrim());
        check("drawers: close when closed changes nothing", !d.close());
        check("drawers: toggle left opens it", d.toggle(Side::Left) && d.is_open(Side::Left) && d.scrim());
        check("drawers: toggle right closes left, opens right",
              d.toggle(Side::Right) && d.is_open(Side::Right) && !d.is_open(Side::Left));
        check("drawers: show the open one changes nothing", !d.show(Side::Right));
        check("drawers: toggle the open one closes it", d.toggle(Side::Right) && !d.scrim());
        d.show(Side::Left);
        check("drawers: close closes whichever is open", d.close() && d.open() == Side::None);
        check("drawers: None is never 'open'", !d.is_open(Side::None));
        // The keys the drawers advertise are wired: both toggles in the registry.
        int wired = 0;
        for (const auto& r : core::shortcut_registry())
            if (r.action == "win.toggle-left-drawer" || r.action == "win.toggle-right-drawer") ++wired;
        check("drawers: both toggles have a registered key", wired == 2);
    }

    std::cout << "-----------------------------------------------\n";

    // -- Recents: list ops + JSON round-trip with prune -----------------------
    {
        std::vector<std::string> l;
        core::recents_add(l, "/a");
        core::recents_add(l, "/b");
        core::recents_add(l, "/c");
        check("recents: newest first", l.size() == 3 && l.front() == "/c");
        core::recents_add(l, "/a");
        check("recents: re-add moves to front (no dup)",
              l.size() == 3 && l.front() == "/a");
        core::recents_add(l, "/x/");
        check("recents: trailing slash normalised",
              std::find(l.begin(), l.end(), "/x") != l.end() &&
              std::find(l.begin(), l.end(), "/x/") == l.end());
        std::vector<std::string> cap;
        for (int i = 0; i < 20; ++i)
            core::recents_add(cap, "/p" + std::to_string(i), 8);
        check("recents: trim to max (8)", cap.size() == 8 && cap.front() == "/p19");

        const std::string base =
            (std::filesystem::temp_directory_path() / "benoit_selftest_recents").string();
        std::error_code ec;
        std::filesystem::remove_all(base, ec);
        const std::string live = base + "/live";
        std::filesystem::create_directories(live, ec);
        const std::string file = base + "/recent.json";

        std::vector<std::string> to_save = {live, base + "/GONE"};
        check("recents: save ok", core::save_recents(file, to_save));
        auto loaded = core::load_recents(file);
        check("recents: load prunes the missing path",
              loaded.size() == 1 && loaded.front() == live);
        check("recents: missing file -> empty",
              core::load_recents(base + "/nope.json").empty());
    }

    // -- TextMap: forward/inverse round-trip ----------------------------------
    {
        // A scene as a viewer flattens it:
        //   0 "The Cellar"     title  (non-prose)
        //   1 ""               gap    (non-prose)
        //   2 "She opened the" prose, para_start   <- para 1, wrap 1
        //   3 "old iron door." prose               <- para 1, wrap 2
        //   4 "Caf\u00e9 dust." prose, para_start  <- para 2 (UTF-8: é)
        std::vector<core::FlatLine> flat = {
            {"The Cellar",     false, false},
            {"",               false, false},
            {"She opened the", true,  true },
            {"old iron door.", true,  false},
            {"Caf\xC3\xA9 dust.", true, true },
        };
        roundtrip(flat, 2, 0, 2, 14, "single line");
        roundtrip(flat, 2, 4, 3, 8,  "multi-line (soft wrap)");
        roundtrip(flat, 2, 0, 4, 10, "cross-paragraph");
        roundtrip(flat, 4, 0, 4, 6,  "UTF-8 span (accented)");

        // Chrome is never landed on: a range covering all prose starts on line 2.
        std::vector<int> off;
        (void)core::visible_text(flat, off);
        core::LineCol s, e;
        core::map_range(flat, 0, 3, s, e);
        check("textmap: start snaps to prose, never chrome", s.line == 2);

        // Degenerate / empty inputs fail cleanly.
        check("textmap: empty range rejected", !core::map_range(flat, 5, 5, s, e));
        std::vector<core::FlatLine> no_prose = {{"Title", false, false}};
        check("textmap: no prose -> false", !core::map_range(no_prose, 0, 3, s, e));
    }
    // -- Shortcuts: the registry paradigm, exercised ---------------------------
    // A seed's claim isn't a fact until a consumer exercises it. The registry's
    // whole promise is that a key and its advertised row can't drift, because
    // both read one list -- so the guard that matters is pure and lives here:
    // no two chords may collide. (App wires from this same list; ShortcutsDialog
    // renders from it.)
    {
        namespace sc = benoit::core;

        check("shortcuts: format_accel renders modifiers + key",
              sc::format_accel("<Ctrl><Shift>n") == "Ctrl+Shift+N",
              sc::format_accel("<Ctrl><Shift>n"));
        check("shortcuts: format_accel maps a named key to its glyph",
              sc::format_accel("<Ctrl>question") == "Ctrl+?",
              sc::format_accel("<Ctrl>question"));

        {
            sc::ShortcutSpec derived; derived.accels = {"<Ctrl>question", "<Ctrl>slash"};
            check("shortcuts: display_keys derives + joins accels",
                  derived.display_keys() == "Ctrl+?  /  Ctrl+/",
                  derived.display_keys());
            sc::ShortcutSpec doc; doc.keys = "Click a recent";
            check("shortcuts: display_keys prefers an explicit key string",
                  doc.display_keys() == "Click a recent");
        }

        check("shortcuts: registry is populated",
              !sc::shortcut_registry().empty(),
              std::to_string(sc::shortcut_registry().size()) + " specs");
        check("shortcuts: registry is accel-collision-free",
              sc::find_accel_collisions().empty(),
              sc::find_accel_collisions().empty()
                  ? "clean" : sc::find_accel_collisions().front());

        // Sections authored A-Z + contiguous: the dialog walks linearly and
        // starts a heading on change, so a stray out-of-order row would split a
        // section into two headings.
        {
            std::vector<std::string> secs;
            for (const auto& r : sc::shortcut_registry())
                if (secs.empty() || secs.back() != r.section) secs.push_back(r.section);
            std::vector<std::string> sorted = secs;
            std::sort(sorted.begin(), sorted.end());
            check("shortcuts: sections are contiguous and A-Z ordered", secs == sorted);
        }

        // The doc-only half of the paradigm: a gesture row documents without
        // binding (no accels), but must still show keys.
        {
            bool ok = true, saw_doc_only = false;
            for (const auto& r : sc::shortcut_registry())
                if (r.action.empty()) {
                    saw_doc_only = true;
                    if (!r.accels.empty() || r.keys.empty()) ok = false;
                }
            check("shortcuts: a doc-only row binds nothing but still displays keys",
                  ok && saw_doc_only);
        }
    }

    std::cout << "-----------------------------------------------\n";
    std::cout << g_pass << " pass / " << g_fail << " fail\n";
    return g_fail == 0 ? 0 : 1;
}
