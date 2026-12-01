#include "LandPanel.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/separator.h>
#include <gtkmm/togglebutton.h>

#include <gtkmm/stringlist.h>

#include <chrono>
#include <cmath>
#include <format>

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
    if (k == "erosion") return L.erosion;
    if (k == "rivers") return L.rivers;
    if (k == "clouds") return L.clouds;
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
      m_hint("shell.land.hint"),
      m_kind("shell.land.kind"), m_fig_size("shell.land.fig_size"), m_fig_text("shell.land.fig_text"),
      m_fig_mirror("shell.land.fig_mirror"), m_fig_remove("shell.land.fig_remove"),
      m_fig_clear("shell.land.fig_clear") {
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
    m_body.append(*slider("Erosion", "erosion", 0, 100, 1, 100,
                          "How long the rain has worn the land: gullies down the slopes, soil laid in the valleys"));
    m_body.append(*slider("Rivers", "rivers", 0, 100, 1, 100,
                          "Rain gathered downhill into streams and lakes; falls where they drop over steps (right: smaller streams too)"));
    m_body.append(*slider("Haze", "haze", 0, 100, 1, 100, "The air between you and the far hills"));

    m_body.append(*Gtk::make_managed<Gtk::Separator>());
    m_body.append(*heading("Light and camera"));
    m_body.append(*slider("Sun direction", "sun_az", 0, 359, 1, 1, "Where the sun stands: 0 north, 90 east"));
    m_body.append(*slider("Sun height", "sun_el", -5, 89, 1, 1, "Low sun: long shadows and golden haze"));
    m_body.append(*slider("Clouds", "clouds", 0, 100, 1, 100, "Fair-weather cumulus among the peaks, and their shadows on the land"));
    m_body.append(*slider("Turn", "heading", -180, 180, 1, 1, "Which way the camera looks (drag walks, the wheel climbs)"));
    m_body.append(*slider("Look", "pitch", -60, 40, 1, 1, "Look down at the land or up at the sky"));

    // s014: people.
    m_body.append(*Gtk::make_managed<Gtk::Separator>());
    m_body.append(*heading("People"));
    auto krow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto klab = Gtk::make_managed<Gtk::Label>("Shift+click adds");
    klab->set_xalign(0.0f);
    krow->append(*klab);
    m_kind.set_model(Gtk::StringList::create({"The photo's person", "Standing", "Walking", "Traveller"}));
    m_kind.set_selected(3);
    m_kind.set_hexpand(true);
    m_kind.set_tooltip_text("What Shift+click on the land puts there");
    krow->append(m_kind);
    m_body.append(*krow);
    auto zrow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto zlab = Gtk::make_managed<Gtk::Label>("Size");
    zlab->set_xalign(0.0f);
    zlab->set_width_chars(11);
    zrow->append(*zlab);
    m_fig_size.set_range(std::log10(core::kMinFigure * 1000), std::log10(core::kMaxFigure * 1000));
    m_fig_size.set_increments(0.01, 0.1);
    m_fig_size.set_draw_value(false);
    m_fig_size.set_hexpand(true);
    m_fig_size.set_tooltip_text("The selected figure's height: life size to giant");
    m_fig_size.signal_value_changed().connect([this] {
        const double size = std::pow(10.0, m_fig_size.get_value()) / 1000.0;
        m_fig_text.set_text(std::format("{:.0f} m", size * 1000));
        if (!m_syncing && m_sel >= 0) core::doc::figure_size(m_journal, m_doc, static_cast<std::size_t>(m_sel), size);
    });
    zrow->append(m_fig_size);
    m_fig_text.set_width_chars(6);
    zrow->append(m_fig_text);
    m_body.append(*zrow);
    auto brow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    m_fig_mirror.set_label("Mirror");
    m_fig_mirror.signal_clicked().connect([this] {
        if (m_sel >= 0) core::doc::figure_flip(m_journal, m_doc, static_cast<std::size_t>(m_sel));
    });
    m_fig_remove.set_label("Remove");
    m_fig_remove.signal_clicked().connect([this] {
        if (m_sel >= 0 && core::doc::figure_remove(m_journal, m_doc, static_cast<std::size_t>(m_sel)) && m_on_select)
            m_on_select(-1);
    });
    m_fig_clear.set_label("Remove all");
    m_fig_clear.signal_clicked().connect([this] {
        if (core::doc::figures_clear(m_journal, m_doc) && m_on_select) m_on_select(-1);
    });
    for (auto* b : {&m_fig_mirror, &m_fig_remove, &m_fig_clear}) { b->set_hexpand(true); brow->append(*b); }
    m_body.append(*brow);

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

    // s014: taller than a small window now -- it scrolls rather than not showing.
    auto scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    scroll->set_propagate_natural_height(true);
    scroll->set_max_content_height(520);
    scroll->set_child(m_body);
    set_child(*scroll);
    signal_show().connect([this] { refresh(!m_doc.view().trap.photo.empty(), m_sel); });
}

LandPanel::~LandPanel() { registry::remove(this); }

core::FigureKind LandPanel::figure_kind() const {
    switch (m_kind.get_selected()) {
    case 0: return core::FigureKind::Photo;
    case 1: return core::FigureKind::Standing;
    case 2: return core::FigureKind::Walking;
    default: return core::FigureKind::Traveller;
    }
}

void LandPanel::refresh(bool have_photo, int selected_figure) {
    const core::View v = m_doc.view();
    m_syncing = true;
    m_sel = selected_figure >= 0 && static_cast<std::size_t>(selected_figure) < v.land.figures.size() ? selected_figure : -1;
    if (m_sel >= 0) {
        const double size = v.land.figures[static_cast<std::size_t>(m_sel)].size;
        m_fig_size.set_value(std::log10(size * 1000));
        m_fig_text.set_text(std::format("{:.0f} m", size * 1000));
    } else {
        m_fig_text.set_text(v.land.figures.empty() ? "" : "pick one");
    }
    m_fig_size.set_sensitive(m_sel >= 0);
    m_fig_mirror.set_sensitive(m_sel >= 0);
    m_fig_remove.set_sensitive(m_sel >= 0);
    m_fig_clear.set_sensitive(!v.land.figures.empty());
    if (!have_photo && m_kind.get_selected() == 0) m_kind.set_selected(3);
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
          "colours the world, and its person can stand in it, rebuilt by the fractal decode. Drag to "
          "walk, scroll to climb; Shift+click to place a figure, drag it to move it, right-click to remove it."
        : "Fractal terrain: noise at finer and finer scales, the way real mountains are rough. Drag to "
          "walk, scroll to climb; Shift+click to place a figure. Open a photo (Ctrl+Shift+O) to shape "
          "the land, colour it and bring its person in.");
}

}  // namespace benoit
