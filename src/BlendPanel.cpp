#include "BlendPanel.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>
#include <gtkmm/separator.h>
#include <gtkmm/togglebutton.h>

#include <cmath>
#include <format>

namespace benoit {

namespace {
Gtk::Box* row_with(const char* text, Gtk::Widget& w, bool stretch = false) {
    auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto lab = Gtk::make_managed<Gtk::Label>(text);
    lab->set_xalign(0.0f);
    lab->set_hexpand(!stretch);
    if (stretch) { lab->set_width_chars(9); w.set_hexpand(true); }
    w.set_valign(Gtk::Align::CENTER);
    row->append(*lab);
    row->append(w);
    return row;
}
Gtk::Label* caption(const char* text) {
    auto l = Gtk::make_managed<Gtk::Label>(text);
    l->set_xalign(0.0f);
    return l;
}
// Brush size: a log slider over [kMinBrush, kMaxBrush].
double size_to_slider(double r) { return std::log(r / core::kMinBrush) / std::log(core::kMaxBrush / core::kMinBrush); }
double slider_to_size(double t) { return core::kMinBrush * std::pow(core::kMaxBrush / core::kMinBrush, t); }
}  // namespace

BlendPanel::BlendPanel(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_body("shell.blend.body", Gtk::Orientation::VERTICAL, 8),
      m_bases("shell.blend.bases", Gtk::Orientation::HORIZONTAL, 0),
      m_kinds("shell.blend.kinds", Gtk::Orientation::HORIZONTAL, 0),
      m_size("shell.blend.size"), m_soft("shell.blend.soft"),
      m_clear("shell.blend.clear"), m_count("shell.blend.count"), m_hint("shell.blend.hint") {
    set_name("shell.blend");
    registry::add("shell.blend", this);
    m_body.set_margin(6);
    m_body.set_size_request(300, -1);

    auto title = Gtk::make_managed<Gtk::Label>("Blend");
    title->set_xalign(0.0f);
    title->add_css_class("heading");
    m_body.append(*title);

    m_on.set_tooltip_text("Lay the photo over the fractal in its frame; the mask says where the fractal shows through");
    m_on.property_active().signal_changed().connect([this] {
        if (!m_painting_ui) core::doc::blend_on(m_journal, m_doc, m_on.get_active());
    });
    m_body.append(*row_with("Blend the photo in", m_on));

    m_body.append(*caption("The fractal starts"));
    m_bases.add_css_class("linked");
    Gtk::ToggleButton* first = nullptr;
    const struct { core::MaskBase b; const char* label; const char* tip; } bases[] = {
        {core::MaskBase::Subject, "Around", "Fractal around the photo's subject; the subject stays the photo"},
        {core::MaskBase::Fractal, "Everywhere", "All fractal: paint the photo back where you want it"},
        {core::MaskBase::Photo,   "Nowhere", "All photo: paint the fractal in where you want it"},
    };
    for (const auto& e : bases) {
        auto t = Gtk::make_managed<Gtk::ToggleButton>(e.label);
        t->set_hexpand(true);
        t->set_tooltip_text(e.tip);
        if (first) t->set_group(*first); else first = t;
        const core::MaskBase b = e.b;
        t->signal_toggled().connect([this, t, b] {
            if (m_painting_ui || !t->get_active()) return;
            core::doc::blend_base(m_journal, m_doc, b);
        });
        m_bases.append(*t);
    }
    m_body.append(m_bases);

    m_body.append(*Gtk::make_managed<Gtk::Separator>(Gtk::Orientation::HORIZONTAL));
    m_paint.set_tooltip_text("Drag on the canvas to paint the mask. Middle-drag pans; the wheel zooms.");
    m_paint.property_active().signal_changed().connect([this] {
        if (!m_painting_ui && m_on_paint) m_on_paint(m_paint.get_active());
    });
    m_body.append(*row_with("Paint the mask  (B)", m_paint));

    m_kinds.add_css_class("linked");
    auto frac = Gtk::make_managed<Gtk::ToggleButton>("Fractal");
    auto phot = Gtk::make_managed<Gtk::ToggleButton>("Photo");
    phot->set_group(*frac);
    frac->set_tooltip_text("The brush paints the fractal in  (X swaps)");
    phot->set_tooltip_text("The brush paints the photo back  (X swaps)");
    for (auto* t : {frac, phot}) { t->set_hexpand(true); m_kinds.append(*t); }
    frac->signal_toggled().connect([this, frac] {
        if (m_painting_ui || !frac->get_active()) return;
        m_brush.fractal = true; brush_changed();
    });
    phot->signal_toggled().connect([this, phot] {
        if (m_painting_ui || !phot->get_active()) return;
        m_brush.fractal = false; brush_changed();
    });
    m_body.append(*row_with("Brush", m_kinds));

    for (auto* s : {&m_size, &m_soft}) {
        s->set_range(0.0, 1.0);
        s->set_increments(0.01, 0.1);
        s->set_draw_value(false);
        s->set_size_request(160, -1);
    }
    m_size.set_tooltip_text("Brush size  ([ and ])");
    m_soft.set_tooltip_text("How far the brush's edge fades");
    m_size.signal_value_changed().connect([this] {
        if (m_painting_ui) return;
        m_brush.radius = static_cast<float>(slider_to_size(m_size.get_value()));
        brush_changed();
    });
    m_soft.signal_value_changed().connect([this] {
        if (m_painting_ui) return;
        m_brush.hardness = static_cast<float>(1.0 - m_soft.get_value());
        brush_changed();
    });
    m_body.append(*row_with("Size", m_size, true));
    m_body.append(*row_with("Softness", m_soft, true));

    auto crow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    m_count.set_xalign(0.0f);
    m_count.set_hexpand(true);
    m_clear.set_label("Clear strokes");
    m_clear.set_tooltip_text("Take every stroke away; the start stays");
    m_clear.signal_clicked().connect([this] { core::doc::blend_clear(m_journal, m_doc); });
    crow->append(m_count);
    crow->append(m_clear);
    m_body.append(*crow);

    m_hint.set_wrap(true);
    m_hint.set_max_width_chars(36);
    m_hint.set_xalign(0.0f);
    m_hint.add_css_class("dim-label");
    m_body.append(m_hint);

    set_child(m_body);
    signal_show().connect([this] { refresh(!m_doc.view().trap.photo.empty(), m_painting, m_brush); });
}

BlendPanel::~BlendPanel() { registry::remove(this); }

void BlendPanel::brush_changed() {
    if (m_on_brush) m_on_brush(m_brush);
}

void BlendPanel::refresh(bool have_photo, bool painting, const core::Stroke& brush) {
    const core::View v = m_doc.view();
    m_painting = painting;
    m_brush = brush;
    m_painting_ui = true;
    m_on.set_active(v.blend.on);
    const core::MaskBase order[] = {core::MaskBase::Subject, core::MaskBase::Fractal, core::MaskBase::Photo};
    int i = 0;
    for (auto* c = m_bases.get_first_child(); c; c = c->get_next_sibling(), ++i)
        if (auto* t = dynamic_cast<Gtk::ToggleButton*>(c)) t->set_active(order[i] == v.blend.base);
    m_paint.set_active(painting);
    i = 0;
    for (auto* c = m_kinds.get_first_child(); c; c = c->get_next_sibling(), ++i)
        if (auto* t = dynamic_cast<Gtk::ToggleButton*>(c)) t->set_active((i == 0) == brush.fractal);
    m_size.set_value(size_to_slider(brush.radius));
    m_soft.set_value(1.0 - brush.hardness);
    m_painting_ui = false;
    const auto n = v.blend.strokes.size();
    m_count.set_text(n == 0 ? "No strokes" : std::format("{} stroke{}", n, n == 1 ? "" : "s"));
    m_clear.set_sensitive(n > 0);
    for (Gtk::Widget* w : {static_cast<Gtk::Widget*>(&m_on), static_cast<Gtk::Widget*>(&m_bases),
                           static_cast<Gtk::Widget*>(&m_paint)})
        w->set_sensitive(have_photo);
    m_hint.set_text(have_photo
        ? "The photo lies over the fractal in its frame -- the IFS and decode frame, or the trap's "
          "rectangle. Where the mask says fractal, the fractal shows through: keep a face, let the "
          "rest dissolve."
        : "Open a photo (Ctrl+Shift+O) to blend it with the fractal.");
}

}  // namespace benoit
