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

#include "core/Bundle.hpp"
#include "core/Collage.hpp"
#include "core/Pifs.hpp"
#include "core/Drawers.hpp"
#include "core/Fractal.hpp"
#include "core/Palette.hpp"
#include "core/Render.hpp"
#include "core/View.hpp"
#include "core/Recents.hpp"
#include "core/Shortcuts.hpp"
#include "core/Export.hpp"
#include "core/Stones.hpp"
#include "core/Undo.hpp"
#include "core/TextMap.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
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
            const auto& pal = n.palette;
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
        check("palette: inside colour for kInside", bw.shade(core::kInside) == core::Rgb{1, 2, 3});
        check("palette: unknown name -> the default",
              core::palette_named("Nope").name == core::palettes().front().name);
        check("palette: pack is 0x00RRGGBB", core::pack({0x12, 0x34, 0x56}) == 0x123456u);

        // s004: the editing rules keep the invariants.
        const auto valid = [](const core::Palette& p) {
            if (p.stops.size() < 2 || p.stops.front().t != 0.0) return false;
            for (std::size_t i = 1; i < p.stops.size(); ++i)
                if (!(p.stops[i].t >= p.stops[i - 1].t + core::kStopGap - 1e-12) || !(p.stops[i].t < 1.0)) return false;
            return p.density >= core::kMinDensity && p.density <= core::kMaxDensity;
        };
        const core::Palette ember = core::palette_named("Ember");
        check("edit: built-ins are valid, and match themselves",
              valid(ember) && core::builtin_match(ember) == &core::palettes().front());
        {
            const auto m = core::with_stop_moved(ember, 2, 0.0);
            check("edit: a stop moved past its neighbour stops kStopGap short",
                  valid(m) && std::fabs(m.stops[2].t - (ember.stops[1].t + core::kStopGap)) < 1e-12);
            const auto m2 = core::with_stop_moved(ember, ember.stops.size() - 1, 5.0);
            check("edit: the last stop stops short of 1", valid(m2) && m2.stops.back().t < 1.0);
            check("edit: stop 0 never moves", core::with_stop_moved(ember, 0, 0.5) == ember);
            check("edit: an edited palette is no longer the built-in, and says so",
                  core::builtin_match(m) == nullptr && m.name == "Ember (edited)");
            check("edit: '(edited)' is added once", core::edited_name("Ember (edited)") == "Ember (edited)");
        }
        {
            const auto a1 = core::with_stop_added(ember);
            check("edit: add puts one more stop in, still valid", valid(a1) && a1.stops.size() == ember.stops.size() + 1);
            bool same = true;
            for (int k = 0; k < 200; ++k) {
                const auto ca = a1.at(k / 200.0), cb = ember.at(k / 200.0);
                same = same && std::abs(ca.r - cb.r) <= 1 && std::abs(ca.g - cb.g) <= 1 && std::abs(ca.b - cb.b) <= 1;
            }
            check("edit: adding a stop leaves the gradient as it was (to 1/255)", same);
            core::Palette full = ember;
            for (int k = 0; k < 40; ++k) full = core::with_stop_added(full);
            check("edit: stops cap at kMaxStops", full.stops.size() == core::kMaxStops && valid(full));
        }
        {
            core::Palette two = core::palette_named("Graphite");
            check("edit: never below two stops", core::with_stop_removed(two, 1) == two);
            check("edit: never remove stop 0", core::with_stop_removed(ember, 0) == ember);
            const auto r = core::with_stop_removed(ember, 2);
            check("edit: remove takes the one asked", valid(r) && r.stops.size() == ember.stops.size() - 1 &&
                  r.stops[2] == ember.stops[3]);
        }
        check("edit: density clamps", core::with_density(ember, 100).density == core::kMaxDensity &&
                                       core::with_density(ember, 0).density == core::kMinDensity);
        check("edit: density changes the bands", !(core::with_density(ember, 2).shade(10) == ember.shade(10)));
        check("edit: recolouring to the same colour is no change",
              core::with_stop_colour(ember, 1, ember.stops[1].c) == ember &&
              core::with_inside(ember, ember.inside) == ember);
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
            j.max_iter = 999; j.palette = core::palette_named("Moss"); j.cx = 5;
            const auto h = core::home_of(j, core::Family::Julia);
            check("view: home keeps iterations, palette, Julia c",
                  h.max_iter == 999 && h.palette.name == "Moss" && h.jr == j.jr && h.cx == 0.0);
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
            core::View m; m.palette = core::palette_named("Ocean"); m.auto_iter = false; m.max_iter = 50; m.span = 1e-3;
            const auto j = core::julia_preview(m, -0.75, 0.11);
            check("preview: the Julia set for the point, at home, in the palette, auto iterations",
                  j.family == core::Family::Julia && j.jr == -0.75 && j.ji == 0.11 &&
                  j.cx == 0.0 && j.span == 3.0 && j.palette.name == "Ocean" && j.auto_iter);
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
        std::cout << "\n-- s005: orbit trap --\n";
        core::Trap t; t.x = 1; t.y = 2; t.size = 4;
        double u = 0, v = 0;
        check("trap: its centre is the photo's centre", core::trap_uv(t, 0.5, 1, 2, u, v) && u == 0.5 && v == 0.5);
        check("trap: up in the plane is up in the photo (v falls)", core::trap_uv(t, 0.5, 1, 2.5, u, v) && v < 0.5);
        check("trap: the height follows the photo's aspect",
              core::trap_uv(t, 0.5, 1, 2.99, u, v) && !core::trap_uv(t, 0.5, 1, 3.01, u, v));
        check("trap: outside is outside", !core::trap_uv(t, 0.5, 3.01, 2, u, v));
        core::Image ph; ph.w = 2; ph.h = 2; ph.px = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff};
        check("sample: a texel centre is that texel", core::sample(ph, 0.25, 0.25) == core::Rgb{255, 0, 0} &&
                                                     core::sample(ph, 0.75, 0.75) == core::Rgb{255, 255, 255});
        check("sample: between texels blends", core::sample(ph, 0.5, 0.25) == core::Rgb{128, 128, 0});
        check("sample: clamps at the edge", core::sample(ph, 0.0, 0.0) == core::Rgb{255, 0, 0});
        {
            core::Trap far; far.x = 100; far.size = 1;
            const auto r = core::escape_trapped(core::Family::Mandelbrot, 0.5, 0.5, 0, 0, 500, far, 1.0);
            check("trap: a trap nothing reaches changes nothing",
                  !r.hit && std::fabs(r.mu - core::escape(core::Family::Mandelbrot, 0.5, 0.5, 0, 0, 500)) < 1e-12);
            core::Trap big; big.size = 10;
            const auto h = core::escape_trapped(core::Family::Mandelbrot, 0.3, -0.2, 0, 0, 500, big, 1.0);
            check("trap: a trap over everything catches z1 = c, in its place",
                  h.hit && std::fabs(h.u - (0.3 / 10 + 0.5)) < 1e-12 && std::fabs(h.v - (0.5 + 0.2 / 10)) < 1e-12);
            core::Trap small; small.x = -0.1225; small.y = 0.7449; small.size = 0.05;   // near an interior 3-cycle
            const auto ih = core::escape_trapped(core::Family::Mandelbrot, -0.12, 0.75, 0, 0, 2000, small, 1.0);
            check("trap: an interior point's orbit can land (no cardioid shortcut)", ih.hit);
            for (auto f : {core::Family::Julia, core::Family::BurningShip, core::Family::Tricorn, core::Family::Multibrot3}) {
                const auto a = core::escape_trapped(f, 0.9, 0.4, -0.8, 0.156, 300, far, 1.0);
                check(std::string("trap: far trap == escape() for ") + std::string(core::family_name(f)),
                      !a.hit && std::fabs(a.mu - core::escape(f, 0.9, 0.4, -0.8, 0.156, 300)) < 1e-12);
            }
        }
        {
            core::View vw; vw.trap.on = true; vw.trap.photo = "x"; vw.trap.size = 10;
            const auto& pal = vw.palette;
            core::Image grey; grey.w = grey.h = 4; grey.px.assign(16, 0x808080);
            check("colour_at: trap on + photo -> the photo's colour", core::colour_at(vw, pal, 0.3, 0.1, 100, &grey) == core::Rgb{128, 128, 128});
            check("colour_at: no photo loaded -> the palette as before",
                  core::colour_at(vw, pal, 0.3, 0.1, 100, nullptr) == core::colour_at(core::View{}, pal, 0.3, 0.1, 100));
            core::View nw = vw; nw.family = core::Family::Newton;
            check("colour_at: Newton ignores the trap",
                  core::colour_at(nw, pal, 1.3, 0, 100, &grey) == core::colour_at(nw, pal, 1.3, 0, 100, nullptr));
            core::Image a, b; core::RenderOptions o1, o7; o1.threads = 1; o7.threads = 7; o1.photo = o7.photo = &grey;
            vw.trap.size = 0.5;
            core::render(vw, 64, 48, a, o1); core::render(vw, 64, 48, b, o7);
            check("render: trapped, threads change nothing", a.px == b.px);
        }
        {
            using core::Document; using core::View;
            Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { Document::Loading l(d); d.put(Document::kView, View{}); }
            check("trap verbs: no photo, no trap", !core::doc::trap_on(j, d, true));
            core::doc::set_photo(j, d, "/pics/tree.jpg");
            check("trap verbs: a photo turns the trap on, named", d.view().trap.on && j.undo_label() == "Photo \u201ctree.jpg\u201d", j.undo_label());
            check("trap verbs: the first photo lands on the view",
                  d.view().trap.x == d.view().cx && d.view().trap.y == d.view().cy &&
                  std::fabs(d.view().trap.size - d.view().span / 3.0) < 1e-12);
            {
                core::Trap before = d.view().trap;
                core::doc::set_photo(j, d, "/pics/sea.jpg");
                check("trap verbs: a second photo keeps the trap where it was",
                      d.view().trap.x == before.x && d.view().trap.size == before.size && d.view().trap.photo == "/pics/sea.jpg");
                j.undo();
            }
            for (int k = 1; k <= 5; ++k) core::doc::trap_size(j, d, 1.0 + 0.1 * k);
            check("trap verbs: size nudges merge", j.size() == 2, std::to_string(j.size()));
            core::doc::trap_size(j, d, 1e9);
            check("trap verbs: size clamps", d.view().trap.size == core::kMaxTrapSize);
            j.undo(); j.undo();
            check("trap verbs: undo takes the photo away again", d.view().trap == core::Trap{});
        }
    }

    {
        std::cout << "\n-- s006: IFS and the chaos game --\n";
        using core::Ifs; using core::Map;
        check("ifs: the family is listed and named", core::family_name(core::Family::Ifs) == "IFS" &&
              std::find(core::families().begin(), core::families().end(), core::Family::Ifs) != core::families().end());
        bool presets_ok = true;
        for (const auto& name : core::ifs_presets()) {
            const Ifs s = core::ifs_preset(name, 0.75);
            const core::Box b = core::ifs_bounds(s);
            presets_ok = presets_ok && core::ifs_ok(s) && s.frame_h == 0.75 &&
                         b.x0 >= -0.5 - 1e-3 && b.x1 <= 0.5 + 1e-3 && b.y0 >= -0.375 - 1e-3 && b.y1 <= 0.375 + 1e-3 &&
                         (b.x1 - b.x0) > 0.3;
            if (!presets_ok) std::cout << "    preset " << name << " out of frame\n";
        }
        check("ifs: every preset draws, fitted inside its frame", presets_ok);
        check("ifs: an unknown preset is the fern", core::ifs_preset("Nope", 1.0) == core::ifs_preset("Fern", 1.0));
        {
            const auto w = core::ifs_weights(core::ifs_preset("Fern", 1.0));
            double sum = 0; for (double x : w) sum += x;
            check("ifs: weights sum to 1; the flat stem still gets its floor",
                  std::fabs(sum - 1) < 1e-12 && w[0] > 0.005 && w[1] > 0.6, std::to_string(w[0]));
        }
        check("ifs: stretch of a rotation is 1, of a half is 0.5",
              std::fabs(core::map_stretch({0.6, -0.8, 0.8, 0.6, 0, 0}) - 1.0) < 1e-12 &&
              std::fabs(core::map_stretch({0.5, 0, 0, 0.5, 3, 4}) - 0.5) < 1e-12);
        {
            Ifs grow; grow.maps = {{1.1, 0, 0, 0.5, 0, 0}};
            check("ifs: a map that grows is refused", !core::ifs_ok(grow) && !core::ifs_ok(Ifs{}));
        }
        {
            // Reframing keeps a map's place on the frame: its quad scales with it.
            const Map m{0.3, 0.1, -0.2, 0.4, 0.1, 0.05};
            const auto q0 = core::map_quad(m, 1.0), q1 = core::map_quad(core::reframed(m, 1.0, 0.5), 0.5);
            bool same = true;
            for (int i = 0; i < 4; ++i) same = same && std::fabs(q1.x[i] - q0.x[i]) < 1e-12 && std::fabs(q1.y[i] - 0.5 * q0.y[i]) < 1e-12;
            check("ifs: reframed maps keep their place on the frame", same);
        }
        {
            // Quarters tile the frame: its attractor is the whole frame, so
            // coloured from a photo it IS the photo.
            core::Image photo; photo.w = 2; photo.h = 2;
            photo.px = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff};
            Ifs q = core::ifs_preset("Quarters", 1.0);
            core::Image img;
            core::ChaosOptions o; o.threads = 2; o.photo = &photo; o.hits_per_pixel = 60;
            core::chaos_game(q, core::palette_named("Ember"), 0, 0, 1.0, 40, 40, img, o);
            const auto px = [&](int x, int y) { return img.px[static_cast<std::size_t>(y) * 40 + x]; };
            const auto near = [](std::uint32_t a, std::uint32_t b) {
                for (int sft : {16, 8, 0}) if (std::abs(int((a >> sft) & 255) - int((b >> sft) & 255)) > 40) return false;
                return true;
            };
            check("chaos: Quarters + photo gives back the photo (its corners)",
                  near(px(2, 2), 0xff0000) && near(px(37, 2), 0x00ff00) && near(px(2, 37), 0x0000ff) && near(px(37, 37), 0xffffff));
            core::Image a, b;
            core::ChaosOptions o1; o1.threads = 3;
            const Ifs fern = core::ifs_preset("Fern", 1.0);
            core::chaos_game(fern, core::palette_named("Moss"), 0, 0, 1.1, 64, 64, a, o1);
            core::chaos_game(fern, core::palette_named("Moss"), 0, 0, 1.1, 64, 64, b, o1);
            check("chaos: seeded -- the same picture twice", a.px == b.px && a.w == 64);
            std::size_t lit = 0;
            for (auto p : a.px) lit += p != core::pack(core::palette_named("Moss").inside);
            check("chaos: the fern lights some of the frame, not all", lit > 200 && lit < 64 * 64 * 6 / 10, std::to_string(lit));
            std::atomic<bool> cancel{true};
            core::ChaosOptions oc; oc.cancel = &cancel;
            check("chaos: cancel stops it", !core::chaos_game(fern, core::palette_named("Moss"), 0, 0, 1.1, 64, 64, a, oc));
            core::View iv; iv.family = core::Family::Ifs;
            core::Image r1, r2;
            core::RenderOptions ro; ro.threads = 3;
            core::render(iv, 64, 64, r1, ro);
            core::chaos_game(iv.ifs, iv.palette, iv.cx, iv.cy, iv.span, 64, 64, r2, {3, 1, nullptr, nullptr, 24});
            check("render: the IFS family goes to the chaos game", r1.px == r2.px);
            check("fp32: the IFS is the CPU's", !core::fp32_can_draw(iv, 600));
        }
        {
            using core::Document; using core::View;
            Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { Document::Loading l(d); d.put(Document::kView, View{}); }
            core::doc::set_family(j, d, core::Family::Ifs);
            check("ifs verbs: home frames the IFS", d.view().cx == 0 && d.view().span > 1.0);
            const int i = core::doc::ifs_add_map(j, d);
            check("ifs verbs: add gives the new index", i == static_cast<int>(d.view().ifs.maps.size()) - 1);
            Map m = d.view().ifs.maps[i];
            for (int k = 1; k <= 5; ++k) { m.e = 0.02 * k; core::doc::ifs_set_map(j, d, i, m, "Move map"); }
            check("ifs verbs: a drag of one map merges into one step", j.size() == 3, std::to_string(j.size()));
            m.a = 1.5;
            check("ifs verbs: a map that grows is refused", !core::doc::ifs_set_map(j, d, i, m, "Scale map"));
            core::doc::ifs_preset(j, d, "Sierpinski");
            while (d.view().ifs.maps.size() > 1) core::doc::ifs_remove_map(j, d, 0);
            check("ifs verbs: never fewer than one map", !core::doc::ifs_remove_map(j, d, 0));
            core::doc::set_photo(j, d, "/pics/wide.jpg", 0.5);
            check("ifs verbs: a photo reshapes the frame", d.view().ifs.frame_h == 0.5);
            while (j.can_undo()) j.undo();
            check("ifs verbs: undo walks it all back", d.view() == View{});
        }
        {
            // The editor's moves keep the copy's centre (e, f) where it is.
            const Map m{0.4, -0.1, 0.2, 0.3, 0.12, -0.07};
            const auto centre_kept = [&](const Map& r) { return r.e == m.e && r.f == m.f; };
            const Map t = core::turned(m, 0.7), k = core::scaled(m, 0.5), f = core::flipped(m);
            check("editor: turn, scale and flip keep the centre", centre_kept(t) && centre_kept(k) && centre_kept(f));
            check("editor: a turn keeps the size and adds the angle",
                  std::fabs(core::map_stretch(t) - core::map_stretch(m)) < 1e-12 &&
                  std::fabs(std::remainder(core::map_angle(t) - core::map_angle(m) - 0.7, 2 * M_PI)) < 1e-12);
            check("editor: scaling scales the stretch", std::fabs(core::map_stretch(k) - 0.5 * core::map_stretch(m)) < 1e-12);
            check("editor: flipping twice is nothing; once reverses the orientation",
                  core::flipped(f) == m && f.det() == -m.det());
            check("editor: move moves", core::moved(m, 0.1, 0.2).e == m.e + 0.1 && core::moved(m, 0.1, 0.2).f == m.f + 0.2);
            using core::Document; using core::View;
            Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { Document::Loading l(d); d.put(Document::kView, View{}); }
            const Map m0 = d.view().ifs.maps[1];
            core::doc::map_drag_begin(j, "Move map");
            for (int i = 1; i <= 20; ++i) core::doc::ifs_set_map(j, d, 1, core::moved(m0, 0.01 * i, 0), "Move map");
            core::doc::map_drag_end(j);
            check("editor: a drag is one step, named", j.size() == 1 && j.undo_label() == "Move map", j.undo_label());
            core::doc::map_drag_begin(j, "Scale map");
            core::doc::ifs_set_map(j, d, 1, core::scaled(m0, 0.5), "Scale map");
            core::doc::map_drag_cancel(j);
            check("editor: a cancelled drag keeps nothing", j.size() == 1 && d.view().ifs.maps[1] == core::moved(m0, 0.2, 0));
        }
    }

    {
        std::cout << "\n-- s006: auto-fit and the collage score --\n";
        // A photo: a sky-blue background, a white disc for a subject.
        core::Image ph; ph.w = 160; ph.h = 120; ph.px.assign(160 * 120, 0x4080ff);
        int disc = 0;
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 160; ++x)
                if ((x - 70) * (x - 70) + (y - 64) * (y - 64) < 40 * 40) { ph.px[y * 160 + x] = 0xf0f0e0; ++disc; }
        const core::Mask m = core::subject_mask(ph, 80);
        int on = 0; for (auto b : m.on) on += b;
        check("mask: the grid keeps the photo's shape", m.w == 80 && m.h == 60);
        check("mask: the disc is the subject, the sky is not",
              m.at(35, 32) && !m.at(2, 2) && !m.at(78, 58) && std::abs(on * 4 - disc) < disc / 10,
              std::to_string(on * 4) + " vs " + std::to_string(disc));
        const auto maps = core::auto_fit(m, 0.75);
        core::Ifs fit; fit.frame_h = 0.75; fit.maps = maps;
        const auto sc = core::collage_score(fit, m);
        check("auto-fit: the copies draw (every one shrinks)", core::ifs_ok(fit) && maps.size() <= core::kMaxMaps,
              std::to_string(maps.size()) + " maps");
        check("auto-fit: the copies of the disc cover most of the disc", sc.covered > 0.6, std::to_string(sc.covered));
        check("auto-fit: little spills onto the sky", sc.spill < 0.15, std::to_string(sc.spill));
        const auto few = core::auto_fit(m, 0.75, 5);
        check("auto-fit: a cap keeps the biggest", few.size() == 5 && few.front().a >= few.back().a);
        core::Image flat; flat.w = 40; flat.h = 30; flat.px.assign(1200, 0x808080);
        check("auto-fit: no subject gives Quarters",
              core::auto_fit(core::subject_mask(flat), 0.75) == core::ifs_preset("Quarters", 0.75).maps);
        {
            // A full-frame subject: Quarters is a perfect collage of it.
            core::Mask full; full.w = 40; full.h = 30; full.on.assign(1200, 1);
            const auto q = core::collage_score(core::ifs_preset("Quarters", 0.75), full);
            check("score: Quarters is a perfect collage of a full frame", q.covered == 1.0 && q.spill == 0.0);
            check("auto-fit: a full frame gives Quarters", core::auto_fit(full, 0.75) == core::ifs_preset("Quarters", 0.75).maps);
            const auto qd = core::collage_score(core::ifs_preset("Quarters", 0.75), m);
            check("score: auto-fit beats Quarters on the disc", sc.spill < qd.spill && sc.covered > qd.covered,
                  std::to_string(qd.covered) + " / " + std::to_string(qd.spill));
        }
    }

    {
        std::cout << "\n-- s007: fractal decode --\n";
        // A photo with structure: a diagonal gradient, a disc, a bar.
        core::Image ph; ph.w = 160; ph.h = 120; ph.px.resize(160 * 120);
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 160; ++x) {
                core::Rgb c{static_cast<std::uint8_t>(x * 255 / 159), static_cast<std::uint8_t>(y * 2), 90};
                if ((x - 60) * (x - 60) + (y - 60) * (y - 60) < 30 * 30) c = {240, 220, 40};
                if (y > 95 && y < 105) c = {20, 30, 160};
                ph.px[static_cast<std::size_t>(y) * 160 + x] = core::pack(c);
            }
        const core::PifsCode code = core::pifs_encode(ph, 8, 3);
        check("pifs: the code is whole blocks", code.w == 160 && code.h == 120 && code.block == 8 &&
              code.blocks.size() == 20u * 15u, std::to_string(code.w) + "x" + std::to_string(code.h));
        bool contract = true;
        for (const auto& b : code.blocks)
            for (int c = 0; c < 3; ++c) contract = contract && std::fabs(b.s[c]) <= core::kMaxContrast + 1e-6;
        check("pifs: every block shrinks (|s| < 1): decoding converges", contract);
        core::Image d10, d16, d0;
        core::pifs_decode(code, 160, 120, 10, d10, 3);
        core::pifs_decode(code, 160, 120, 16, d16, 3);
        core::pifs_decode(code, 160, 120, 0, d0, 3);
        const double err = core::image_difference(d10, ph);
        check("pifs: decoded from grey, it is the photo again", err < 10.0, std::to_string(err));
        check("pifs: zero steps is the grey it starts from", d0.px.front() == core::pack({128, 128, 128}) &&
              core::image_difference(d0, ph) > 40);
        check("pifs: it has converged by 10 steps", core::image_difference(d10, d16) < 1.0,
              std::to_string(core::image_difference(d10, d16)));
        core::Image big;
        core::pifs_decode(code, 480, 360, 10, big, 3);
        const double err3 = core::image_difference(core::resized(big, 160, 120), ph);
        check("pifs: decoded at 3x, shrunk back, it still matches", big.w == 480 && err3 < 12.0, std::to_string(err3));
        {   // s007: deep zoom refines through the code's maps instead of magnifying.
            core::Image base, x4;
            core::pifs_decode(code, 160, 120, 10, base, 3);
            core::pifs_decode(code, 640, 480, 12, x4, 3);
            core::Image r0 = x4, r2 = x4;
            for (int y = 0; y < 480; ++y)
                for (int x = 0; x < 640; ++x) {
                    const double ex = (x + 0.5) / 4, ey = (y + 0.5) / 4;
                    r0.px[static_cast<std::size_t>(y) * 640 + x] = core::pack(core::pifs_refine(code, base, ex, ey, 0));
                    r2.px[static_cast<std::size_t>(y) * 640 + x] = core::pack(core::pifs_refine(code, base, ex, ey, 2));
                }
            const double e0 = core::image_difference(r0, x4), e2 = core::image_difference(r2, x4);
            check("pifs: refine at 0 levels is the base, sampled",
                  core::image_difference(core::resized(r0, 160, 120), base) < 3.0);
            check("pifs: refine 2 levels deep is the 4x decode", e2 < 4.0, std::to_string(e2));
            check("pifs: and closer to it than magnifying", e2 < e0, std::to_string(e2) + " < " + std::to_string(e0));
        }
        const core::PifsCode coarse = core::pifs_encode(ph, 16, 3);
        core::Image dc;
        core::pifs_decode(coarse, 160, 112, 10, dc, 3);
        check("pifs: coarse blocks are rougher than fine", coarse.h == 112 &&
              core::image_difference(dc, core::resized(ph, 160, 112)) > err - 1e-9);
        std::atomic<bool> stop{true};
        check("pifs: cancel stops the encode", core::pifs_encode(ph, 8, 1, &stop).empty());
        core::Image tmp;
        check("pifs: cancel stops the decode", !core::pifs_decode(code, 160, 120, 10, tmp, 1, &stop));
        const auto c1 = core::pifs_code_cached(ph, 8), c2 = core::pifs_code_cached(ph, 8);
        check("pifs: the code is cached", c1 && c1 == c2 && c1->blocks.size() == code.blocks.size());
        const auto i1 = core::pifs_decode_cached(c1, 100, 75, 10), i2 = core::pifs_decode_cached(c1, 100, 75, 10);
        check("pifs: the decode is cached", i1 && i1 == i2 && i1->w == 100);

        core::View v; v.family = core::Family::Decode; v.ifs.frame_h = 0.75;
        v = core::home_of(v);
        core::Image r, none;
        core::RenderOptions ro; ro.threads = 3; ro.photo = &ph;
        core::render(v, 200, 150, r, ro);
        core::RenderOptions rn; rn.threads = 3;
        core::render(v, 200, 150, none, rn);
        const auto centre = r.px[75 * 200 + 100 - 15];
        check("render: Decode draws the photo in its frame", core::image_difference(r, none) > 20 &&
              r.px[0] == core::pack(v.palette.inside) && centre != core::pack(v.palette.inside));
        check("render: Decode with no photo is the inside colour",
              std::all_of(none.px.begin(), none.px.end(), [&](auto p) { return p == core::pack(v.palette.inside); }));
        check("fp32: Decode is the CPU's", !core::fp32_can_draw(v, 600));
        {
            using core::Document; using core::View;
            Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { Document::Loading l(d); d.put(Document::kView, View{}); }
            check("decode verbs: only 4, 8, 16", !core::doc::decode_block(j, d, 5) && core::doc::decode_block(j, d, 4));
            for (int k = 0; k <= 20; ++k) core::doc::decode_iterations(j, d, k);
            check("decode verbs: steps merge and clamp", j.size() == 2 && d.view().decode.iterations == core::kMaxDecodeIter);
            j.undo(); j.undo();
            check("decode verbs: undo", d.view() == View{});
        }
    }

    {
        std::cout << "\n-- s008: blend / mask --\n";
        const auto mx = [](const core::BlendMask& m) { return *std::max_element(m.a.begin(), m.a.end()); };
        const auto mn = [](const core::BlendMask& m) { return *std::min_element(m.a.begin(), m.a.end()); };
        const core::BlendMask p0 = core::mask_base(core::MaskBase::Photo, 0.75, nullptr, 200);
        const core::BlendMask f1 = core::mask_base(core::MaskBase::Fractal, 0.75, nullptr, 200);
        check("mask: the raster has the photo's shape", p0.w == 200 && p0.h == 150 && p0.a.size() == 200u * 150u);
        check("mask: Photo is all photo, Fractal all fractal", mx(p0) == 0.0f && mn(f1) == 1.0f);
        check("mask: around the subject with no subject is all photo",
              mx(core::mask_base(core::MaskBase::Subject, 0.75, nullptr, 200)) == 0.0f);
        core::Mask disc; disc.w = 64; disc.h = 48; disc.on.resize(64 * 48);
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 64; ++x) disc.on[y * 64 + x] = (x - 32) * (x - 32) + (y - 24) * (y - 24) < 15 * 15;
        const core::BlendMask sub = core::mask_base(core::MaskBase::Subject, 0.75, &disc, 200);
        check("mask: around the subject keeps the subject photo, the rest fractal",
              sub.sample(0.5, 0.5) < 0.01f && sub.sample(0.02, 0.03) > 0.99f);
        const float edge = sub.sample(0.5 + 15.0 / 64, 0.5);
        check("mask: and its edge is soft", edge > 0.1f && edge < 0.9f, std::to_string(edge));

        core::Stroke st; st.radius = 0.1f; st.hardness = 1.0f; st.pts = {0.5f, 0.5f};
        core::BlendMask m = p0;
        core::paint_stroke(m, st);
        check("brush: a hard dab is fractal inside its radius, photo outside",
              m.sample(0.5, 0.5) > 0.99f && m.sample(0.55, 0.5) > 0.99f && m.sample(0.65, 0.5) == 0.0f);
        st.hardness = 0.0f;
        core::BlendMask soft = p0;
        core::paint_stroke(soft, st);
        const float mid = soft.sample(0.55, 0.5);
        check("brush: a soft dab fades to its rim", soft.sample(0.5, 0.5) > 0.95f && mid > 0.2f && mid < 0.8f,
              std::to_string(mid));
        core::Stroke back = st; back.fractal = false; back.hardness = 1.0f; back.radius = 0.2f;
        core::paint_stroke(m, back);
        check("brush: painting the photo back undoes it", mx(m) == 0.0f);
        core::Stroke fast; fast.radius = 0.05f; fast.pts = {0.1f, 0.2f, 0.9f, 0.7f};
        core::Stroke slow = fast; slow.pts.clear();
        for (int k = 0; k <= 40; ++k) { slow.pts.push_back(0.1f + 0.8f * k / 40); slow.pts.push_back(0.2f + 0.5f * k / 40); }
        core::BlendMask a = p0, b = p0;
        core::paint_stroke(a, fast);
        core::paint_stroke(b, slow);
        float worst = 0;
        for (std::size_t i = 0; i < a.a.size(); ++i) worst = std::max(worst, std::fabs(a.a[i] - b.a[i]));
        check("brush: a slow stroke paints what a fast one does (no pile-up)", worst < 0.02f, std::to_string(worst));

        {   // The cache: grown point by point, it is always the whole recipe.
            core::MaskCache cache;
            core::Blend bl; bl.base = core::MaskBase::Subject;
            bl.strokes.push_back(fast);
            core::Stroke grow; grow.fractal = false; grow.radius = 0.08f; grow.pts = {0.5f, 0.5f};
            bl.strokes.push_back(grow);
            bool same = true;
            for (int k = 0; k < 6; ++k) {
                bl.strokes.back().pts.push_back(0.5f + 0.05f * k);
                bl.strokes.back().pts.push_back(0.5f - 0.03f * k);
                same = same && cache.get(bl, 0.75, &disc).a == core::blend_mask(bl, 0.75, &disc).a;
            }
            bl.strokes.pop_back();   // an undo
            same = same && cache.get(bl, 0.75, &disc).a == core::blend_mask(bl, 0.75, &disc).a;
            bl.base = core::MaskBase::Fractal;
            same = same && cache.get(bl, 0.75, &disc).a == core::blend_mask(bl, 0.75, &disc).a;
            check("mask cache: grown, undone, rebased -- always the whole recipe", same);
        }

        core::View v;
        v.trap = {false, "x.png", 0.25, -0.5, 2.0};
        const core::Frame tf = core::photo_frame(v, 0.5);
        check("frame: the escape families' photo is the trap's rectangle",
              tf.cx == 0.25 && tf.cy == -0.5 && tf.w == 2.0 && tf.h == 1.0);
        v.family = core::Family::Decode;
        v.ifs.frame_h = 0.75;
        const core::Frame df = core::photo_frame(v, 0.5);
        check("frame: the IFS and the decode use their own frame", df.cx == 0 && df.w == 1.0 && df.h == 0.75);

        core::Image ph; ph.w = 40; ph.h = 30; ph.px.assign(40 * 30, core::pack({200, 100, 50}));
        v.cx = 0; v.cy = 0; v.span = 1.5;   // the frame (0.75 tall) is half the window's height
        core::Image layer;
        core::blend_layer(v, 200, 100, ph, p0, layer, 2);
        check("layer: the photo, opaque, in its frame", layer.at(100, 50) == (0xFF000000u | core::pack({200, 100, 50})));
        check("layer: transparent outside it", layer.at(5, 5) == 0 && layer.at(100, 2) == 0);
        core::blend_layer(v, 200, 100, ph, f1, layer, 2);
        check("layer: transparent where the mask is fractal",
              std::all_of(layer.px.begin(), layer.px.end(), [](auto p) { return p == 0; }));
        core::blend_layer(v, 200, 100, ph, soft, layer, 2);
        core::Image base; base.w = 200; base.h = 100; base.px.assign(200 * 100, core::pack({0, 0, 255}));
        core::composite(base, layer);
        const auto r = [&](int x, int y) { return (base.at(x, y) >> 16) & 255; };
        const auto bl = [&](int x, int y) { return base.at(x, y) & 255; };
        check("composite: the photo where it is photo, the fractal where it is fractal, a mix between",
              r(125, 50) == 200 && bl(100, 50) > 240 && r(5, 5) == 0 && r(103, 50) > 20 && r(103, 50) < 190,
              std::to_string(r(125, 50)) + " " + std::to_string(bl(100, 50)) + " " + std::to_string(r(5, 5)) + " " + std::to_string(r(103, 50)));

        {
            using core::Document;
            Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { Document::Loading l(d); d.put(Document::kView, core::View{}); }
            core::Stroke brush; brush.radius = 0.07f;
            core::doc::stroke_begin(j, d, brush, 0.1, 0.1);
            for (int k = 1; k <= 30; ++k) core::doc::stroke_to(j, d, 0.1 + 0.02 * k, 0.1);
            core::doc::stroke_end(j);
            const core::View after = d.view();
            check("stroke: one step, the blend turned on, every point kept",
                  j.size() == 1 && after.blend.on && after.blend.strokes.size() == 1 &&
                  after.blend.strokes[0].pts.size() == 62 && j.undo_label() == "Paint the fractal");
            core::doc::stroke_begin(j, d, brush, 0.5, 0.5);
            core::doc::stroke_to(j, d, 0.6, 0.6);
            core::doc::stroke_cancel(j);
            check("stroke: cancel keeps nothing", j.size() == 1 && d.view() == after);
            brush.radius = 99;
            core::doc::stroke_begin(j, d, brush, 0.5, 0.5);
            core::doc::stroke_end(j);
            check("stroke: the brush size is clamped", d.view().blend.strokes.back().radius == static_cast<float>(core::kMaxBrush));
            core::doc::blend_clear(j, d);
            check("clear: the strokes go, the blend stays", d.view().blend.strokes.empty() && d.view().blend.on);
            j.undo(); j.undo(); j.undo();
            check("blend verbs: undo walks back to the start", d.view() == core::View{});
        }
    }

    {
        std::cout << "\n-- s009: export --\n";
        const auto same_share = [](const core::Image& a, const core::Image& b) {
            if (a.w != b.w || a.h != b.h || a.px.empty()) return 0.0;
            std::size_t n = 0;
            for (std::size_t i = 0; i < a.px.size(); ++i) n += a.px[i] == b.px[i];
            return static_cast<double>(n) / a.px.size();
        };
        core::View v;   // the Seahorse valley, a little in: auto iterations are not 256
        v.cx = -0.745; v.cy = 0.11; v.span = 0.05;
        core::View fixed = v; fixed.max_iter = v.iterations(); fixed.auto_iter = false;
        const core::View t = core::tile_view(v, 1300, 700, 512, 512, 512, 188);
        check("tile: iterations fixed at the big view's", !t.auto_iter && t.max_iter == v.iterations() &&
              t.iterations() == v.iterations());
        check("tile: the same plane units per pixel", std::fabs(t.span / 188 - v.span / 700) < 1e-18);
        core::ExportOptions eo; eo.w = 1300; eo.h = 700; eo.threads = 3;
        std::vector<double> prog;
        eo.progress = [&](double p) { prog.push_back(p); };
        core::Image tiled, whole;
        const bool ok = core::export_image(v, eo, tiled);
        core::RenderOptions ro; ro.threads = 3;
        core::render(fixed, 1300, 700, whole, ro);
        const double sh = same_share(tiled, whole);
        check("export: tiled is the whole picture, seamless", ok && sh > 0.999, std::to_string(sh));
        check("export: progress climbs to 1, tile by tile",
              prog.size() == 1 + 3 * 2 && prog.front() == 0.0 && prog.back() == 1.0 &&
              std::is_sorted(prog.begin(), prog.end()));
        std::atomic<bool> stop{true};
        eo.cancel = &stop;
        core::Image dummy;
        check("export: cancel stops it", !core::export_image(v, eo, dummy));
        eo.cancel = nullptr; eo.progress = nullptr;
        check("export: refuses the impossible",
              !core::export_refusal(v, 20000, 100).empty() && !core::export_refusal(v, 12000, 12000).empty() &&
              core::export_refusal(v, 8000, 6000).empty() && !core::export_refusal(v, 0, 10).empty());
        core::View iv; iv.family = core::Family::Ifs;
        iv = core::home_of(iv);
        check("export: the IFS (one piece) has a smaller limit",
              !core::export_refusal(iv, 8000, 6000).empty() && core::export_refusal(iv, 6000, 4000).empty());
        {
            eo.w = 400; eo.h = 300;
            core::Image a, b;
            core::export_image(iv, eo, a);
            core::render(iv, 400, 300, b, ro);
            check("export: the IFS is the chaos game in one piece", same_share(a, b) == 1.0);
        }
        // The decode and the blend, tiled, against one piece.
        core::Image ph; ph.w = 96; ph.h = 72; ph.px.resize(96 * 72);
        for (int y = 0; y < 72; ++y)
            for (int x = 0; x < 96; ++x)
                ph.px[y * 96 + x] = core::pack({static_cast<std::uint8_t>(x * 2), static_cast<std::uint8_t>(y * 3),
                                                static_cast<std::uint8_t>((x - 48) * (x - 48) + (y - 36) * (y - 36) < 400 ? 230 : 40)});
        core::View dv; dv.family = core::Family::Decode;
        dv.ifs.frame_h = 0.75;
        dv = core::home_of(dv);
        dv.span *= 0.6;
        eo.w = 1100; eo.h = 700; eo.photo = &ph;
        {
            core::Image a, b;
            core::export_image(dv, eo, a);
            core::RenderOptions rp = ro; rp.photo = &ph;
            core::render(dv, 1100, 700, b, rp);
            const double ds = same_share(a, b);
            check("export: the decode tiles seamlessly", ds > 0.999, std::to_string(ds));
        }
        {
            core::View bv = v;
            bv.trap = {false, "ph", -0.745, 0.11, 0.03};
            bv.blend.on = true; bv.blend.base = core::MaskBase::Photo;
            bv.blend.strokes.push_back({true, 0.2f, 0.5f, {0.2f, 0.5f, 0.8f, 0.5f}});
            const core::BlendMask m = core::blend_mask(bv.blend, 0.75, nullptr);
            eo.w = 1300; eo.h = 700; eo.mask = &m;
            core::Image a, b, layer;
            core::export_image(bv, eo, a);
            core::View bf = bv; bf.max_iter = bv.iterations(); bf.auto_iter = false;
            core::render(bf, 1300, 700, b, ro);
            core::blend_layer(bf, 1300, 700, ph, m, layer, 3);
            core::composite(b, layer);
            const double bs = same_share(a, b);
            std::size_t photo_px = 0;
            for (auto p : layer.px) photo_px += (p >> 24) == 255;
            check("export: the blend is laid over every tile", bs > 0.999 && photo_px > 1000,
                  std::to_string(bs) + ", " + std::to_string(photo_px) + " photo px");
        }
    }

    {
        std::cout << "\n-- s010: flight --\n";
        const core::Key a{-0.6, 0.0, 3.0, 0, 0}, deep{-0.6, 0.0, 3e-3, 0, 0};
        const core::Leg z = core::leg_between(a, deep);
        check("leg: one centre is a pure zoom", z.pure_zoom && std::fabs(z.S - std::log(1000.0) / core::kFlightRho) < 1e-9);
        bool mono = true;
        for (int k = 1; k <= 50; ++k) mono = mono && z.at(z.S * k / 50).span < z.at(z.S * (k - 1) / 50).span;
        check("leg: and the span shrinks all the way", mono && z.at(z.S).span == deep.span);
        const core::Key l{-1.5, 0.0, 0.01, 0, 0}, r{0.3, 0.0, 0.01, 0, 0};
        const core::Leg far = core::leg_between(l, r);
        const core::Key mid = far.at(far.S / 2);
        check("leg: far apart, it zooms out, across, and back in",
              !far.pure_zoom && mid.span > 20 * l.span && std::fabs(mid.cx - (-0.6)) < 1e-6);
        check("leg: it starts and ends exactly on the keys",
              far.at(0).cx == l.cx && far.at(0).span == l.span && far.at(far.S) == r);
        double worst = 0;
        for (int k = 1; k <= 400; ++k) {
            const core::Key p = far.at(far.S * (k - 1) / 400), q = far.at(far.S * k / 400);
            worst = std::max(worst, std::hypot(q.cx - p.cx, q.cy - p.cy) / std::min(p.span, q.span));
            worst = std::max(worst, std::fabs(std::log(q.span / p.span)));
        }
        check("leg: smooth -- no step moves more than a tenth of the view", worst < 0.1, std::to_string(worst));

        core::View v;
        v.family = core::Family::Julia;
        v.track.keys = {a, {-0.2, 0.3, 0.1, -0.8, 0.156}, {0.1, -0.1, 0.5, -0.4, 0.6}};
        v.track.keys[0].jr = -0.8; v.track.keys[0].ji = 0.0;
        const double T = core::track_seconds(v.track);
        check("track: its length is its legs'", std::fabs(T - core::leg_seconds(core::leg_between(v.track.keys[0], v.track.keys[1]), 1.0) -
                                                         core::leg_seconds(core::leg_between(v.track.keys[1], v.track.keys[2]), 1.0)) < 1e-9);
        const core::View t0 = core::track_view(v, 0), t1 = core::track_view(v, T), th = core::track_view(v, T * 0.3);
        check("track: starts on key 1, ends on the last", core::key_of(t0) == v.track.keys[0] && core::key_of(t1) == v.track.keys[2]);
        check("track: the Julia constant morphs on the way", th.ji > 0.01 && th.ji < 0.155, std::to_string(th.ji));
        check("track: the rest of the view is the view's", th.family == v.family && th.palette == v.palette && th.track == v.track);
        v.track.loop = true;
        const double TL = core::track_seconds(v.track);
        check("track: a loop flies home and wraps", TL > T && core::key_of(core::track_view(v, TL)) == v.track.keys[0] &&
              core::key_of(core::track_view(v, TL + 0.5)) == core::key_of(core::track_view(v, 0.5)));

        core::View m;   // the Mandelbrot: a random tour
        const core::Track r1 = core::random_track(m, 7), r2 = core::random_track(m, 7), r3 = core::random_track(m, 8);
        check("random: the same seed, the same tour; another seed, another", r1 == r2 && !(r1 == r3));
        check("random: from home, looping, with dives and pull-backs",
              r1.loop && r1.keys.size() == 9 && r1.keys.front() == core::key_of(core::home_of(m)));
        bool edge = true, gpu = true;
        for (std::size_t i = 1; i < r1.keys.size(); ++i) {
            core::View kv = m;
            kv.cx = r1.keys[i].cx; kv.cy = r1.keys[i].cy; kv.span = r1.keys[i].span;
            edge = edge && core::interest_at(kv, kv.cx, kv.cy, kv.span / 40, kv.iterations()) > 0;
            gpu = gpu && core::fp32_can_draw(kv, 800);
        }
        check("random: every stop is on the edge of the set, not flat", edge);
        check("random: and shallow enough for the GPU to fly it live", gpu);
        core::View dv; dv.family = core::Family::Decode;
        const core::Track rd = core::random_track(dv, 3);
        bool inframe = rd.keys.size() > 2;
        for (const auto& k : rd.keys) inframe = inframe && std::fabs(k.cx) <= 0.5 && k.span > 0;
        check("random: the decode tours its frame", inframe);
        {
            using core::Document;
            Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { Document::Loading ld(d); d.put(Document::kView, core::View{}); }
            check("keys: add returns the index; the same view twice is refused",
                  core::doc::track_add_key(j, d) == 0 && core::doc::track_add_key(j, d) == -1 && j.size() == 1);
            for (int k = 0; k < 10; ++k) core::doc::track_speed(j, d, 0.5 * k);
            check("keys: speed merges and clamps", j.size() == 2 && d.view().track.speed == core::kMaxFlightSpeed);
            core::doc::track_random(j, d, 5);
            check("keys: a random flight is one step", j.size() == 3 && d.view().track.keys.size() == 9);
            j.undo(); j.undo(); j.undo();
            check("keys: undo walks back", d.view() == core::View{});
        }
    }

    {
        std::cout << "\n-- s011: smooth video --\n";
        core::Image big; big.w = 4; big.h = 2;
        big.px = {core::pack({0, 0, 0}), core::pack({255, 255, 255}), core::pack({10, 20, 30}), core::pack({10, 20, 30}),
                  core::pack({255, 255, 255}), core::pack({0, 0, 0}), core::pack({10, 20, 30}), core::pack({14, 24, 34})};
        const core::Image small = core::downsampled(big, 2);
        check("smoothing: the samples are averaged", small.w == 2 && small.h == 1 &&
              small.px[0] == core::pack({128, 128, 128}) && small.px[1] == core::pack({11, 21, 31}));
        // The Seahorse valley's filaments: finer than a pixel.
        core::View v; v.cx = -0.7453; v.cy = 0.1127; v.span = 0.006;
        const auto luma = [](std::uint32_t p) { return 0.299 * ((p >> 16) & 255) + 0.587 * ((p >> 8) & 255) + 0.114 * (p & 255); };
        const auto grain = [&](const core::Image& im) {   // how much a pixel differs from its neighbours
            double g = 0;
            for (int y = 1; y + 1 < im.h; ++y)
                for (int x = 1; x + 1 < im.w; ++x)
                    g += std::fabs(luma(im.at(x, y)) - 0.25 * (luma(im.at(x - 1, y)) + luma(im.at(x + 1, y)) +
                                                           luma(im.at(x, y - 1)) + luma(im.at(x, y + 1))));
            return g / ((im.w - 2) * (im.h - 2));
        };
        const auto flicker = [](const core::Image& a, const core::Image& b) { return core::image_difference(a, b); };
        core::ExportOptions eo; eo.w = 320; eo.h = 240; eo.threads = 3;
        core::View v2 = v; v2.span *= 0.995;   // the next frame of a slow zoom
        core::Image a1, b1, a3, b3;
        core::export_image(v, eo, a1); core::export_image(v2, eo, b1);
        eo.supersample = 3;
        core::export_image(v, eo, a3); core::export_image(v2, eo, b3);
        const double g1 = grain(a1), g3 = grain(a3), f1 = flicker(a1, b1), f3 = flicker(a3, b3);
        check("smoothing: 3 x 3 samples take the grain out of the edge", g3 < 0.7 * g1,
              std::to_string(g1) + " -> " + std::to_string(g3));
        check("smoothing: and the frame-to-frame shimmer", f3 < 0.8 * f1, std::to_string(f1) + " -> " + std::to_string(f3));
        check("smoothing: the picture is the same picture", core::image_difference(a1, a3) < 20.0,
              std::to_string(core::image_difference(a1, a3)));
        core::View iv; iv.family = core::Family::Ifs;
        check("smoothing: the IFS limit counts the samples",
              core::export_refusal(iv, 3000, 2000, 1).empty() && !core::export_refusal(iv, 3000, 2000, 3).empty());

        core::View fv;
        fv.track.keys = {{-0.6, 0, 3, 0, 0}, {-0.745, 0.11, 3e-3, 0, 0}, {-0.1, 0.9, 0.1, 0, 0}};
        const core::View st = core::flight_steady(fv);
        bool same = true;
        for (int k = 0; k <= 20; ++k)
            same = same && core::track_view(st, core::track_seconds(st.track) * k / 20).iterations() == st.max_iter;
        check("flight: one iteration count, the deepest key's, for every frame",
              !st.auto_iter && st.max_iter == core::auto_iterations(3e-3) && same);
        fv.auto_iter = false; fv.max_iter = 777;
        check("flight: a fixed count stays fixed", core::flight_steady(fv).max_iter == 777);
    }

    {
        std::cout << "\n-- s012: video size --\n";
        const auto has = [](const std::vector<std::string>& v, std::initializer_list<const char*> seq) {
            std::vector<std::string> want(seq.begin(), seq.end());
            return std::search(v.begin(), v.end(), want.begin(), want.end()) != v.end();
        };
        using Q = core::VideoQuality;
        const auto x = core::video_encode_args("libx264", 1920, 1080, 30);
        check("video: libx264 is H.264, CRF 24, preset slow", core::is_h264("libx264") &&
              has(x, {"-c:v", "libx264"}) && has(x, {"-crf", "24"}) && has(x, {"-preset", "slow"}));
        check("video: yuv420p and faststart (plays anywhere, starts at once)",
              has(x, {"-pix_fmt", "yuv420p"}) && has(x, {"-movflags", "+faststart"}));
        check("video: small / high quality move the CRF",
              has(core::video_encode_args("libx264", 1920, 1080, 30, Q::Small), {"-crf", "28"}) &&
              has(core::video_encode_args("libx264", 1920, 1080, 30, Q::High), {"-crf", "20"}));
        const auto o = core::video_encode_args("libopenh264", 1920, 1080, 30);
        check("video: openh264 gets a bitrate from the size", core::is_h264("libopenh264") && has(o, {"-b:v", "15552k"}));
        check("video: mpeg4 and VP9 are not H.264; WebM has no faststart",
              !core::is_h264("mpeg4") && !core::is_h264("libvpx-vp9") &&
              !has(core::video_encode_args("libvpx-vp9", 1280, 720, 30), {"-movflags", "+faststart"}));
        const double mb = core::video_megabytes("libx264", 1920, 1080, 30, 60);
        check("video: a minute of 1080p, balanced, is about 100 MB", mb > 80 && mb < 150);
        check("video: a small file is smaller", core::video_megabytes("libx264", 1920, 1080, 30, 60, Q::Small) < mb);
    }

    {
        std::cout << "\n-- s013: landscape --\n";
        using core::LandStyle;
        // A painted test card: blue sky over a green hill whose crest runs
        // from high on the left (row 0.25) to low on the right (row 0.55).
        core::Image card; card.w = 320; card.h = 200;
        card.px.resize(static_cast<std::size_t>(card.w) * card.h);
        const auto crest = [](double u) { return 0.25 + 0.30 * u; };
        for (int y = 0; y < card.h; ++y)
            for (int x = 0; x < card.w; ++x) {
                const bool sky = static_cast<double>(y) / card.h < crest(static_cast<double>(x) / card.w);
                card.px[static_cast<std::size_t>(y) * card.w + x] =
                    sky ? core::pack({90, 150, 230}) : core::pack({60, 120, 40});
            }
        const auto sk = core::skyline(card, 64);
        double worst = 0;
        for (int c = 4; c < 60; ++c) worst = std::max(worst, std::fabs(sk[c] - crest((c + 0.5) / 64.0)));
        check("skyline: found where the sky meets the hill (within 4%)", worst < 0.04);
        const auto lc = core::photo_colours(card);
        check("photo colours: the sky is the photo's blue, the near land its green",
              lc.sky_top.b > 200 && lc.sky_top.r < 120 && lc.grass.g > lc.grass.r && lc.grass.g > lc.grass.b);

        core::Land L;
        const core::Terrain a = core::build_terrain(L, nullptr, 256);
        const core::Terrain b = core::build_terrain(L, nullptr, 256);
        check("terrain: the same seed builds the same land", a.h == b.h);
        core::Land L2 = L; L2.seed = 2;
        check("terrain: another seed builds another", core::build_terrain(L2, nullptr, 256).h != a.h);
        check("terrain: it repeats (no edge to fall off)",
              std::fabs(a.height(0.3, 0.7) - a.height(0.3 + core::kLandWorld, 0.7 - core::kLandWorld)) < 1e-9);
        check("terrain: home is a valley floor, under a third of the peaks", a.height(0, 0) < 0.34 * a.hmax);
        core::Land rough = L, smooth = L;
        rough.rough = 1.0; smooth.rough = 0.0;
        const auto bumpiness = [](const core::Terrain& t) {   // mean step between neighbours
            double s = 0;
            for (int i = 0; i + 1 < t.n; ++i) s += std::fabs(t.h[static_cast<std::size_t>(100) * t.n + i + 1] - t.h[static_cast<std::size_t>(100) * t.n + i]);
            return s / t.n;
        };
        check("terrain: rougher land has more small-scale relief",
              bumpiness(core::build_terrain(rough, nullptr, 256)) > 1.3 * bumpiness(core::build_terrain(smooth, nullptr, 256)));
        core::Land al = L; al.style = LandStyle::Alien;
        al.erosion = al.rivers = 0;   // (the style itself, before any rain)
        const auto at = core::build_terrain(al, nullptr, 256);
        int flat = 0;   // mesas: many neighbours at exactly the same height band
        for (int i = 0; i + 1 < at.n; ++i)
            flat += std::fabs(at.h[static_cast<std::size_t>(50) * at.n + i + 1] - at.h[static_cast<std::size_t>(50) * at.n + i]) < 1e-3;
        check("terrain: Alien is terraced (flat tops)", flat > at.n / 3);

        // The camera.
        core::View v = core::home_of(core::View{}, core::Family::Landscape);
        check("landscape: home stands at the origin, 250 m up, facing north",
              v.cx == 0 && v.cy == 0 && v.span == 0.25 && v.land.heading == 0);
        const core::View fw = core::panned_by(v, 0, 100, 800, 600);
        check("landscape: dragging down walks forward (north)", fw.cy > v.cy && std::fabs(fw.cx - v.cx) < 1e-12);
        core::View east = v; east.land.heading = 90;
        const core::View fe = core::panned_by(east, 0, 100, 800, 600);
        check("landscape: ... facing east, it walks east", fe.cx > east.cx && std::fabs(fe.cy - east.cy) < 1e-12);
        const core::View up = core::zoomed_at(v, 10, 10, 800, 600, 0.5);
        check("landscape: the wheel climbs, and only climbs", up.span == 0.5 && up.cx == v.cx && up.cy == v.cy);
        check("landscape: no box zoom in a world", core::boxed(v, 10, 10, 300, 200, 800, 600, false) == v);
        check("landscape: drawn by the CPU", !core::fp32_can_draw(v, 600));

        // Pictures.
        const auto t = core::land_terrain(v.land, nullptr);
        const core::Rgb skyc = core::land_sample(v, *t, 400, 300, 200, 5);
        check("render: the top of the frame is sky (blue)", skyc.b > skyc.r && skyc.b > 150);
        core::View down = v; down.land.pitch = -60;
        const core::Rgb gnd = core::land_sample(down, *t, 400, 300, 200, 290);
        check("render: looking down, the bottom is land, not sky", !(gnd.b > gnd.r + 40 && gnd.b > 150));
        core::View dusk = v; dusk.land.sun_el = 2; dusk.land.sun_az = 0;   // the sun ahead, on the horizon
        const core::Rgb glow = core::land_sample(dusk, *t, 400, 300, 200, 50);
        const core::Rgb noon = core::land_sample(v, *t, 400, 300, 200, 50);
        check("render: a low sun ahead warms the sky", glow.r > noon.r);
        core::Image whole, tiled;
        core::LandRenderOptions lo;
        core::render_land(v, 160, 100, 0, 0, 160, 100, whole, lo);
        core::render_land(v, 160, 100, 40, 30, 50, 40, tiled, lo);
        bool same = true;
        for (int y = 0; y < 40; ++y) for (int x = 0; x < 50; ++x) same &= tiled.at(x, y) == whole.at(40 + x, 30 + y);
        check("render: a tile of the frame is that part of the whole (export)", same);

        // The photo as a reference: its skyline, high on the left and low on
        // the right, becomes the land's.
        core::Land pl = v.land; pl.follow = 1.0; pl.water = 0; pl.snow = 1;
        const auto pt = core::land_terrain(pl, &card);
        core::View pv = v; pv.land = pl;
        const auto land_row = [&](int x) {   // first row from the top that is not sky
            for (int y = 0; y < 200; ++y) {
                const core::Rgb c = core::land_sample(pv, *pt, 320, 200, x, y);
                if (!(c.b > 170 && c.b > c.g + 25)) return y;
            }
            return 200;
        };
        const int left = land_row(60), right = land_row(260);
        std::cout << "  (photo skyline: land starts at row " << left << " on the left, " << right << " on the right)\n";
        check("photo: the land's skyline follows the photo's (higher on the left)", left + 15 < right);
        check("photo: its colours paint the world", pt->colours.sky_top == lc.sky_top);

        // Saved work.
        core::View sv = v;
        sv.land.style = LandStyle::Alien; sv.land.seed = 1234; sv.land.water = 0.4; sv.land.heading = 33; sv.land.photo_colours = false;
        const auto back = core::decode_view(core::encode_view(sv));
        check("bundle: the landscape comes back", back && back->land == sv.land && back->family == core::Family::Landscape);
    }

    {
        std::cout << "\n-- s014: people --\n";
        using core::FigureKind;
        const auto trav = core::figure_sprite(FigureKind::Traveller, nullptr);
        const auto walk = core::figure_sprite(FigureKind::Walking, nullptr);
        check("figures: drawn ones need no photo", trav && walk && core::figure_sprite(FigureKind::Standing, nullptr));
        check("figures: the photo's person needs a photo", !core::figure_sprite(FigureKind::Photo, nullptr));
        check("figures: solid in the middle, clear at the corners",
              trav->alpha(0.5, 0.5) > 0.9 && trav->alpha(0.02, 0.98) < 0.05 && walk->alpha(0.5, 0.7) > 0.9);
        const auto width_at = [](const core::Sprite& sp, double v) {
            int n = 0;
            for (int i = 0; i < 100; ++i) n += sp.alpha(i / 99.0, v) > 0.5;
            return n;
        };
        check("figures: the traveller's cloak widens to the ground", width_at(*trav, 0.15) > width_at(*trav, 0.75));
        check("figures: the walker's feet are apart", width_at(*walk, 0.03) >= 2 && walk->alpha(0.5, 0.03) < 0.5);

        // A test photo: a red person (head and body) against a pale wall.
        core::Image ph; ph.w = 200; ph.h = 300; ph.px.resize(200 * 300);
        for (int y = 0; y < 300; ++y)
            for (int x = 0; x < 200; ++x) {
                const double bx = (x - 100) / 45.0, by = (y - 190) / 110.0, hx = (x - 100) / 25.0, hy = (y - 70) / 30.0;
                const bool on = bx * bx + by * by < 1 || hx * hx + hy * hy < 1;
                ph.px[static_cast<std::size_t>(y) * 200 + x] = on ? core::pack({170, 40, 35}) : core::pack({215, 210, 190});
            }
        const auto me = core::figure_sprite(FigureKind::Photo, &ph);
        check("photo's person: cut out of the photo", me && !me->empty());
        if (me) {
            std::cout << "  (person: " << me->w << " x " << me->h << ", aspect " << me->aspect() << ")\n";
            check("photo's person: the person's shape (90 x 260 px: ~0.35 wide)", me->aspect() > 0.3 && me->aspect() < 0.4);
            check("photo's person: the head is there, the wall beside it is not",
                  me->alpha(0.5, 0.88) > 0.5 && me->alpha(0.05, 0.88) < 0.5);
        }
        check("figures: placed life size near by (1.8 m)", core::figure_size_for(0.02) == 0.0018);
        check("figures: ... and a 25th of the frame far off", std::fabs(core::figure_size_for(1.0) - 2 * std::tan(25 * 3.14159265358979 / 180) / 25) < 1e-6);

        // Standing in the land.
        core::View v = core::home_of(core::View{}, core::Family::Landscape);
        v.span = 0.004; v.land.pitch = 0; v.land.follow = 0;
        double gx = 0, gy = 0;
        const bool picked = core::land_pick(v, 400, 300, 200, 230, gx, gy);
        check("pick: a pixel below the horizon finds the land ahead", picked && gy > 0);
        core::Figure f; f.kind = FigureKind::Standing; f.x = gx; f.y = gy;
        f.size = std::hypot(gx - v.cx, gy - v.cy) * 2 * std::tan(25 * 3.14159265358979 / 180) / 6;   // a sixth of the frame
        core::View with = v; with.land.figures.push_back(f);
        const auto t = core::land_terrain(v.land, nullptr);
        // The figure's middle: a little above the picked pixel.
        int hit_y = -1;
        for (int y = 229; y > 150 && hit_y < 0; --y)
            if (core::figure_at(with, 400, 300, 200, y) == 0) hit_y = y;
        check("pick: the figure is found where it stands", hit_y > 0);
        if (hit_y > 0) {
            const core::Rgb a = core::land_sample(v, *t, 400, 300, 200, hit_y - 30);
            const core::Rgb b = core::land_sample(with, *t, 400, 300, 200, hit_y - 30);
            std::cout << "  (feet at row " << hit_y << "; land " << int(a.r) << "," << int(a.g) << "," << int(a.b)
                      << " -> figure " << int(b.r) << "," << int(b.g) << "," << int(b.b) << ")\n";
            check("render: the figure is drawn over the land", std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b) > 30);
        }
        core::View away = with; away.land.heading = 180;
        check("render: turn round and it is not there", core::figure_at(away, 400, 300, 200, hit_y > 0 ? hit_y : 200) < 0);
        // Shadow: with the sun low behind the figure, the ground in front of it darkens.
        core::View lit = with; lit.land.sun_az = 0; lit.land.sun_el = 12;   // the sun ahead: the shadow falls towards us
        core::View bare = lit; bare.land.figures.clear();
        int darker = 0;
        for (int y = 231; y < 300; y += 2)
            for (int x = 180; x <= 220; x += 4) {
                const core::Rgb p = core::land_sample(lit, *t, 400, 300, x, y), q = core::land_sample(bare, *t, 400, 300, x, y);
                darker += p.r + p.g + p.b + 15 < q.r + q.g + q.b;
            }
        check("render: the figure casts a shadow on the ground", darker > 3);

        // Saved work.
        core::View sv = with; sv.land.figures.push_back({FigureKind::Photo, 0.2, 0.3, 0.05, true});
        const auto back = core::decode_view(core::encode_view(sv));
        check("bundle: the figures come back", back && back->land.figures == sv.land.figures);
    }

    {
        std::cout << "\n-- s015: rain, rivers, clouds --\n";
        using core::LandStyle;
        core::Land dry; dry.erosion = 0; dry.rivers = 0;
        core::Land worn = dry; worn.erosion = 1.0;
        const core::Terrain a = core::build_terrain(dry, nullptr, 256);
        const core::Terrain b = core::build_terrain(worn, nullptr, 256);
        double moved = 0;
        for (std::size_t i = 0; i < a.h.size(); ++i) moved += std::fabs(b.h[i] - a.h[i]);
        moved /= a.h.size();
        std::cout << "  (erosion moved the ground " << moved * 1000 << " m on average; peaks "
                  << a.hmax * 1000 << " -> " << b.hmax * 1000 << " m)\n";
        check("erosion: rain wears the land (metres, not millimetres)", moved > 0.002 && moved < 0.2);
        check("erosion: the peaks come down", b.hmax < a.hmax);
        check("erosion: no rain, no change", a.h == core::build_terrain(dry, nullptr, 256).h);
        {   // A big enough grid rains in parallel tiles: still the same land every time.
            const core::Terrain p1 = core::build_terrain(worn, nullptr, 512), p2 = core::build_terrain(worn, nullptr, 512);
            check("erosion: the same seed wears the same way, however many threads", p1.h == p2.h);
        }
        {   // A cone: drops run off it, so its slopes lose and its foot gains.
            const int m = 64;
            std::vector<double> h(static_cast<std::size_t>(m) * m);
            for (int y = 0; y < m; ++y)
                for (int x = 0; x < m; ++x) h[static_cast<std::size_t>(y) * m + x] = std::max(0.0, 1.0 - std::hypot(x - 32, y - 32) / 24.0);
            const auto before = h;
            core::erode(h, m, 20.0, 2.0, 7);
            double slope = 0, foot = 0;
            for (int y = 0; y < m; ++y)
                for (int x = 0; x < m; ++x) {
                    const double r = std::hypot(x - 32, y - 32);
                    const std::size_t i = static_cast<std::size_t>(y) * m + x;
                    if (r > 6 && r < 18) slope += h[i] - before[i];
                    if (r > 24 && r < 30) foot += h[i] - before[i];
                }
            check("erosion: a cone's slopes lose soil and its foot gains it", slope < 0 && foot > 0);
        }

        core::Land wet = dry; wet.rivers = 0.5; wet.erosion = 0.5;
        const core::Terrain r = core::build_terrain(wet, nullptr, 512);
        std::cout << "  (" << r.river_cells << " stream cells, " << r.lake_cells << " lake cells, " << r.falls << " falls)\n";
        check("rivers: none asked for, none made", a.w.empty() && a.water_surface(1, 1) < -1e8);
        check("rivers: streams and lakes are made", r.river_cells > 0 && r.lake_cells > 0);
        int under = 0, on = 0;
        for (int i = 0; i < 2000; ++i) {
            const double x = (i % 50) * 0.48, y = (i / 50) * 0.6;
            if (r.water_surface(x, y) > r.height(x, y)) ++on; else ++under;
        }
        std::cout << "  (water at " << on << " of " << on + under << " places)\n";
        check("rivers: water covers some of the land, not most", on > 0 && on < (on + under) / 3);
        core::Land more = wet; more.rivers = 0.9;
        check("rivers: more rivers, more streams", core::build_terrain(more, nullptr, 512).river_cells > r.river_cells);
        check("rivers: the wet valleys are known", r.wetness(0.3, 0.3) >= 0 && !r.wet.empty());
        core::Land al = wet; al.style = LandStyle::Alien;
        check("falls: streams fall over the Alien land's cliffs", core::build_terrain(al, nullptr, 512).falls > 0);
        {   // Water never runs uphill: along each stream the surface only falls.
            int bad = 0, seen = 0;
            const int M = r.m;
            for (int y = 0; y < M; ++y)
                for (int x = 0; x < M; ++x) {
                    const std::size_t i = static_cast<std::size_t>(y) * M + x;
                    if (r.rush[i] <= 0) continue;
                    ++seen;
                    // Some neighbour of a running stream cell is lower water or the sea.
                    bool lower = false;
                    for (int k = 0; k < 9 && !lower; ++k) {
                        const std::size_t q = static_cast<std::size_t>((y + k / 3 - 1 + M) % M) * M + (x + k % 3 - 1 + M) % M;
                        lower = r.w[q] < r.w[i];
                    }
                    bad += !lower;
                }
            std::cout << "  (" << bad << " of " << seen << " running cells with nowhere lower)\n";
            check("rivers: running water nearly always has lower water beside it", seen > 0 && bad * 10 < seen);
        }

        // The camera at home, rendered small.
        core::View v = core::home_of(core::View{}, core::Family::Landscape);
        v.land.erosion = 0.5; v.land.rivers = 0.5; v.land.clouds = 0;
        core::View overcast = v; overcast.land.clouds = 1.0;
        const auto t = core::land_terrain(v.land, nullptr);
        const core::Rgb clear = core::land_sample(v, *t, 400, 300, 200, 20);
        const core::Rgb grey = core::land_sample(overcast, *t, 400, 300, 200, 20);
        std::cout << "  (sky " << int(clear.r) << "," << int(clear.g) << "," << int(clear.b) << " -> overcast "
                  << int(grey.r) << "," << int(grey.g) << "," << int(grey.b) << ")\n";
        check("clouds: an overcast sky is grey, not blue", (grey.b - grey.r) < (clear.b - clear.r) - 20);
        check("clouds: the same terrain serves both (clouds are only drawn)", core::land_terrain(overcast.land, nullptr) == t);
        int darker = 0;
        core::View lit = v, cloudy = v; lit.land.sun_el = cloudy.land.sun_el = 50; cloudy.land.clouds = 1.0;
        for (int x = 20; x < 400; x += 40) {
            const core::Rgb p = core::land_sample(lit, *t, 400, 300, x, 280), q = core::land_sample(cloudy, *t, 400, 300, x, 280);
            darker += q.r + q.g + q.b + 20 < p.r + p.g + p.b;
        }
        check("clouds: under an overcast sky the land is in shade", darker >= 7);
        check("camera: over a stream or lake, it stands on the water",
              core::eye_height(v, *t) >= std::max(t->height(v.cx, v.cy), t->water_surface(v.cx, v.cy)) + v.span - 1e-9);

        // Verbs, undo, saved work.
        {
            core::Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { core::Document::Loading ld(d); d.put(core::Document::kView, v); }
            core::doc::land_set(j, d, "erosion", 0.2);
            core::doc::land_set(j, d, "erosion", 0.3);   // a drag: one step
            core::doc::land_set(j, d, "rivers", 2.0);    // clamped
            core::doc::land_set(j, d, "clouds", 0.7);
            check("verbs: erosion, rivers, clouds set and clamp",
                  d.view().land.erosion == 0.3 && d.view().land.rivers == 1.0 && d.view().land.clouds == 0.7 && j.size() == 3);
            j.undo(); j.undo(); j.undo();
            check("verbs: undo walks them back", d.view() == v);
        }
        core::View sv = v; sv.land.erosion = 0.25; sv.land.rivers = 0.75; sv.land.clouds = 0.125;
        const auto back = core::decode_view(core::encode_view(sv));
        check("bundle: rain, rivers and clouds come back", back && back->land == sv.land);
        const auto old = core::decode_view(
            R"({"format": 1, "family": "Landscape", "span": 0.25, "land": {"style": "Ridged", "seed": 3}})");
        check("bundle: a land saved before s015 keeps its old look (no rain, rivers or clouds)",
              old && old->land.erosion == 0 && old->land.rivers == 0 && old->land.clouds == 0 && old->land.seed == 3);
    }

    {
        std::cout << "\n-- s016: flight over the land --\n";
        core::View v = core::home_of(core::View{}, core::Family::Landscape);
        v.land.heading = 30; v.land.pitch = -7;
        const core::Key k = core::key_of(v);
        check("keys: over the land a key keeps where the camera looks", k.heading == 30 && k.pitch == -7);
        core::View flat = v; flat.family = core::Family::Mandelbrot;
        check("keys: a 2D key keeps no camera turn", core::key_of(flat).heading == 0 && core::key_of(flat).pitch == 0);
        const core::Key a{0, 0, 0.1, 0, 0, 0, -4}, b{1.5, 0, 0.1, 0, 0, 0, -4}, c{3, 0, 0.1, 0, 0, 0, -4};
        core::Key turn = b; turn.heading = 170;
        check("legs: farther takes longer", core::land_leg_seconds(a, c, 1) > core::land_leg_seconds(a, b, 1) &&
                                           std::fabs(core::land_leg_seconds(a, b, 1) - 5.0) < 1e-9);
        check("legs: turning round takes time too", core::land_leg_seconds(b, turn, 1) > 3.5);
        check("legs: the short way round (350 to 10 is 20 degrees)",
              core::land_leg_seconds(core::Key{0, 0, 0.1, 0, 0, 350, 0}, core::Key{0, 0, 0.1, 0, 0, 10, 0}, 1) == core::kMinLegSeconds);

        // A track with a right turn in it.
        core::View f = v;
        f.land.rivers = 0; f.land.erosion = 0; f.land.clouds = 0.5;
        f.track.loop = false;
        f.track.keys = {{0, 0, 0.3, 0, 0, 0, -5}, {0, 2, 0.3, 0, 0, 45, -5}, {2, 3, 0.3, 0, 0, 90, -5}, {4, 3, 0.3, 0, 0, 90, -5}};
        const double T = core::track_seconds(f);
        double t1 = core::land_leg_seconds(f.track.keys[0], f.track.keys[1], 1);
        check("flight: its length is its legs'", std::fabs(T - t1 - core::land_leg_seconds(f.track.keys[1], f.track.keys[2], 1) -
                                                           core::land_leg_seconds(f.track.keys[2], f.track.keys[3], 1)) < 1e-9);
        const core::View s0 = core::track_view(f, 0), s1 = core::track_view(f, t1), sT = core::track_view(f, T);
        check("flight: starts on key 1, passes through key 2, ends on the last",
              std::hypot(s0.cx, s0.cy) < 1e-9 && std::hypot(s1.cx, s1.cy - 2) < 1e-9 && std::hypot(sT.cx - 4, sT.cy - 3) < 1e-9 &&
              std::fabs(s1.land.heading - 45) < 1e-9);
        double fastest = 0, worst_turn = 0, most_bank = 0;
        for (double t = 0; t + 1.0 / 30 <= T; t += 1.0 / 30) {
            const core::View p = core::track_view(f, t), q = core::track_view(f, t + 1.0 / 30);
            fastest = std::max(fastest, std::hypot(q.cx - p.cx, q.cy - p.cy) * 30);
            worst_turn = std::max(worst_turn, std::fabs(std::remainder(q.land.heading - p.land.heading, 360.0)));
            most_bank = std::max(most_bank, p.land.roll);
        }
        std::cout << "  (fastest " << fastest * 1000 << " m/s, sharpest turn " << worst_turn * 30
                  << " deg/s, most bank " << most_bank << " deg)\n";
        check("flight: smooth -- no frame jumps (under 0.6 km/s, 3 degrees a frame)", fastest < 0.6 && worst_turn < 3);
        check("flight: it banks right into a right turn", most_bank > 5);
        check("flight: still at the ends of an open track, level on landing", sT.land.roll == 0 && s0.land.roll == 0);
        check("flight: the clouds drift with the wind", s0.land.drift == 0 && s1.land.drift > 0);
        {
            const auto ter = core::land_terrain(f.land, nullptr);
            const core::Rgb c0 = core::land_sample(s0, *ter, 200, 120, 100, 10);
            core::View later = s0; later.land.drift = 3;
            const core::Rgb c1 = core::land_sample(later, *ter, 200, 120, 100, 10);
            int changed = 0;
            for (int x = 0; x < 200; x += 10) {
                const core::Rgb p = core::land_sample(s0, *ter, 200, 120, x, 12), q = core::land_sample(later, *ter, 200, 120, x, 12);
                changed += std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b) > 6;
            }
            (void)c0; (void)c1;
            check("render: drifted clouds are somewhere else in the sky", changed > 0);
            core::View banked = s0; banked.land.roll = 20; banked.land.pitch = 0;
            core::View level = banked; level.land.roll = 0;
            // Banked right, the horizon tilts: the left of the frame sees more sky, the right more land.
            const auto sky_rows = [&](const core::View& w, int x) {
                int n = 0;
                for (int y = 0; y < 120; y += 2) {
                    const core::Rgb q = core::land_sample(w, *ter, 200, 120, x, y);
                    n += q.b > q.g + 15 && q.b > 150;
                }
                return n;
            };
            check("render: banked right, the horizon tilts", sky_rows(banked, 10) > sky_rows(level, 10) &&
                                                              sky_rows(banked, 190) < sky_rows(level, 190));
        }

        // The random tour: a circuit from Home over the land, never into it.
        core::View tv = core::home_of(core::View{}, core::Family::Landscape);
        tv.track = core::random_track(tv, 11);
        check("tour: a loop of keys from Home", tv.track.loop && tv.track.keys.size() >= 6 &&
                                                tv.track.keys[0] == core::key_of(core::home_of(tv)));
        check("tour: the same seed, the same tour", core::random_track(tv, 11) == tv.track);
        {
            const auto ter = core::land_terrain(tv.land, nullptr);
            const double TT = core::track_seconds(tv);
            double low = 1e9;
            for (double t = 0; t < TT; t += 0.1) {
                const core::View w = core::track_view(tv, t);
                low = std::min(low, core::eye_height(w, *ter) - ter->height(w.cx, w.cy));
            }
            std::cout << "  (tour " << TT << " s, lowest " << low * 1000 << " m over the ground)\n";
            check("tour: the camera never meets the ground", low > 0.004);
            check("tour: a loop wraps smoothly", std::hypot(core::track_view(tv, TT - 1e-6).cx - core::track_view(tv, 0).cx,
                                                            core::track_view(tv, TT - 1e-6).cy - core::track_view(tv, 0).cy) < 1e-3);
        }

        // Undo and saved work.
        {
            core::Document d; core::DocJournal j{d};
            d.set_door([&] { return j.open(); });
            { core::Document::Loading ld(d); d.put(core::Document::kView, v); }
            core::doc::track_add_key(j, d);
            core::View w = d.view(); w.land.heading = 200;
            core::doc::land_set(j, d, "heading", 200);
            core::doc::track_go_to(j, d, 0);
            check("keys: going to a key turns the camera back", d.view().land.heading == 30 && d.view().land.pitch == -7);
            j.undo(); j.undo(); j.undo();
            check("keys: undo walks back", d.view() == v);
        }
        core::View sv = f;
        const auto back = core::decode_view(core::encode_view(sv));
        check("bundle: the keys' turn and tilt come back", back && back->track == sv.track);
        const auto old = core::decode_view(
            R"({"format": 1, "family": "Mandelbrot", "span": 3, "track": {"keys": [[0, 0, 1, 0, 0], [1, 0, 1, 0, 0]]}})");
        check("bundle: keys saved before s016 still load", old && old->track.keys.size() == 2 && old->track.keys[1].heading == 0);
        check("bundle: a flight's bank and drift are not saved", back && back->land.roll == 0 && back->land.drift == 0);
    }

    {
        std::cout << "\n-- s017: space --\n";
        using core::SpaceColours;
        core::View v = core::home_of(core::View{}, core::Family::Space);
        check("space: listed among the families, by name",
              std::find(core::families().begin(), core::families().end(), core::Family::Space) != core::families().end() &&
              core::family_name(core::Family::Space) == "Space");
        check("space: home is the whole scene, centred", v.cx == 0 && v.cy == 0 && v.span == 3.0);
        check("space: drawn by the CPU", !core::fp32_can_draw(v, 600));
        check("space: not an escape-time family", core::escape(core::Family::Space, 0.1, 0.1, 0, 0, 100) == core::kInside);
        const double px = v.span / 300;
        const auto lum = [](const core::Light& l) { return 0.2126 * l.r + 0.7152 * l.g + 0.0722 * l.b; };
        const auto mean = [&](const core::View& w, double x0, double y0, double size, double p) {   // 15 x 15 samples
            double sum = 0;
            for (int j = 0; j < 15; ++j)
                for (int i = 0; i < 15; ++i)
                    sum += lum(core::space_light(w, x0 + size * (i / 14.0 - 0.5), y0 + size * (j / 14.0 - 0.5), p));
            return sum / 225;
        };
        core::CoreStar cs[core::kCoreStars];
        core::core_stars(v.space, cs);
        check("space: the young stars sit in the cloud's heart", std::hypot(cs[0].x, cs[0].y) < 0.4);
        check("space: the young stars are the brightest thing in the sky",
              lum(core::space_light(v, cs[0].x, cs[0].y, px)) > 20 * mean(v, 0, 0, 2.5, px));
        check("space: the heart glows brighter than the far edge",
              mean(v, cs[0].x, cs[0].y, 0.4, px) > 3 * mean(v, 2.3, 1.4, 0.4, px));
        check("space: the same seed paints the same sky",
              core::space_sample(v, 0.3, -0.2, px) == core::space_sample(v, 0.3, -0.2, px));
        core::View other = v; other.space.seed = 2;
        int differ = 0;
        for (int k = 0; k < 20; ++k)
            differ += !(core::space_sample(v, -1 + 0.1 * k, 0.2, px) == core::space_sample(other, -1 + 0.1 * k, 0.2, px));
        check("space: another seed paints another", differ > 15);
        // Hydrogen-alpha: away from the young stars, the natural gas is red.
        // (The gas alone: no field stars, no spikes across the ring.)
        core::View gas = v; gas.space.stars = 0; gas.space.spikes = false;
        double rr = 0, gg = 0, bb = 0;
        for (int k = 0; k < 40; ++k) {
            const double a = k * 0.157;
            const core::Light l = core::space_light(gas, cs[0].x + 1.2 * std::cos(a), cs[0].y + 1.2 * std::sin(a), px);
            rr += l.r; gg += l.g; bb += l.b;
        }
        check("space: natural colours: the gas glows hydrogen red", rr > 1.5 * gg && rr > 1.2 * bb);
        core::View hub = gas; hub.space.colours = SpaceColours::Hubble;
        double hr = 0, hg = 0;
        for (int k = 0; k < 40; ++k) {
            const double a = k * 0.157;
            const core::Light l = core::space_light(hub, cs[0].x + 1.2 * std::cos(a), cs[0].y + 1.2 * std::sin(a), px);
            hr += l.r; hg += l.g;
        }
        std::cout << "  (green / red: natural " << gg / rr << ", Hubble " << hg / hr << ")\n";
        check("space: Hubble colours: hydrogen turns gold (green rises)", hg / hr > 1.5 * gg / rr);
        core::View clear = v, dusty = v;
        clear.space.dust = 0; dusty.space.dust = 1;
        check("space: dust darkens the glow", mean(dusty, 0, 0, 2.0, px) < 0.85 * mean(clear, 0, 0, 2.0, px));
        core::View few = v, many = v;
        few.space.stars = 0; many.space.stars = 1;
        core::Image if_, im;
        core::render_space(few, 200, 120, 0, 0, 200, 120, if_);
        core::render_space(many, 200, 120, 0, 0, 200, 120, im);
        const auto bright = [](const core::Image& img) {
            int n = 0;
            for (auto p : img.px) n += ((p >> 16) & 255) > 200 && ((p >> 8) & 255) > 200 && (p & 255) > 200;
            return n;
        };
        check("space: more stars, more bright points", bright(im) > bright(if_) + 20);
        core::View dim = v, bold = v;
        dim.space.glow = 0; bold.space.glow = 1;
        const core::Rgb dc = core::space_sample(dim, 0.5, 0.3, px), bc = core::space_sample(bold, 0.5, 0.3, px);
        check("space: glow is the exposure", bc.r + bc.g + bc.b > dc.r + dc.g + dc.b + 30);
        // Zoomed in x100 the gas still has structure (not a flat wash).
        const double zpx = 0.03 / 300;
        core::View deep = v; deep.cx = 0.6; deep.cy = 0.4; deep.span = 0.03;
        double s1 = 0, s2 = 0;
        for (int j = 0; j < 20; ++j)
            for (int i = 0; i < 20; ++i) {
                const double l = std::log(1e-4 + lum(core::space_light(deep, 0.6 + 0.0015 * (i - 10), 0.4 + 0.0015 * (j - 10), zpx)));
                s1 += l; s2 += l * l;
            }
        const double sd = std::sqrt(std::max(0.0, s2 / 400 - (s1 / 400) * (s1 / 400)));
        std::cout << "  (x100: the gas's log-brightness varies by " << sd << ")\n";
        check("space: zoomed in x100, the gas still has structure", sd > 0.12);
        // A tile of the frame is the frame's own pixels (no seams in an export).
        core::Image whole, tile;
        core::render_space(v, 160, 100, 0, 0, 160, 100, whole);
        core::render_space(v, 160, 100, 50, 30, 40, 30, tile);
        bool same = true;
        for (int y = 0; y < 30; ++y)
            for (int x = 0; x < 40; ++x)
                same = same && tile.px[static_cast<std::size_t>(y) * 40 + x] == whole.px[static_cast<std::size_t>(y + 30) * 160 + x + 50];
        check("space: a tile is the frame's own pixels", same);
        core::Image plain;
        core::render(v, 160, 100, plain);
        check("space: render() draws it", plain.px == whole.px);
        {   // s019: progress -- one count per sample row, coarse or full.
            std::atomic<int> rows{0};
            core::RenderOptions ro; ro.rows_done = &rows;
            core::Image tmp;
            core::render(v, 160, 100, tmp, ro);
            const int full = rows.load();
            rows = 0; ro.step = 4;
            core::render(v, 160, 100, tmp, ro);
            core::View m = core::View{};
            std::atomic<int> mrows{0};
            core::RenderOptions mo; mo.rows_done = &mrows;
            core::render(m, 160, 100, tmp, mo);
            check("progress: a render counts its rows (the sky and the plane)", full == 100 && rows.load() == 25 && mrows.load() == 100);
        }
        core::View pal = v; pal.space.colours = SpaceColours::Palette;
        check("space: Palette colours paint with the palette", core::space_sample(pal, 0.2, 0.1, px) != core::space_sample(v, 0.2, 0.1, px));
        // The verbs.
        core::Document d;
        core::DocJournal j(d);
        d.set_door([&] { return j.open(); });
        { core::Document::Loading ld(d); d.put(core::Document::kView, v); }
        check("space verb: a new scene", core::doc::space_seed(j, d, 42) && d.view().space.seed == 42);
        check("space verb: dust, clamped", core::doc::space_set(j, d, "dust", 1.7) && d.view().space.dust == 1.0);
        check("space verb: an unknown control is refused", !core::doc::space_set(j, d, "warp", 0.3));
        check("space verb: Hubble colours", core::doc::space_colours(j, d, SpaceColours::Hubble) &&
                                            d.view().space.colours == SpaceColours::Hubble);
        check("space verb: spikes off", core::doc::space_spikes(j, d, false) && !d.view().space.spikes);
        check("space verb: a custom gas colour turns Custom on",
              core::doc::space_custom(j, d, 0, core::Rgb{40, 90, 250}) && d.view().space.colours == SpaceColours::Custom &&
              d.view().space.custom_ha == core::Rgb{40, 90, 250});
        check("space verb: no fourth gas", !core::doc::space_custom(j, d, 3, core::Rgb{}));
        {   // Every scheme is listed, named, found by name, and paints its own sky.
            bool named = true;
            std::vector<core::Rgb> seen;
            for (auto c : core::space_colour_schemes()) {
                SpaceColours back = SpaceColours::Natural;
                named = named && core::space_colours_from_name(core::space_colours_name(c), back) && back == c &&
                        !core::space_colours_label(c).empty();
                core::View w = gas; w.space.colours = c;
                w.space.custom_ha = core::Rgb{40, 90, 250};   // (Custom starts as Natural)
                seen.push_back(core::space_sample(w, cs[0].x + 0.9, cs[0].y + 0.3, px));
            }
            check("space: every colour scheme is named and found by name", named && core::space_colour_schemes().size() == 9);
            int distinct = 0;
            for (std::size_t a = 0; a < seen.size(); ++a) {
                bool dup = false;
                for (std::size_t b = 0; b < a; ++b) dup = dup || seen[a] == seen[b];
                distinct += !dup;
            }
            check("space: each scheme paints the gas its own colour", distinct == static_cast<int>(seen.size()));
            core::View mono = gas; mono.space.colours = SpaceColours::Mono;
            const core::Rgb m = core::space_sample(mono, cs[0].x + 0.5, cs[0].y, px);
            check("space: Mono is black and white", m.r == m.g && m.g == m.b);
            core::View ice = gas; ice.space.colours = SpaceColours::Ice;
            const core::Light il = core::space_light(ice, cs[0].x + 1.2, cs[0].y, px);
            check("space: Ice is blue gas", il.b > il.r);
        }
        // Saved and loaded.
        core::View sv = d.view();
        sv.space.custom_o3 = core::Rgb{1, 2, 3};
        sv.space.gas = 0.31; sv.space.swirl = 0.77; sv.space.glow = 0.2; sv.space.core = 0.9; sv.space.stars = 0.05;
        const auto back = core::decode_view(core::encode_view(sv));
        check("bundle: the space scene round-trips", back && back->space == sv.space && back->family == core::Family::Space);
        const auto old = core::decode_view(core::encode_view(core::View{}));
        check("bundle: a view saved without a scene opens on the default one", old && old->space == core::Space{});
    }

    {
        std::cout << "\n-- s018: galaxies and starfields --\n";
        using core::SpaceKind;
        core::View g = core::home_of(core::View{}, core::Family::Space);
        g.space.kind = SpaceKind::Galaxy;
        g.space.stars = 0;          // the galaxy's own light only
        g.space.spikes = false;
        const double px = g.span / 300;
        const auto lum = [](const core::Light& l) { return 0.2126 * l.r + 0.7152 * l.g + 0.0722 * l.b; };
        check("galaxy: named and found by name", [] {
            SpaceKind k = SpaceKind::Nebula;
            return core::space_kind_from_name("Galaxy", k) && k == SpaceKind::Galaxy &&
                   core::space_kind_from_name("Starfield", k) && k == SpaceKind::Starfield;
        }());
        const double centre = lum(core::space_light(g, 0, 0, px));
        const double mid = lum(core::space_light(g, 0.4, 0.1, px)), far = lum(core::space_light(g, 1.45, 0.0, px));
        check("galaxy: brightest at the core, fading outward", centre > 4 * mid && mid > 3 * far);
        const core::Light cl = core::space_light(g, 0, 0, px);
        check("galaxy: the core is old yellow stars (red over blue)", cl.r > 1.2 * cl.b);
        // Around a ring the arms come and go: m arms, m bright crossings.
        const auto ring_peaks = [&](core::View w, double r) {
            w.space.dust = 0; w.space.swirl = 0;
            std::vector<double> l;
            for (int i = 0; i < 360; ++i) {
                const double a = i * 3.14159265358979 / 180;
                const double u = r * std::cos(a), v = r * std::sin(a) * std::cos(w.space.tilt * 78 * 3.14159265358979 / 180);
                const double t = w.space.turn * 3.14159265358979 / 180;
                l.push_back(lum(core::space_light(w, std::cos(t) * u - std::sin(t) * v, std::sin(t) * u + std::cos(t) * v, px)));
            }
            std::vector<double> sm(360, 0.0);   // smoothed over 25 degrees: the arms, not their clumps
            for (int i = 0; i < 360; ++i)
                for (int k = -12; k <= 12; ++k) sm[i] += l[(i + k + 360) % 360] / 25;
            l = sm;
            double lo = *std::min_element(l.begin(), l.end()), hi = *std::max_element(l.begin(), l.end());
            const double mid_l = 0.5 * (lo + hi);
            int peaks = 0;
            for (int i = 0; i < 360; ++i) peaks += l[i] < mid_l && l[(i + 1) % 360] >= mid_l;
            return peaks;
        };
        core::View g2 = g; g2.space.arms = 2;
        core::View g4 = g; g4.space.arms = 4;
        const int p2 = ring_peaks(g2, 0.5), p4 = ring_peaks(g4, 0.5);
        std::cout << "  (arms crossed on a ring: " << p2 << " for 2, " << p4 << " for 4)\n";
        check("galaxy: two arms cross a ring twice, four arms four times", p2 == 2 && p4 == 4);
        core::View clear = g, dusty = g;
        clear.space.dust = 0; dusty.space.dust = 1;
        double dl = 0, cl2 = 0;
        for (int i = 0; i < 100; ++i) {
            const double a = i * 0.0628, r = 0.25 + 0.003 * i;
            dl += lum(core::space_light(dusty, r * std::cos(a), r * std::sin(a), px));
            cl2 += lum(core::space_light(clear, r * std::cos(a), r * std::sin(a), px));
        }
        check("galaxy: dust darkens the arms", dl < 0.9 * cl2);
        core::View edge = g; edge.space.tilt = 1.0; edge.space.turn = 0; edge.space.dust = 1;
        const double lane = lum(core::space_light(edge, 0.15, 0.0, px));
        const double above = lum(core::space_light(edge, 0.15, 0.06, px));
        check("galaxy: edge on, a dark lane of dust down the middle", lane < above);
        core::View face = g; face.space.tilt = 0;
        check("galaxy: tilted, it is thinner than face on",
              lum(core::space_light(edge, 0.0, 0.35, px)) < 0.3 * lum(core::space_light(face, 0.0, 0.35, px)));
        // Starfield: the band is bright, and the stars crowd towards it.
        core::View f = g; f.space.kind = SpaceKind::Starfield; f.space.turn = 0; f.space.dust = 0;
        f.space.stars = 0.5;
        const double in_band = lum(core::space_light(f, 0.3, 0.0, px)) + lum(core::space_light(f, -0.4, 0.05, px));
        core::View fg = f; fg.space.stars = 0;
        const double band = lum(core::space_light(fg, 0.3, 0.0, px)), off = lum(core::space_light(fg, 0.3, 1.3, px));
        check("starfield: the band glows, the sky beside it is dark", band > 5 * off);
        (void)in_band;
        core::Image img;
        core::render_space(f, 300, 300, 0, 0, 300, 300, img);
        const auto bright_rows = [&](int y0, int y1) {
            int n = 0;
            for (int y = y0; y < y1; ++y)
                for (int x = 0; x < 300; ++x) {
                    const auto p = img.px[static_cast<std::size_t>(y) * 300 + x];
                    n += ((p >> 16) & 255) > 220 && ((p >> 8) & 255) > 220;
                }
            return n;
        };
        check("starfield: more stars in the band than far from it", bright_rows(130, 170) > 2 * bright_rows(0, 40));
        // The verbs.
        core::Document d;
        core::DocJournal j(d);
        d.set_door([&] { return j.open(); });
        { core::Document::Loading ld(d); d.put(core::Document::kView, g); }
        check("space verb: Galaxy", core::doc::space_kind(j, d, SpaceKind::Starfield) && d.view().space.kind == SpaceKind::Starfield);
        check("space verb: arms are whole, 2 .. 6", core::doc::space_set(j, d, "arms", 9.4) && d.view().space.arms == 6 &&
                                                    core::doc::space_set(j, d, "arms", 3.4) && d.view().space.arms == 3);
        check("space verb: turn wraps", core::doc::space_set(j, d, "turn", -30) && d.view().space.turn == 330);
        check("space verb: tilt clamps", core::doc::space_set(j, d, "tilt", 2) && d.view().space.tilt == 1);
        core::View sv = d.view();
        sv.space.twist = 0.8; sv.space.arms = 5; sv.space.turn = 12.5; sv.space.tilt = 0.4;
        const auto back = core::decode_view(core::encode_view(sv));
        check("bundle: the galaxy's shape round-trips", back && back->space == sv.space);
    }

    {
        std::cout << "\n-- s019/s020: planets --\n";
        using core::PlanetKind;
        using core::Planet;
        core::View v = core::home_of(core::View{}, core::Family::Space);
        v.space.stars = 0; v.space.spikes = false;
        {
            Planet P; P.kind = PlanetKind::Rocky; P.x = 0.5; P.y = 0.2; P.r = 0.4; P.atmos = 0;
            v.space.planets = {P};
        }
        v.space.sun = 0;   // the sun to the right
        const auto P0 = [](core::View& w) -> Planet& { return w.space.planets[0]; };
        const double px = v.span / 300;
        const auto lum = [](const core::Light& l) { return 0.2126 * l.r + 0.7152 * l.g + 0.0722 * l.b; };
        check("planet: named and found by name", [] {
            PlanetKind k = PlanetKind::None;
            return core::planet_kind_from_name("Gas giant", k) && k == PlanetKind::Gas && core::planet_kind_name(PlanetKind::Ocean) == "Ocean";
        }());
        const double day = lum(core::space_light(v, 0.5 + 0.3, 0.2, px)), night = lum(core::space_light(v, 0.5 - 0.3, 0.2, px));
        check("planet: lit on the sun's side, dark on the other", day > 20 * night + 1e-4);
        core::View none = v; none.space.planets.clear();
        // The nebula's bright heart, hidden by the planet's night side.
        core::View cover = v; P0(cover).x = 0; P0(cover).y = 0; cover.space.sun = 180;
        core::CoreStar cs[core::kCoreStars];
        core::core_stars(v.space, cs);
        check("planet: it hides the sky behind it",
              lum(core::space_light(cover, cs[0].x + 0.1, cs[0].y, px)) < 0.2 * lum(core::space_light(none, cs[0].x + 0.1, cs[0].y, px)));
        check("planet: off the planet the sky is as before",
              core::space_sample(v, -1.2, -1.0, px) == core::space_sample(none, -1.2, -1.0, px));
        core::View air = v; P0(air).atmos = 1; P0(air).kind = PlanetKind::Ocean;
        core::View bare = air; P0(bare).atmos = 0;
        const double rim_x = 0.5 + 0.4 * 1.03;   // just off the sunward limb
        check("planet: an atmosphere glows past the sunward limb",
              lum(core::space_light(air, rim_x, 0.2, px)) > lum(core::space_light(bare, rim_x, 0.2, px)) + 0.01);
        const core::Light ol = core::space_light(air, 0.5 + 0.38, 0.2, px);
        check("planet: an ocean world's rim is blue", ol.b > ol.r);
        core::View ringed = v; P0(ringed).kind = PlanetKind::Gas; P0(ringed).rings = 0.8;
        core::View plain = ringed; P0(plain).rings = 0;
        // Out along the rings' long axis, beside the planet, the rings show.
        const double ct = 0.94, st = 0.342, rx = 0.5 + 0.4 * 1.8 * ct, ry = 0.2 + 0.4 * 1.8 * st;
        check("planet: rings show beside the planet",
              lum(core::space_light(ringed, rx, ry, px)) > lum(core::space_light(plain, rx, ry, px)) + 0.05);
        {   // s020: see-through rings let the sky show
            core::View faint = ringed; P0(faint).ring_see = 1;
            core::View solid = ringed; P0(solid).ring_see = 0;
            const double ls = lum(core::space_light(solid, rx, ry, px)), lf = lum(core::space_light(faint, rx, ry, px)),
                         lp = lum(core::space_light(plain, rx, ry, px));
            check("planet: see-through rings sit between solid and none", ls > lf + 0.03 && lf > lp);
        }
        // A moon.
        core::View m = v; P0(m).moon = true;
        int moon_px = 0;
        for (int j = 0; j < 60; ++j)
            for (int i = 0; i < 60; ++i) {
                const double x = 0.5 + (i - 30) * 0.04, y = 0.2 + (j - 30) * 0.04;
                moon_px += !(core::space_sample(m, x, y, px) == core::space_sample(v, x, y, px));
            }
        check("planet: a moon appears beside it", moon_px > 3);
        // Detail on zoom: the surface keeps its structure 100x in.
        core::View z = v; z.span = 0.004; z.cx = 0.5 + 0.2; z.cy = 0.2;
        double s1 = 0, s2 = 0;
        for (int j = 0; j < 20; ++j)
            for (int i = 0; i < 20; ++i) {
                const double l = lum(core::space_light(z, z.cx + 0.0002 * (i - 10), z.cy + 0.0002 * (j - 10), z.span / 300));
                s1 += l; s2 += l * l;
            }
        const double mean = s1 / 400, sd = std::sqrt(std::max(0.0, s2 / 400 - mean * mean));
        check("planet: zoomed in x750, the ground still has detail", sd > 0.03 * mean);
        // s020: many planets; the big (near) one covers the small (far) one.
        core::View two = v;
        {
            Planet far; far.kind = PlanetKind::Ice; far.x = 0.5; far.y = 0.2; far.r = 0.15; far.atmos = 0; far.seed = 9;
            two.space.planets.push_back(far);   // listed after, but smaller
        }
        check("planets: a second planet off the first shows on its own",
              [&] { core::View o = two; o.space.planets[1].x = -1.0; o.space.planets[1].y = -0.8;
                    return !(core::space_sample(o, -1.0, -0.8, px) == core::space_sample(v, -1.0, -0.8, px)); }());
        check("planets: the nearer (larger) planet is in front",
              core::space_sample(two, 0.5 + 0.05, 0.2, px) == core::space_sample(v, 0.5 + 0.05, 0.2, px));
        check("planet_at: the topmost under the point", core::planet_at(two.space, 0.5, 0.2) == 0);
        check("planet_at: the small one when it alone is there",
              [&] { core::View o = two; o.space.planets[1].x = -1.0; o.space.planets[1].y = -0.8;
                    return core::planet_at(o.space, -1.0, -0.8) == 1; }());
        check("planet_at: empty sky is -1", core::planet_at(two.space, -1.5, 1.5) == -1);
        check("planet_at: the rings count", core::planet_at(ringed.space, rx, ry) == 0);
        // The verbs.
        core::Document d;
        core::DocJournal j(d);
        d.set_door([&] { return j.open(); });
        { core::Document::Loading ld(d); d.put(core::Document::kView, none); }
        const int a0 = core::doc::planet_add(j, d);
        check("planet verb: Add puts a planet where the view is",
              a0 == 0 && d.view().space.planets.size() == 1 && d.view().space.planets[0].x == d.view().cx &&
              std::fabs(d.view().space.planets[0].r - 0.3 * d.view().span) < 1e-12);
        const int a1 = core::doc::planet_add(j, d);
        check("planet verb: a second, a new kind and surface",
              a1 == 1 && d.view().space.planets[1].kind != d.view().space.planets[0].kind &&
              d.view().space.planets[1].seed != d.view().space.planets[0].seed);
        check("planet verb: a gas giant", core::doc::planet_kind(j, d, 1, PlanetKind::Gas) && d.view().space.planets[1].kind == PlanetKind::Gas);
        check("planet verb: None is not a kind", !core::doc::planet_kind(j, d, 1, PlanetKind::None));
        check("planet verb: size, clamped", core::doc::planet_set(j, d, 0, "size", 50) && d.view().space.planets[0].r == core::kMaxPlanet);
        check("planet verb: no such planet", !core::doc::planet_set(j, d, 7, "size", 0.2) && !core::doc::planet_moon(j, d, 7, true));
        check("planet verb: the sun wraps", core::doc::space_set(j, d, "sun", 370) && std::fabs(d.view().space.sun - 10) < 1e-9);
        check("planet verb: a moon", core::doc::planet_moon(j, d, 1, true) && d.view().space.planets[1].moon);
        {
            const std::size_t before = j.size();
            core::doc::planet_drag_begin(j);
            for (int k = 1; k <= 10; ++k) core::doc::planet_move(j, d, 1, 0.1 * k, -0.05 * k);
            const bool ended = core::doc::planet_drag_end(j);
            check("planet drag: ten moves are one step", ended && j.size() == before + 1 &&
                  d.view().space.planets[1].x == 1.0 && d.view().space.planets[1].y == -0.5);
            j.undo();
            check("planet drag: one undo puts it back", d.view().space.planets[1].x != 1.0);
            j.redo();
            core::doc::planet_drag_begin(j);
            core::doc::planet_move(j, d, 1, 3, 3);
            core::doc::planet_drag_cancel(j);
            check("planet drag: Esc leaves it where it was", d.view().space.planets[1].x == 1.0);
        }
        {   // s020: drag the moon round its planet
            const auto& P1 = d.view().space.planets[1];
            double mx = 0, my = 0, mr = 0;
            core::moon_spot(P1, mx, my, mr);
            check("moon_at: finds the moon", core::moon_at(d.view().space, mx, my) == 1);
            const std::size_t before = j.size();
            core::doc::moon_drag_begin(j);
            core::doc::moon_move(j, d, 1, P1.x, P1.y + 0.1 * P1.r);   // too close: kept outside
            const double tx = d.view().space.planets[1].x - 3 * d.view().space.planets[1].r, ty = d.view().space.planets[1].y;
            core::doc::moon_move(j, d, 1, tx, ty);
            const bool ended = core::doc::planet_drag_end(j);
            core::moon_spot(d.view().space.planets[1], mx, my, mr);
            check("moon drag: lands where it was dropped, one step",
                  ended && j.size() == before + 1 && std::fabs(mx - tx) < 1e-9 && std::fabs(my - ty) < 1e-9);
            core::doc::moon_drag_begin(j);
            core::doc::moon_move(j, d, 1, d.view().space.planets[1].x, d.view().space.planets[1].y);
            core::doc::planet_drag_end(j);
            check("moon drag: never inside the planet",
                  std::hypot(d.view().space.planets[1].moon_dx, d.view().space.planets[1].moon_dy) >= 1.3 - 1e-9);
            j.undo();
        }
        {   // s020: detail, and the moon placed from the panel
            core::View lo = v, hi = v; P0(lo).detail = 0; P0(hi).detail = 1;
            int differ = 0;
            for (int k = 0; k < 40; ++k) {
                const double x = 0.5 + 0.3 * std::cos(k * 0.7) * 0.8, y = 0.2 + 0.3 * std::sin(k * 0.7) * 0.8;
                differ += !(core::space_sample(lo, x, y, px) == core::space_sample(hi, x, y, px));
            }
            check("planet: Detail changes the ground", differ > 30);
            check("planet verb: detail, clamped", core::doc::planet_set(j, d, 1, "detail", 3) && d.view().space.planets[1].detail == 1);
            check("planet verb: moon angle and distance",
                  core::doc::planet_set(j, d, 1, "moon_angle", 90) && core::doc::planet_set(j, d, 1, "moon_dist", 4) && [&] {
                      const auto& Q = d.view().space.planets[1];
                      double mx = 0, my = 0, mr = 0;
                      core::moon_spot(Q, mx, my, mr);
                      return std::fabs(mx - Q.x) < 1e-9 && std::fabs(my - (Q.y + 4 * Q.r)) < 1e-9;
                  }());
            check("planet verb: moon distance never inside", core::doc::planet_set(j, d, 1, "moon_dist", 0.2) &&
                  std::fabs(std::hypot(d.view().space.planets[1].moon_dx, d.view().space.planets[1].moon_dy) - 1.3) < 1e-9);
        }
        check("planet verb: Remove", core::doc::planet_remove(j, d, 0) && d.view().space.planets.size() == 1 &&
                                     d.view().space.planets[0].kind == PlanetKind::Gas);
        while (core::doc::planet_add(j, d) >= 0) {}
        check("planet verb: at most eight", d.view().space.planets.size() == core::kMaxPlanets);
        core::View sv = d.view();
        sv.space.planets[0].rings = 0.7; sv.space.planets[0].ring_see = 0.85; sv.space.planets[0].moon_dx = -2.5; sv.space.planets[0].moon_dy = 1.25; sv.space.planets[0].detail = 0.8; sv.space.planets[0].atmos = 0.2; sv.space.planets[0].x = -0.3;
        sv.space.planets[0].y = 0.9; sv.space.planets[0].r = 0.01;
        const auto back = core::decode_view(core::encode_view(sv));
        check("bundle: the planets round-trip", back && back->space == sv.space);
        // A bundle saved with the s019 one planet still opens.
        {
            core::View old = core::home_of(core::View{}, core::Family::Space);
            std::string js = core::encode_view(old);
            auto at = js.find("\"space\"");
            if (at != std::string::npos) at = js.find('{', at);
            if (at != std::string::npos)
                js.insert(at + 1, "\"planet\":\"Ocean\",\"planet_x\":0.25,\"planet_y\":-0.5,\"planet_r\":0.2,\"atmos\":0.4,\"rings\":0.3,\"moon\":true,");
            const auto lo = core::decode_view(js);
            check("bundle: an s019 single planet still opens",
                  at != std::string::npos && lo && lo->space.planets.size() == 1 && lo->space.planets[0].kind == PlanetKind::Ocean &&
                  lo->space.planets[0].x == 0.25 && lo->space.planets[0].moon);
        }
    }

    {
        std::cout << "\n-- s005: the .benoit bundle --\n";
        namespace fs = std::filesystem;
        using core::View;
        // An awkward view: every field off its default, doubles with no short form.
        View v;
        v.family = core::Family::Julia;
        v.cx = -0.743643887037151; v.cy = 0.131825904205330; v.span = 1.0 / 3.0 * 1e-7;
        v.jr = -0.8; v.ji = 0.156; v.max_iter = 1234; v.auto_iter = false;
        v.palette = core::with_stop_colour(core::with_density(core::palette_named("Moss"), 2.75), 1, {1, 2, 3});
        v.trap = {true, "/somewhere/tree.JPG", 0.1 + 0.2, -1e-9, 0.0123456789};
        v.ifs = core::reframed(core::ifs_preset("Tree", 0.75), 1.0 / 3.0);
        v.ifs.colour = core::Ifs::Colour::Maps;
        v.decode = {16, 4};
        v.blend.on = true; v.blend.base = core::MaskBase::Fractal;
        v.blend.strokes.push_back({false, 0.0123f, 0.7f, {0.1f, 0.2f, 1.0f / 3.0f, 0.999f}});
        v.blend.strokes.push_back({true, 0.3f, 0.0f, {0.5f, 0.5f}});
        v.track = {{{-0.745, 0.11, 1.0 / 3.0 * 1e-3, -0.8, 0.156}, {0.1, 0.2, 0.3, 0.4, 0.5}}, 1.0 / 3.0, true};
        {
            std::string why;
            const auto back = core::decode_view(core::encode_view(v), &why);
            check("bundle: encode / decode round-trips bit for bit", back && *back == v, why);
        }
        {
            std::string why;
            check("bundle: not JSON is refused", !core::decode_view("{nope", &why) && !why.empty());
            check("bundle: a newer format is refused",
                  !core::decode_view(R"({"format": 99, "family": "Mandelbrot", "span": 3})", &why) &&
                  why.find("newer") != std::string::npos, why);
            check("bundle: an unknown family is refused",
                  !core::decode_view(R"({"format": 1, "family": "Cauliflower", "span": 3})", &why));
            check("bundle: a zero span is refused",
                  !core::decode_view(R"({"format": 1, "family": "Mandelbrot", "span": 0})", &why));
            const auto m = core::decode_view(R"({"format": 1, "family": "Tricorn", "span": 2})");
            check("bundle: missing fields keep the defaults",
                  m && m->family == core::Family::Tricorn && m->span == 2 && m->palette == View{}.palette &&
                  m->trap == core::Trap{});
            const auto bad = core::decode_view(
                R"({"format": 1, "family": "Mandelbrot", "span": 3,
                    "palette": {"name": "Ocean", "stops": [[0.5, "#000000"], [0.2, "#ffffff"]]}})");
            check("bundle: a broken palette falls back to the built-in by name",
                  bad && bad->palette == core::palette_named("Ocean"));
            const auto noph = core::decode_view(
                R"({"format": 1, "family": "Mandelbrot", "span": 3, "trap": {"on": true, "photo": ""}})");
            check("bundle: a trap with no photo is off", noph && !noph->trap.on);
        }
        check("bundle: names", core::bundle_path("/a/Sea") == "/a/Sea.benoit" &&
                               core::bundle_path("/a/Sea.benoit/") == "/a/Sea.benoit" &&
                               core::bundle_path("/a/Sea.BENOIT") == "/a/Sea.BENOIT" &&
                               core::bundle_name("/a/Sea.benoit") == "Sea" &&
                               core::bundle_name("/a/Sea.benoit/") == "Sea");

        const fs::path base = fs::temp_directory_path() / "benoit_selftest_bundle";
        std::error_code ec;
        fs::remove_all(base, ec);
        fs::create_directories(base / "pics", ec);
        const fs::path photo = base / "pics" / "Tree.JPG";
        { std::ofstream(photo) << "pretend jpeg"; }
        View w = v;
        w.trap.photo = photo.string();
        const std::string b1 = (base / "Sea.benoit").string();
        auto s1 = core::save_bundle(b1, w);
        check("bundle: save ok", s1.ok, s1.error);
        check("bundle: the photo is copied in, lower-case extension",
              fs::is_regular_file(base / "Sea.benoit" / "photo.jpg") && s1.note.empty());
        check("bundle: the saved view points INTO the bundle",
              s1.view.trap.photo == (base / "Sea.benoit" / "photo.jpg").string(), s1.view.trap.photo);
        check("bundle: no temporary left behind", !fs::exists(base / "Sea.benoit" / "view.json.tmp"));
        auto l1 = core::load_bundle(b1);
        check("bundle: load ok", l1.ok, l1.error);
        check("bundle: load gives back the saved view", l1.ok && l1.view == s1.view);
        check("bundle: is_bundle", core::is_bundle(b1) && !core::is_bundle((base / "pics").string()));

        // Save again from the bundle's own copy: nothing to copy, still fine.
        auto s2 = core::save_bundle(b1, l1.view);
        check("bundle: re-save in place keeps the photo", s2.ok && s2.view == l1.view &&
              fs::is_regular_file(base / "Sea.benoit" / "photo.jpg"), s2.error);
        // Save As elsewhere carries the photo along.
        const std::string b2 = (base / "Copy.benoit").string();
        auto s3 = core::save_bundle(b2, l1.view);
        check("bundle: save as copies the photo along", s3.ok && fs::is_regular_file(base / "Copy.benoit" / "photo.jpg"));
        // A new photo with another extension replaces the old one.
        const fs::path png = base / "pics" / "leaf.png";
        { std::ofstream(png) << "pretend png"; }
        View w2 = s3.view;
        w2.trap.photo = png.string();
        auto s4 = core::save_bundle(b2, w2);
        check("bundle: the old photo goes when the photo changes",
              s4.ok && fs::is_regular_file(base / "Copy.benoit" / "photo.png") &&
              !fs::exists(base / "Copy.benoit" / "photo.jpg"));
        // A missing photo: saved anyway, with a note, by its old path.
        View w3 = v;
        w3.trap.photo = (base / "pics" / "gone.jpg").string();
        auto s5 = core::save_bundle((base / "Gone.benoit").string(), w3);
        auto l5 = core::load_bundle((base / "Gone.benoit").string());
        check("bundle: a missing photo saves with a note", s5.ok && !s5.note.empty());
        check("bundle: ...and loads with a note, path kept", l5.ok && !l5.note.empty() && l5.view.trap.photo == w3.trap.photo);
        // Refusals.
        fs::create_directories(base / "Busy", ec);
        { std::ofstream(base / "Busy" / "x.txt") << "x"; }
        check("bundle: a non-empty folder that is not a bundle is refused",
              !core::save_bundle((base / "Busy").string(), v).ok);
        check("bundle: a file in the way is refused", !core::save_bundle(photo.string(), v).ok);
        check("bundle: loading a non-bundle says so", !core::load_bundle((base / "pics").string()).ok);
        // No photo at all: no photo file.
        auto s6 = core::save_bundle((base / "Plain.benoit").string(), View{});
        check("bundle: no photo, no photo file", s6.ok && !fs::exists(base / "Plain.benoit" / "photo"));
        fs::remove_all(base, ec);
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
            core::doc::set_palette(f.j, f.d, View{}.palette.name);
            core::doc::set_auto_iterations(f.j, f.d, true);
            core::doc::home(f.j, f.d);
            check("verbs: same family / palette / auto / home -- no steps", f.j.size() == 0);
            core::doc::set_iterations(f.j, f.d, 1);
            check("verbs: iterations clamp to kMinIter", f.d.view().max_iter == core::kMinIter);
            core::doc::set_iterations(f.j, f.d, 1 << 30);
            check("verbs: iterations clamp to kMaxIter", f.d.view().max_iter == core::kMaxIter);
            check("verbs: iteration nudges merge", f.j.size() == 1);
            {   // A slider drag on one stop is one step; undo restores the built-in.
                DFix g;
                for (int k = 1; k <= 10; ++k) core::doc::palette_move_stop(g.j, g.d, 2, 0.3 + k * 0.01);
                check("palette verbs: a stop drag merges into one step", g.j.size() == 1);
                core::doc::palette_density(g.j, g.d, 2.0);
                core::doc::palette_density(g.j, g.d, 2.5);
                check("palette verbs: density nudges merge", g.j.size() == 2);
                g.j.undo(); g.j.undo();
                check("palette verbs: undo gives the built-in back exactly",
                      core::builtin_match(g.d.view().palette) == &core::palettes().front());
            }
            core::doc::set_palette(f.j, f.d, "No such palette");
            check("verbs: an unknown palette falls back to the default, never junk",
                  f.d.view().palette == core::palettes().front());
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
        const auto inside = core::pack(v.palette.inside);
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
