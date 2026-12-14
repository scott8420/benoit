#include "Shell.hpp"
#include "Log.hpp"
#include "Explain.hpp"
#include "core/Bundle.hpp"
#include "core/Palette.hpp"
#include "core/Recents.hpp"

#include <gtkmm/editable.h>
#include <gtkmm/textview.h>
#include <glibmm/markup.h>
#include <glibmm/miscutils.h>
#include <glibmm/variant.h>

#include <cmath>
#include <cctype>
#include <format>

// Shell_helpers.cpp -- HELPERS. Reusable orchestration called from zones,
// bindings and handlers: the window following the model.

namespace benoit {

namespace {
std::string cx_text(double re, double im, int digits) {
    return std::format("{:.{}f} {} {:.{}f}i", re, digits, im < 0 ? "−" : "+", std::fabs(im), digits);
}
// Enough decimals to tell two neighbouring pixels apart at this span.
int digits_for(double span) {
    return std::clamp(static_cast<int>(std::ceil(-std::log10(span / 1000.0))), 3, 16);
}
std::string mag_text(double m) {
    if (m < 1000) return std::format("×{:.3g}", m);
    const int e = static_cast<int>(std::floor(std::log10(m)));
    return std::format("×{:.2f}e{}", m / std::pow(10.0, e), e);
}
}  // namespace

// Every write to the document lands here (the store's on_change): repaint the
// canvas, put the controls where the model says, refresh the readout.
void Shell::on_doc_changed() {  // helper
    choose_renderer();
    m_explorer.refresh();
    update_preview();   // a family change hides it; a palette change recolours it
    sync_controls();
    update_status();
    update_title();
}

// The preview shows while the pointer is over the Mandelbrot (and the menu
// allows it); it hides on leave, on another family, and mid-drag.
void Shell::update_preview() {  // helper
    const core::View v = m_doc.view();
    if (m_use_preview && m_hover && v.family == core::Family::Mandelbrot && !m_flying)
        m_preview.show_view(core::julia_preview(v, m_hover->x, m_hover->y));
    else
        m_preview.show_view(std::nullopt);
}

// GPU while fp32 can draw this view; the CPU past that, when GL is missing,
// or when the menu says so. The switch is per change, so zooming in past
// ~x7500 hands over to the CPU mid-zoom and zooming back out hands back.
void Shell::choose_renderer() {  // helper
    const int sf = std::max(get_scale_factor(), 1);
    const bool gpu = m_use_gpu && m_gpu.available() &&
                     GpuView::gpu_can_draw(m_explorer.shown(), m_explorer.view_h() * sf);
    m_explorer.set_cpu_active(!gpu);
    if (gpu) m_gpu.refresh();
}

// The controls FROM the model -- after undo, too, so the family menu never
// claims Julia while the canvas shows the Mandelbrot. m_painting keeps each
// control's own signal from writing the value straight back as a new step.
void Shell::sync_controls() {  // helper
    const core::View v = m_doc.view();
    m_painting = true;
    const auto& fams = core::families();
    for (guint i = 0; i < fams.size(); ++i)
        if (fams[i] == v.family && m_family.get_selected() != i) m_family.set_selected(i);
    // The list is the built-ins, then "Custom": an edited palette shows Custom.
    const auto& pals = core::palettes();
    guint want = static_cast<guint>(pals.size());
    for (guint i = 0; i < pals.size(); ++i)
        if (pals[i] == v.palette) want = i;
    if (m_palette.get_selected() != want) m_palette.set_selected(want);
    m_palette_editor.refresh();
    const bool ifs = v.family == core::Family::Ifs;
    m_ifs_button.set_visible(ifs);
    m_ifs_panel.refresh(!v.trap.photo.empty() && m_photos.get(v.trap.photo), m_explorer.selected_map());
    if (ifs) {
        std::string score;
        if (const core::Mask* m = subject_mask()) {
            const auto sc = core::collage_score(v.ifs, *m);
            score = std::format("Covers {:.0f}% of the subject; {:.0f}% of the copies spill over.",
                                100 * sc.covered, 100 * sc.spill);
        }
        m_ifs_panel.set_score(score);
    }
    const bool dec = v.family == core::Family::Decode;
    m_decode_button.set_visible(dec);
    m_decode_panel.refresh(!v.trap.photo.empty() && m_photos.get(v.trap.photo));
    const bool land = v.family == core::Family::Landscape;   // s013
    m_land_button.set_visible(land);
    m_land_panel.refresh(!v.trap.photo.empty() && m_photos.get(v.trap.photo), m_explorer.selected_figure());
    const bool space = v.family == core::Family::Space;   // s017
    m_space_button.set_visible(space);
    m_space_panel.refresh();
    {   // s008
        const bool have = !v.trap.photo.empty() && m_photos.get(v.trap.photo);
        m_blend_button.set_visible(have && !land && !space);
        if (!have && m_explorer.painting()) {
            m_explorer.set_painting(false);
            if (m_act_paint) m_act_paint->change_state(false);
        }
        m_blend_panel.refresh(have, m_explorer.painting(), m_explorer.brush());
    }
    m_flight_panel.refresh(m_flying, m_flying ? fly_time() : 0.0, m_show_keys);   // s010
    // The chaos game has no iteration count; the decode has its own steps.
    m_iterations.set_sensitive(!ifs && !dec && !land && !space);
    m_auto_iter.set_sensitive(!ifs && !dec && !land && !space);
    // The decode is the photo's own colours: the palette has nothing to paint.
    m_palette.set_visible(!dec && !land);
    m_palette_button.set_visible(!dec && !land);
    refresh_maths();
    m_photo_panel.refresh(v.trap.photo.empty() ? std::string() : (m_photos.get(v.trap.photo) ? std::string() : m_photos.error(v.trap.photo)));
    // The field shows what the renderer uses -- the automatic count while
    // Auto is on, so you can watch it climb as you zoom.
    if (static_cast<int>(m_iterations.get_value()) != v.iterations()) m_iterations.set_value(v.iterations());
    if (m_auto_iter.get_active() != v.auto_iter) m_auto_iter.set_active(v.auto_iter);
    m_painting = false;
}

// s019: the render indicator. Polled (cheap: a few atomics) every 120 ms.
bool Shell::on_busy_tick() {  // helper
    const auto p = m_explorer.cpu_active() ? m_explorer.progress() : ExplorerView::Progress{};
    const bool show = p.busy && p.seconds > 0.4 && !m_flying;
    if (show != m_busy_box.get_visible()) m_busy_box.set_visible(show);
    if (!show) { if (m_busy_spin.get_spinning()) m_busy_spin.stop(); return true; }
    if (!m_busy_spin.get_spinning()) m_busy_spin.start();
    const char* what = "Rendering";   // s020: one bar over every pass
    if (p.frac >= 0) {
        m_busy_text.set_text(std::format("{} {:.0f}%", what, 100 * p.frac));
        m_busy_bar.set_fraction(p.frac);
        m_busy_bar.set_visible(true);
    } else {
        m_busy_text.set_text(std::format("{}…", what));
        m_busy_bar.set_visible(false);
    }
    return true;
}

// The readout, bottom-left on the canvas.
void Shell::update_status() {  // helper
    const core::View v = m_explorer.shown();   // s010: the flight's view while flying
    std::string s{core::family_name(v.family)};
    if (v.family == core::Family::Julia) s += "  c = " + cx_text(v.jr, v.ji, 4);
    // The IFS's x1 is its own home framing, not the Mandelbrot's 3 units.
    const bool framed = v.family == core::Family::Ifs || v.family == core::Family::Decode;
    if (v.family == core::Family::Landscape) {   // s013: where the camera stands
        s += std::format("   {} land   height {:.0f} m   facing {:.0f}\u00b0", core::land_style_name(v.land.style),
                         v.span * 1000.0, v.land.heading);
        if (m_photos.get(v.trap.photo)) s += "   from the photo";
        if (const auto n = v.land.figures.size()) s += std::format("   {} figure{}", n, n == 1 ? "" : "s");
    } else if (v.family == core::Family::Space) {   // s017
        std::string kind{core::space_kind_name(v.space.kind)};
        kind[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(kind[0])));
        s += std::format("   {} {}   {}", core::space_colours_name(v.space.colours), kind, mag_text(v.magnification()));
    } else
    s += "   " + mag_text(framed ? core::home_of(v).span / v.span : v.magnification());
    if (v.family == core::Family::Ifs)
        s += std::format("   {} map{}", v.ifs.maps.size(), v.ifs.maps.size() == 1 ? "" : "s");
    else if (v.family == core::Family::Decode) {
        if (m_photos.get(v.trap.photo))
            s += std::format("   {} px blocks, {} step{}", v.decode.block, v.decode.iterations,
                             v.decode.iterations == 1 ? "" : "s");
        else
            s += "   open a photo (Ctrl+Shift+O)";
    }
    else if (v.trap.on && v.family != core::Family::Newton && v.family != core::Family::Landscape && v.family != core::Family::Space && m_photos.get(v.trap.photo)) s += "   photo trap";
    if (v.blend.on && m_photos.get(v.trap.photo)) {
        const auto n = v.blend.strokes.size();
        s += n ? std::format("   blend, {} stroke{}", n, n == 1 ? "" : "s") : std::string("   blend");
    }
    if (m_flying) {
        const double T = core::track_seconds(v), t = fly_time();
        const double shown = v.track.loop && T > 0 ? std::fmod(t, T) : std::min(t, T);
        s += std::format("   flying {:.0f} / {:.0f} s  (Space lands)", shown, T);
    }
    if (m_explorer.painting())
        s += std::format("   painting the {}", m_explorer.brush().fractal ? "fractal" : "photo");
    if (m_hover && !m_flying && v.family != core::Family::Landscape && v.family != core::Family::Space) s += "   " + cx_text(m_hover->x, m_hover->y, digits_for(v.span));
    if (!m_explorer.cpu_active())  s += "   GPU";
    else if (m_render_ms > 0)      s += std::format("   CPU {:.0f} ms", m_render_ms);
    if (!m_said.empty()) s += "   ·   " + m_said;
    m_status.set_text(s);
}

// Undo / Redo say what they would do, and grey when there is nothing. A new
// step (not an undo / redo) clears the "Undid: ..." note.
void Shell::update_undo_ui() {  // helper
    if (m_act_undo) m_act_undo->set_enabled(m_journal.can_undo());
    if (m_act_redo) m_act_redo->set_enabled(m_journal.can_redo());
    const std::string u = m_journal.undo_label(), r = m_journal.redo_label();
    m_undo_button.set_tooltip_text(u.empty() ? "Nothing to undo" : "Undo " + u + "  (Ctrl+Z)");
    m_redo_button.set_tooltip_text(r.empty() ? "Nothing to redo" : "Redo " + r + "  (Ctrl+Shift+Z)");
    if (m_edit_menu) {
        m_edit_menu->remove_all();
        m_edit_menu->append(u.empty() ? "Undo" : "Undo " + u, "win.undo");
        m_edit_menu->append(r.empty() ? "Redo" : "Redo " + r, "win.redo");
    }
    if (!m_journal.can_redo()) m_said.clear();   // a fresh step: the note is history
    update_status();
}

bool Shell::focus_is_text() const {  // helper
    for (const Gtk::Widget* w = get_focus(); w; w = w->get_parent())
        if (dynamic_cast<const Gtk::TextView*>(w) || dynamic_cast<const Gtk::Editable*>(w)) return true;
    return false;
}

void Shell::apply_drawers() {  // helper: revealers + scrim from m_drawers
    using Side = core::Drawers::Side;
    if (m_drawers.is_open(Side::Right)) refresh_right_drawer();
    m_left_drawer.set_reveal_child(m_drawers.is_open(Side::Left));
    m_right_drawer.set_reveal_child(m_drawers.is_open(Side::Right));
    m_scrim.set_visible(m_drawers.scrim());
    if (!m_drawers.scrim()) m_explorer.grab_focus();
}

void Shell::refresh_right_drawer() {  // helper: the report drawer
    const core::View v = m_doc.view();
    const int d = digits_for(v.span);
    std::string m;
    m += "<b>" + std::string(core::family_name(v.family)) + "</b>\n\n";
    m += std::format("Centre\n<tt>{:.{}f}\n{:+.{}f} i</tt>\n\n", v.cx, d, v.cy, d);
    m += std::format("Height of view  <tt>{:.4g}</tt>\n", v.span);
    m += "Magnification  <tt>" + mag_text(v.magnification()) + "</tt>\n";
    if (v.family == core::Family::Julia)
        m += std::format("Julia c  <tt>{:.6f} {:+.6f} i</tt>\n", v.jr, v.ji);
    m += std::format("Iterations  <tt>{}</tt>  ({})\n", v.iterations(), v.auto_iter ? "auto" : "fixed");
    m += "Palette  " + Glib::Markup::escape_text(v.palette.name).raw() + "\n";
    if (!v.trap.photo.empty()) {
        const auto slash = v.trap.photo.find_last_of('/');
        const std::string nm = slash == std::string::npos ? v.trap.photo : v.trap.photo.substr(slash + 1);
        m += "Photo  " + Glib::Markup::escape_text(nm).raw() + (v.trap.on ? "" : "  (trap off)") + "\n";
        if (v.trap.on)
            m += std::format("Trap  <tt>{:.6g} {:+.6g} i</tt>, {:.4g} wide\n", v.trap.x, v.trap.y, v.trap.size);
    }
    m += "\n";
    if (m_render_ms > 0)
        m += std::format("Last render  {} × {} px in {:.0f} ms\n", m_render_w, m_render_h, m_render_ms);
    m += std::string("Drawn by  ") + (m_explorer.cpu_active() ? "the CPU" : "the GPU") + "\n";
    m += "GPU  " + Glib::Markup::escape_text(m_gpu.describe()).raw() + "\n";
    m += std::format("Undo steps  {}", m_journal.size());
    m_right_report.set_markup(m);
}

// ── s005: saved work ───────────────────────────────────────────────────────
bool Shell::is_dirty() const {  // helper
    return !(m_doc.view() == m_saved);
}

// "Sea — Benoit", "• Sea — Benoit" with unsaved changes; "Benoit" untitled
// and clean (a fresh view is nothing to lose).
void Shell::update_title() {  // helper
    const bool dirty = is_dirty();
    std::string t = m_bundle.empty() ? (dirty ? "Untitled" : "") : core::bundle_name(m_bundle);
    if (!t.empty()) t = (dirty ? "• " : "") + t + " — Benoit";
    else            t = "Benoit";
    if (get_title().raw() != t) set_title(t);
    if (auto a = std::dynamic_pointer_cast<Gio::SimpleAction>(lookup_action("save")))
        a->set_enabled(dirty || m_bundle.empty());
}

void Shell::remember_recent(const std::string& dir) {  // helper
    core::recents_add(m_recents, dir);
    core::save_recents(Glib::get_user_config_dir() + "/benoit/recent.json", m_recents);
    rebuild_recent_menu();
}

void Shell::rebuild_recent_menu() {  // helper
    if (!m_recent_menu) return;
    m_recent_menu->remove_all();
    for (const auto& p : m_recents) {
        auto item = Gio::MenuItem::create(core::bundle_name(p), "");
        item->set_action_and_target("win.open-recent", Glib::Variant<Glib::ustring>::create(p));
        m_recent_menu->append_item(item);
    }
    if (m_recents.empty()) m_recent_menu->append("No saved views yet", "win.none");
}

void Shell::say(const std::string& note) {  // helper
    m_said = note;
    update_status();
}

// s006: the left drawer's "The maths" follows the family (set only on a change).
void Shell::refresh_maths() {  // helper
    const auto f = m_doc.view().family;
    if (f == m_maths_family && !m_maths.get_text().empty()) return;
    m_maths_family = f;
    m_maths.set_markup(maths_markup(f));
}

const core::Mask* Shell::subject_mask() {  // helper
    const core::View v = m_doc.view();
    auto photo = v.trap.photo.empty() ? nullptr : m_photos.get(v.trap.photo);
    if (!photo) return nullptr;
    if (photo != m_mask_photo) {
        m_mask = core::subject_mask(*photo);
        m_mask_photo = photo;
    }
    return &m_mask;
}

}  // namespace benoit
