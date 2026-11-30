#include "Shell.hpp"
#include "Log.hpp"
#include "core/Palette.hpp"

#include <gtkmm/editable.h>
#include <gtkmm/textview.h>
#include <glibmm/markup.h>

#include <cmath>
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
}

// The preview shows while the pointer is over the Mandelbrot (and the menu
// allows it); it hides on leave, on another family, and mid-drag.
void Shell::update_preview() {  // helper
    const core::View v = m_doc.view();
    if (m_use_preview && m_hover && v.family == core::Family::Mandelbrot)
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
                     GpuView::gpu_can_draw(m_doc.view(), m_explorer.view_h() * sf);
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
    const auto& pals = core::palettes();
    for (guint i = 0; i < pals.size(); ++i)
        if (pals[i].name == v.palette && m_palette.get_selected() != i) m_palette.set_selected(i);
    // The field shows what the renderer uses -- the automatic count while
    // Auto is on, so you can watch it climb as you zoom.
    if (static_cast<int>(m_iterations.get_value()) != v.iterations()) m_iterations.set_value(v.iterations());
    if (m_auto_iter.get_active() != v.auto_iter) m_auto_iter.set_active(v.auto_iter);
    m_painting = false;
}

// The readout, bottom-left on the canvas.
void Shell::update_status() {  // helper
    const core::View v = m_doc.view();
    std::string s{core::family_name(v.family)};
    if (v.family == core::Family::Julia) s += "  c = " + cx_text(v.jr, v.ji, 4);
    s += "   " + mag_text(v.magnification());
    if (m_hover) s += "   " + cx_text(m_hover->x, m_hover->y, digits_for(v.span));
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
    m += "Palette  " + v.palette + "\n\n";
    if (m_render_ms > 0)
        m += std::format("Last render  {} × {} px in {:.0f} ms\n", m_render_w, m_render_h, m_render_ms);
    m += std::string("Drawn by  ") + (m_explorer.cpu_active() ? "the CPU" : "the GPU") + "\n";
    m += "GPU  " + Glib::Markup::escape_text(m_gpu.describe()).raw() + "\n";
    m += std::format("Undo steps  {}", m_journal.size());
    m_right_report.set_markup(m);
}

}  // namespace benoit
