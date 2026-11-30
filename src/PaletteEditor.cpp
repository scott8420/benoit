#include "PaletteEditor.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>

#include <cmath>

namespace benoit {

namespace {
Gdk::RGBA to_rgba(core::Rgb c) {
    Gdk::RGBA r;
    r.set_rgba(c.r / 255.0, c.g / 255.0, c.b / 255.0, 1.0);
    return r;
}
core::Rgb from_rgba(const Gdk::RGBA& r) {
    const auto b = [](double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)); };
    return {b(r.get_red()), b(r.get_green()), b(r.get_blue())};
}
}  // namespace

PaletteEditor::PaletteEditor(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_dialog(Gtk::ColorDialog::create()),
      m_body("shell.palette_editor.body", Gtk::Orientation::VERTICAL, 8),
      m_name("shell.palette_editor.name"),
      m_rows_box("shell.palette_editor.rows", Gtk::Orientation::VERTICAL, 4),
      m_add("shell.palette_editor.add"),
      m_density("shell.palette_editor.density", Gtk::Orientation::HORIZONTAL),
      m_inside(Gtk::ColorDialog::create()) {
    set_name("shell.palette_editor");
    registry::add("shell.palette_editor", this);
    m_dialog->set_with_alpha(false);
    m_inside.get_dialog()->set_with_alpha(false);

    m_body.set_margin(6);
    m_body.set_size_request(340, -1);
    m_name.set_xalign(0.0f);
    m_name.add_css_class("heading");
    m_body.append(m_name);

    m_strip.set_content_height(28);
    m_strip.set_draw_func(sigc::mem_fun(*this, &PaletteEditor::draw_strip));
    m_body.append(m_strip);

    // Up to kMaxStops rows: scroll past ~7 so the popover fits a short window.
    auto scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    scroll->set_propagate_natural_height(true);
    scroll->set_max_content_height(330);
    scroll->set_child(m_rows_box);
    m_body.append(*scroll);

    m_add.set_label("Add stop");
    m_add.set_halign(Gtk::Align::START);
    m_add.signal_clicked().connect([this] { core::doc::palette_add_stop(m_journal, m_doc); });
    m_body.append(m_add);

    auto grid = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto dl = Gtk::make_managed<Gtk::Label>("Bands");
    m_density.set_range(core::kMinDensity, core::kMaxDensity);
    m_density.set_increments(0.05, 0.25);
    m_density.set_digits(2);
    m_density.set_draw_value(true);
    m_density.set_hexpand(true);
    m_density.set_tooltip_text("How tightly the colours cycle: left = broad, right = fine stripes");
    m_density.signal_value_changed().connect([this] {
        if (!m_painting) core::doc::palette_density(m_journal, m_doc, m_density.get_value());
    });
    auto il = Gtk::make_managed<Gtk::Label>("Inside");
    m_inside.set_tooltip_text("The colour of points that never escape");
    m_inside.property_rgba().signal_changed().connect([this] {
        if (!m_painting) core::doc::palette_inside(m_journal, m_doc, from_rgba(m_inside.get_rgba()));
    });
    grid->append(*dl);
    grid->append(m_density);
    grid->append(*il);
    grid->append(m_inside);
    m_body.append(*grid);

    set_child(m_body);
    signal_show().connect([this] { refresh(); });
}

PaletteEditor::~PaletteEditor() { registry::remove(this); }

void PaletteEditor::rebuild_rows() {
    while (auto* c = m_rows_box.get_first_child()) m_rows_box.remove(*c);
    m_rows.clear();
    const auto& pal = m_doc.view().palette;
    for (std::size_t i = 0; i < pal.stops.size(); ++i) {
        Row r;
        r.box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
        r.colour = Gtk::make_managed<Gtk::ColorDialogButton>(m_dialog);
        r.place = Gtk::make_managed<Gtk::Scale>(Gtk::Orientation::HORIZONTAL);
        r.place->set_range(0.0, 1.0);
        r.place->set_increments(0.01, 0.05);
        r.place->set_digits(2);
        r.place->set_draw_value(true);
        r.place->set_hexpand(true);
        r.remove = Gtk::make_managed<Gtk::Button>();
        r.remove->set_icon_name("list-remove-symbolic");
        r.remove->set_has_frame(false);
        r.remove->set_tooltip_text("Remove this stop");
        if (i == 0) {
            r.place->set_sensitive(false);   // the anchor at 0
            r.place->set_tooltip_text("The first stop is the anchor at 0");
            r.remove->set_sensitive(false);
        }
        r.colour->property_rgba().signal_changed().connect([this, i, c = r.colour] {
            if (!m_painting) core::doc::palette_stop_colour(m_journal, m_doc, i, from_rgba(c->get_rgba()));
        });
        r.place->signal_value_changed().connect([this, i, s = r.place] {
            if (!m_painting) core::doc::palette_move_stop(m_journal, m_doc, i, s->get_value());
        });
        r.remove->signal_clicked().connect([this, i] { core::doc::palette_remove_stop(m_journal, m_doc, i); });
        r.box->append(*r.colour);
        r.box->append(*r.place);
        r.box->append(*r.remove);
        m_rows_box.append(*r.box);
        m_rows.push_back(r);
    }
}

void PaletteEditor::refresh() {
    const auto& pal = m_doc.view().palette;
    m_painting = true;
    if (m_rows.size() != pal.stops.size()) rebuild_rows();
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        const auto& s = pal.stops[i];
        if (!(from_rgba(m_rows[i].colour->get_rgba()) == s.c)) m_rows[i].colour->set_rgba(to_rgba(s.c));
        if (std::fabs(m_rows[i].place->get_value() - s.t) > 1e-9) m_rows[i].place->set_value(s.t);
        m_rows[i].remove->set_sensitive(i > 0 && pal.stops.size() > 2);
    }
    m_add.set_sensitive(pal.stops.size() < core::kMaxStops);
    if (std::fabs(m_density.get_value() - pal.density) > 1e-9) m_density.set_value(pal.density);
    if (!(from_rgba(m_inside.get_rgba()) == pal.inside)) m_inside.set_rgba(to_rgba(pal.inside));
    m_name.set_text(pal.name);
    m_painting = false;
    m_strip.queue_draw();
}

void PaletteEditor::draw_strip(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    const auto& pal = m_doc.view().palette;
    for (int x = 0; x < w; ++x) {
        const core::Rgb c = pal.at((x + 0.5) / w);
        cr->set_source_rgb(c.r / 255.0, c.g / 255.0, c.b / 255.0);
        cr->rectangle(x, 0, 1, h);
        cr->fill();
    }
    // A tick per stop, dark under light so it reads on any colour.
    for (const auto& s : pal.stops) {
        const double x = std::round(s.t * (w - 1)) + 0.5;
        cr->set_line_width(3);
        cr->set_source_rgba(0, 0, 0, 0.6);
        cr->move_to(x, h - 8); cr->line_to(x, h);
        cr->stroke();
        cr->set_line_width(1);
        cr->set_source_rgba(1, 1, 1, 0.95);
        cr->move_to(x, h - 8); cr->line_to(x, h);
        cr->stroke();
    }
}

}  // namespace benoit
