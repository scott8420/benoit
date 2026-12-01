#include "LandPanel.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>
#include <gtkmm/separator.h>
#include <gtkmm/togglebutton.h>

#include <chrono>
#include <cmath>

namespace benoit {

namespace {
Gtk::Label* heading(const char* text) {
    auto l = Gtk::make_managed<Gtk::Label>(text);
    l->set_xalign(0.0f);
    l->add_css_class("heading");
    return l;
}
double field(const core::Land& L, const std::string& k) {
    if (k == "rough") return L.rough;
    if (k == "relief") return L.relief;
    if (k == "water") return L.water;
    if (k == "snow") return L.snow;
    if (k == "haze") return L.haze;
    if (k == "sun_az") return L.sun_az;
    if (k == "sun_el") return L.sun_el;
    if (k == "heading") return L.heading > 180 ? L.heading - 360 : L.heading;   // -180 .. 180
    if (k == "pitch") return L.pitch;
    if (k == "follow") return L.follow;
    return 0;
}
constexpr core::LandStyle kStyles[] = {core::LandStyle::Rolling, core::LandStyle::Ridged, core::LandStyle::Alien};
}  // namespace

Gtk::Box* LandPanel::slider(const char* label, const std::string& key, double lo, double hi, double step,
                            double scale_by, const char* tip) {
    auto* s = Gtk::make_managed<widgets::Scale>("shell.land." + key);
    s->set_range(lo, hi);
    s->set_increments(step, step * 5);
    s->set_draw_value(false);
    s->set_hexpand(true);
    s->set_tooltip_text(tip);
    s->signal_value_changed().connect([this, s, key, scale_by] {
        if (!m_syncing) core::doc::land_set(m_journal, m_doc, key, s->get_value() / scale_by);
    });
    m_sliders.push_back({key, s, scale_by});
    auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto lab = Gtk::make_managed<Gtk::Label>(label);
    lab->set_xalign(0.0f);
    lab->set_width_chars(11);
    row->append(*lab);
    row->append(*s);
    return row;
}

LandPanel::LandPanel(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_body("shell.land.body", Gtk::Orientation::VERTICAL, 6),
      m_styles("shell.land.styles", Gtk::Orientation::HORIZONTAL, 0),
      m_new("shell.land.new"),
      m_photo_box("shell.land.photo", Gtk::Orientation::VERTICAL, 6),
      m_hint("shell.land.hint") {
    set_name("shell.land");
    registry::add("shell.land", this);
    m_body.set_margin(6);
    m_body.set_size_request(320, -1);

    m_body.append(*heading("Landscape"));
    auto srow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    m_styles.add_css_class("linked");
    m_styles.set_hexpand(true);
    Gtk::ToggleButton* first = nullptr;
    for (auto st : kStyles) {
        auto t = Gtk::make_managed<Gtk::ToggleButton>(std::string(core::land_style_name(st)));
        t->set_hexpand(true);
        t->set_tooltip_text(st == core::LandStyle::Rolling ? "Hills and downs: plain fractal noise"
                            : st == core::LandStyle::Ridged ? "Sharp crests and smooth valleys: the ridged multifractal"
                                                            : "Mesas and cliffs under another sun");
        if (first) t->set_group(*first); else first = t;
        t->signal_toggled().connect([this, t, st] {
            if (!m_syncing && t->get_active()) core::doc::land_style(m_journal, m_doc, st);
        });
        m_styles.append(*t);
    }
    srow->append(m_styles);
    m_new.set_label("New land");
    m_new.set_tooltip_text("Another world from the same recipe");
    m_new.signal_clicked().connect([this] {
        const auto t = static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        core::doc::land_seed(m_journal, m_doc, (t ^ (t >> 13)) % 100000 + 1);
    });
    srow->append(m_new);
    m_body.append(*srow);

    m_body.append(*slider("Roughness", "rough", 0, 100, 1, 100, "How much the small scales count: smooth downs to craggy rock"));
    m_body.append(*slider("Mountains", "relief", 0.3, 3, 0.05, 1, "How high the land rises"));
    m_body.append(*slider("Water", "water", 0, 90, 1, 100, "The level of the lakes and the sea"));
    m_body.append(*slider("Snow line", "snow", 0, 100, 1, 100, "Where the snow starts (right: none)"));
    m_body.append(*slider("Haze", "haze", 0, 100, 1, 100, "The air between you and the far hills"));

    m_body.append(*Gtk::make_managed<Gtk::Separator>());
    m_body.append(*heading("Light and camera"));
    m_body.append(*slider("Sun direction", "sun_az", 0, 359, 1, 1, "Where the sun stands: 0 north, 90 east"));
    m_body.append(*slider("Sun height", "sun_el", -5, 89, 1, 1, "Low sun: long shadows and golden haze"));
    m_body.append(*slider("Turn", "heading", -180, 180, 1, 1, "Which way the camera looks (drag walks, the wheel climbs)"));
    m_body.append(*slider("Look", "pitch", -60, 40, 1, 1, "Look down at the land or up at the sky"));

    m_photo_box.append(*Gtk::make_managed<Gtk::Separator>());
    m_photo_box.append(*heading("The photo as a reference"));
    m_photo_box.append(*slider("Follow it", "follow", 0, 100, 1, 100,
                               "How closely the mountains in front of Home follow the photo's skyline"));
    auto crow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto clab = Gtk::make_managed<Gtk::Label>("Its colours");
    clab->set_xalign(0.0f);
    clab->set_hexpand(true);
    crow->append(*clab);
    m_colours.set_valign(Gtk::Align::CENTER);
    m_colours.set_tooltip_text("Sky, haze, rock and grass from the photo's own light");
    m_colours.property_active().signal_changed().connect([this] {
        if (!m_syncing) core::doc::land_photo_colours(m_journal, m_doc, m_colours.get_active());
    });
    crow->append(m_colours);
    m_photo_box.append(*crow);
    m_body.append(m_photo_box);

    m_hint.set_wrap(true);
    m_hint.set_max_width_chars(40);
    m_hint.set_xalign(0.0f);
    m_hint.add_css_class("dim-label");
    m_body.append(m_hint);

    set_child(m_body);
    signal_show().connect([this] { refresh(!m_doc.view().trap.photo.empty()); });
}

LandPanel::~LandPanel() { registry::remove(this); }

void LandPanel::refresh(bool have_photo) {
    const core::View v = m_doc.view();
    m_syncing = true;
    int i = 0;
    for (auto* c = m_styles.get_first_child(); c; c = c->get_next_sibling(), ++i)
        if (auto* t = dynamic_cast<Gtk::ToggleButton*>(c)) t->set_active(kStyles[i] == v.land.style);
    for (auto& s : m_sliders) {
        const double want = field(v.land, s.key) * s.scale_by;
        if (std::fabs(s.scale->get_value() - want) > 1e-9) s.scale->set_value(want);
    }
    m_colours.set_active(v.land.photo_colours);
    m_syncing = false;
    m_photo_box.set_visible(have_photo);
    m_hint.set_text(have_photo
        ? "The photo is a reference: its skyline becomes the mountains ahead of Home and its light "
          "colours the world. The fractal invents everything else. Drag to walk, scroll to climb."
        : "Fractal terrain: noise at finer and finer scales, the way real mountains are rough. Drag to "
          "walk, scroll to climb. Open a photo (Ctrl+Shift+O) to shape the land and its colours.");
}

}  // namespace benoit
