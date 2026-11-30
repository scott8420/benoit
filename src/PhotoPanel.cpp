#include "PhotoPanel.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>

#include <algorithm>
#include <cmath>

namespace benoit {

namespace {
// The size slider: log10(trap width / view height).
constexpr double kSizeLo = -2.5, kSizeHi = 1.0;

std::string base_name(const std::string& p) {
    const auto s = p.find_last_of('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}
}  // namespace

PhotoPanel::PhotoPanel(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_body("shell.photo.body", Gtk::Orientation::VERTICAL, 8),
      m_name("shell.photo.name"),
      m_open("shell.photo.open"),
      m_size("shell.photo.size", Gtk::Orientation::HORIZONTAL),
      m_here("shell.photo.here"),
      m_hint("shell.photo.hint") {
    set_name("shell.photo");
    registry::add("shell.photo", this);

    m_body.set_margin(6);
    m_body.set_size_request(300, -1);
    auto title = Gtk::make_managed<Gtk::Label>("Photo");
    title->set_xalign(0.0f);
    title->add_css_class("heading");
    m_body.append(*title);

    m_thumb.set_content_fit(Gtk::ContentFit::CONTAIN);
    m_thumb.set_size_request(288, 160);
    m_thumb.set_can_shrink(true);
    m_thumb.add_css_class("photo-thumb");
    m_body.append(m_thumb);
    m_name.set_xalign(0.0f);
    m_name.set_ellipsize(Pango::EllipsizeMode::MIDDLE);
    m_name.set_wrap(true);
    m_body.append(m_name);

    m_open.set_label("Open photo…");
    m_open.set_tooltip_text("Choose a picture to weave into the fractal  (Ctrl+Shift+O)");
    m_open.signal_clicked().connect([this] {
        popdown();   // the file dialog takes over
        if (m_on_open) m_on_open();
    });
    m_body.append(m_open);

    auto on_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto on_label = Gtk::make_managed<Gtk::Label>("Orbit trap");
    on_label->set_xalign(0.0f);
    on_label->set_hexpand(true);
    m_on.set_valign(Gtk::Align::CENTER);
    m_on.set_tooltip_text("Points whose orbit lands in the photo take its colour");
    m_on.property_active().signal_changed().connect([this] {
        if (m_painting) return;
        if (!core::doc::trap_on(m_journal, m_doc, m_on.get_active())) refresh();
    });
    on_row->append(*on_label);
    on_row->append(m_on);
    m_body.append(*on_row);

    auto size_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto size_label = Gtk::make_managed<Gtk::Label>("Size");
    m_size.set_range(kSizeLo, kSizeHi);
    m_size.set_increments(0.02, 0.1);
    m_size.set_draw_value(false);
    m_size.set_hexpand(true);
    m_size.set_tooltip_text("How big the photo lies on the plane, against the window");
    m_size.signal_value_changed().connect([this] {
        if (m_painting) return;
        const double span = m_doc.view().span;
        core::doc::trap_size(m_journal, m_doc, span * std::pow(10.0, m_size.get_value()));
    });
    size_row->append(*size_label);
    size_row->append(m_size);
    m_body.append(*size_row);

    m_here.set_label("Trap here");
    m_here.set_tooltip_text("Put the photo in the middle of the window, a third of its height");
    m_here.set_halign(Gtk::Align::START);
    m_here.signal_clicked().connect([this] { core::doc::trap_here(m_journal, m_doc); });
    m_body.append(m_here);

    m_hint.set_text("Zoom into a spiral or a bulb: the photo repeats, shrinks and twists through it.");
    m_hint.set_wrap(true);
    m_hint.set_max_width_chars(36);
    m_hint.set_xalign(0.0f);
    m_hint.add_css_class("dim-label");
    m_body.append(m_hint);

    set_child(m_body);
    signal_show().connect([this] { refresh(); });
}

PhotoPanel::~PhotoPanel() { registry::remove(this); }

void PhotoPanel::refresh(const std::string& error) {
    const core::View v = m_doc.view();
    const core::Trap& t = v.trap;
    m_painting = true;
    const bool have = !t.photo.empty();
    if (t.photo != m_shown) {
        m_shown = t.photo;
        if (have && error.empty()) m_thumb.set_filename(t.photo);
        else                       m_thumb.set_paintable({});
    }
    if (!have)               m_name.set_text("No photo yet. Open one to begin.");
    else if (!error.empty()) m_name.set_text(base_name(t.photo) + " could not be read: " + error);
    else if (v.family == core::Family::Newton) m_name.set_text(base_name(t.photo) + "  (Newton has no orbit trap)");
    else if (v.family == core::Family::Ifs)    m_name.set_text(base_name(t.photo) + "  (the IFS takes its colours from it)");
    else if (v.family == core::Family::Decode) m_name.set_text(base_name(t.photo) + "  (the decode redraws it from rules)");
    else                     m_name.set_text(base_name(t.photo));
    m_thumb.set_visible(have && error.empty());
    m_on.set_sensitive(have);
    m_on.set_active(t.on);
    m_size.set_sensitive(have && t.on);
    m_here.set_sensitive(have && t.on);
    const double rel = std::clamp(std::log10(t.size / v.span), kSizeLo, kSizeHi);
    if (std::fabs(m_size.get_value() - rel) > 1e-9) m_size.set_value(rel);
    m_painting = false;
}

}  // namespace benoit
