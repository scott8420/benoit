#include "SpacePanel.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/separator.h>
#include <gtkmm/stringlist.h>
#include <gtkmm/togglebutton.h>

#include <chrono>
#include <algorithm>
#include <cmath>

namespace benoit {

namespace {
Gtk::Label* heading(const char* text) {
    auto l = Gtk::make_managed<Gtk::Label>(text);
    l->set_xalign(0.0f);
    l->add_css_class("heading");
    return l;
}
double field(const core::Space& S, int sel, const std::string& k) {
    if (k.starts_with("p.")) {   // s020: the chosen planet's
        if (sel < 0 || static_cast<std::size_t>(sel) >= S.planets.size()) return 0;
        const auto& P = S.planets[static_cast<std::size_t>(sel)];
        if (k == "p.size") return std::log10(P.r);
        if (k == "p.atmos") return P.atmos;
        if (k == "p.rings") return P.rings;
        if (k == "p.ring_see") return P.ring_see;
        if (k == "p.detail") return P.detail;
        if (k == "p.moon_angle" || k == "p.moon_dist") {
            double mx = 0, my = 0, mr = 0;
            core::moon_spot(P, mx, my, mr);
            if (k == "p.moon_dist") return std::hypot(mx - P.x, my - P.y) / P.r;
            const double a = std::atan2(my - P.y, mx - P.x) * 180.0 / 3.14159265358979323846;
            return a < 0 ? a + 360 : a;
        }
        return 0;
    }
    if (k == "gas") return S.gas;
    if (k == "dust") return S.dust;
    if (k == "stars") return S.stars;
    if (k == "swirl") return S.swirl;
    if (k == "glow") return S.glow;
    if (k == "core") return S.core;
    if (k == "arms") return S.arms;
    if (k == "sun") return S.sun;
    if (k == "twist") return S.twist;
    if (k == "tilt") return S.tilt;
    if (k == "turn") return S.turn > 180 ? S.turn - 180 : S.turn;   // a disc looks the same turned half round
    return 0;
}
Gdk::RGBA to_rgba(core::Rgb c) {
    Gdk::RGBA r;
    r.set_rgba(c.r / 255.0, c.g / 255.0, c.b / 255.0, 1.0);
    return r;
}
core::Rgb from_rgba(const Gdk::RGBA& r) {
    const auto b = [](double x) { return static_cast<std::uint8_t>(std::lround(std::clamp(x, 0.0, 1.0) * 255)); };
    return {b(r.get_red()), b(r.get_green()), b(r.get_blue())};
}
constexpr core::SpaceKind kKinds[] = {core::SpaceKind::Nebula, core::SpaceKind::Galaxy, core::SpaceKind::Starfield};
constexpr core::PlanetKind kPlanets[] = {core::PlanetKind::Rocky, core::PlanetKind::Ocean, core::PlanetKind::Ice,
                                         core::PlanetKind::Gas};
std::string planet_label(const core::Planet& p, std::size_t i) {
    return std::to_string(i + 1) + ". " + std::string(core::planet_kind_name(p.kind));
}
core::Rgb custom(const core::Space& S, int i) { return i == 0 ? S.custom_ha : i == 1 ? S.custom_o3 : S.custom_s2; }
}  // namespace

void SpacePanel::slider(const std::string& key, double lo, double hi, double step, double scale_by,
                        std::array<const char*, 3> labels, std::array<const char*, 3> tips) {
    auto* s = Gtk::make_managed<widgets::Scale>("shell.space." + key);
    s->set_range(lo, hi);
    s->set_increments(step, step * 5);
    s->set_draw_value(false);
    s->set_hexpand(true);
    s->signal_value_changed().connect([this, s, key, scale_by] {
        if (m_syncing) return;
        const double x = s->get_value() / scale_by;
        if (key.starts_with("p."))   // s020: the chosen planet; size is a log slider
            core::doc::planet_set(m_journal, m_doc, static_cast<std::size_t>(std::max(0, m_sel)), key.substr(2),
                                  key == "p.size" ? std::pow(10.0, x) : x);
        else
            core::doc::space_set(m_journal, m_doc, key, x);
    });
    auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto lab = Gtk::make_managed<Gtk::Label>(labels[0] ? labels[0] : labels[1] ? labels[1] : labels[2]);
    lab->set_xalign(0.0f);
    lab->set_width_chars(11);
    row->append(*lab);
    row->append(*s);
    (key.starts_with("p.") ? m_planet_box : m_body).append(*row);
    m_sliders.push_back({key, s, row, lab, scale_by, {labels[0], labels[1], labels[2]}, {tips[0], tips[1], tips[2]}});
}

SpacePanel::SpacePanel(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_body("shell.space.body", Gtk::Orientation::VERTICAL, 6),
      m_kinds("shell.space.kinds", Gtk::Orientation::HORIZONTAL, 0),
      m_title("shell.space.title"),
      m_new("shell.space.new"),
      m_planet("shell.space.planet"),
      m_add("shell.space.planet_add"),
      m_remove("shell.space.planet_remove"),
      m_planet_box("shell.space.planet_box", Gtk::Orientation::VERTICAL, 6),
      m_pkind("shell.space.planet_kind"),
      m_planet_row("shell.space.planet_row", Gtk::Orientation::HORIZONTAL, 8),
      m_here("shell.space.here"),
      m_scheme("shell.space.scheme"),
      m_custom("shell.space.custom", Gtk::Orientation::HORIZONTAL, 8),
      m_dialog(Gtk::ColorDialog::create()),
      m_gas{Gtk::ColorDialogButton(m_dialog), Gtk::ColorDialogButton(m_dialog), Gtk::ColorDialogButton(m_dialog)},
      m_hint("shell.space.hint") {
    set_name("shell.space");
    registry::add("shell.space", this);
    m_body.set_margin(6);
    m_body.set_size_request(320, -1);

    // s018: what to paint.
    m_kinds.add_css_class("linked");
    Gtk::ToggleButton* first = nullptr;
    for (auto k : kKinds) {
        auto t = Gtk::make_managed<Gtk::ToggleButton>(std::string(core::space_kind_name(k)));
        t->set_hexpand(true);
        t->set_tooltip_text(k == core::SpaceKind::Nebula ? "A glowing cloud of gas lit by young stars, like Orion"
                            : k == core::SpaceKind::Galaxy ? "A spiral galaxy: arms of young stars round an old yellow core"
                                                           : "The Milky Way from inside: a band of stars split by dust");
        if (first) t->set_group(*first); else first = t;
        t->signal_toggled().connect([this, t, k] {
            if (!m_syncing && t->get_active()) core::doc::space_kind(m_journal, m_doc, k);
        });
        m_kinds.append(*t);
    }
    m_body.append(m_kinds);

    auto top = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    m_title.set_xalign(0.0f);
    m_title.add_css_class("heading");
    m_title.set_hexpand(true);
    top->append(m_title);
    m_new.set_label("New scene");
    m_new.set_tooltip_text("Another one from the same recipe");
    m_new.signal_clicked().connect([this] {
        const auto t = static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        core::doc::space_seed(m_journal, m_doc, (t ^ (t >> 13)) % 100000 + 1);
    });
    top->append(m_new);
    m_body.append(*top);

    //            key      range         labels: nebula, galaxy, starfield
    slider("arms", 2, 6, 1, 1, {nullptr, "Arms", nullptr}, {nullptr, "How many spiral arms", nullptr});
    slider("twist", 0, 100, 1, 100, {nullptr, "Twist", nullptr},
           {nullptr, "How tightly the arms wind: open and loose to tightly coiled", nullptr});
    slider("tilt", 0, 100, 1, 100, {nullptr, "Tilt", nullptr},
           {nullptr, "Face on, or tipped towards edge on, where the dust shows as one dark lane", nullptr});
    slider("turn", 0, 180, 1, 1, {nullptr, "Turn", "Angle"},
           {nullptr, "How the galaxy lies on the sky", "Which way the Milky Way's band runs"});
    slider("gas", 0, 100, 1, 100, {"Gas", "Disc", "Milky Way"},
           {"How much glowing gas, and how far the cloud spreads", "How bright the disc and its arms are",
            "How broad and bright the band of the Milky Way is"});
    slider("swirl", 0, 100, 1, 100, {"Swirl", "Ragged", "Swirl"},
           {"How strongly the gas is stirred: calm billows to twisted streamers",
            "Smooth arms, or broken into spurs and feathers", "How the band's star clouds and dust are stirred"});
    slider("dust", 0, 100, 1, 100, {"Dust", "Dust", "Dust"},
           {"Dark lanes of cold dust in front of the glow", "Dust lanes along the arms' inner edges",
            "The dark rift of dust down the band"});
    slider("stars", 0, 100, 1, 100, {"Stars", "Stars", "Stars"},
           {"How many stars are scattered through the field", "How many foreground stars",
            "How many stars (they crowd towards the band)"});
    m_body.append(*Gtk::make_managed<Gtk::Separator>());
    m_body.append(*heading("Light"));
    slider("core", 0, 100, 1, 100, {"Young stars", "Core", nullptr},
           {"The hot young stars at the heart: how bright, how far their light reaches",
            "The bulge of old yellow stars at the centre", nullptr});
    slider("glow", 0, 100, 1, 100, {"Glow", "Glow", "Glow"},
           {"The exposure: faint and moody to blazing", "The exposure: faint and moody to blazing",
            "The exposure: faint and moody to blazing"});

    // s019/s020: planets in front of the sky, as many as eight.
    m_body.append(*Gtk::make_managed<Gtk::Separator>());
    auto prow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto plab = heading("Planets");
    plab->set_width_chars(11);
    prow->append(*plab);
    m_planet.set_model(Gtk::StringList::create({}));
    m_planet.set_hexpand(true);
    m_planet.set_tooltip_text("Which planet the controls below change (or click one in the picture)");
    m_planet.property_selected().signal_changed().connect([this] {
        if (m_syncing) return;
        const auto i = m_planet.get_selected();
        if (i != GTK_INVALID_LIST_POSITION) { m_sel = static_cast<int>(i); refresh(); }
    });
    prow->append(m_planet);
    m_add.set_icon_name("list-add-symbolic");
    m_add.set_tooltip_text("Add a planet in the middle of the view (up to eight)");
    m_add.signal_clicked().connect([this] {
        const int i = core::doc::planet_add(m_journal, m_doc);
        if (i >= 0) select_planet(i);
    });
    prow->append(m_add);
    m_remove.set_icon_name("list-remove-symbolic");
    m_remove.set_tooltip_text("Remove this planet");
    m_remove.signal_clicked().connect([this] {
        if (core::doc::planet_remove(m_journal, m_doc, static_cast<std::size_t>(std::max(0, m_sel))))
            select_planet(std::max(0, m_sel - 1));
    });
    prow->append(m_remove);
    m_body.append(*prow);

    auto krow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto klab = Gtk::make_managed<Gtk::Label>("Kind");
    klab->set_xalign(0.0f);
    klab->set_width_chars(11);
    krow->append(*klab);
    m_pkind.set_model(Gtk::StringList::create({"Rocky", "Ocean", "Ice", "Gas giant"}));
    m_pkind.set_hexpand(true);
    m_pkind.set_tooltip_text("What the planet is made of");
    m_pkind.property_selected().signal_changed().connect([this] {
        const auto i = m_pkind.get_selected();
        if (!m_syncing && i < std::size(kPlanets))
            core::doc::planet_kind(m_journal, m_doc, static_cast<std::size_t>(std::max(0, m_sel)), kPlanets[i]);
    });
    krow->append(m_pkind);
    m_planet_box.append(*krow);
    const auto planet_slider = [this](const std::string& key, double lo, double hi, double step, double by,
                                      const char* label, const char* tip) {
        slider(key, lo, hi, step, by, {label, label, label}, {tip, tip, tip});
        m_sliders.back().planet = true;
    };
    planet_slider("p.size", -4, 0.3, 0.01, 1, "Size", "How big the planet is; bigger ones are nearer and pass in front");
    planet_slider("p.detail", 0, 100, 1, 100, "Detail", "Smooth with broad continents and bands, or rough with many small features");
    planet_slider("p.atmos", 0, 100, 1, 100, "Atmosphere", "Airless, or a glowing rim of air lit by the sun");
    planet_slider("p.rings", 0, 100, 1, 100, "Rings", "None, or broad rings with a gap");
    planet_slider("p.ring_see", 0, 100, 1, 100, "See-through", "Solid rings, or thin ones the planet and stars show through");
    m_ring_see_i = m_sliders.size() - 1;   // shown only while there are rings
    auto mlab = Gtk::make_managed<Gtk::Label>("Moon");
    mlab->set_xalign(0.0f);
    m_planet_row.append(*mlab);
    m_moon.set_tooltip_text("A small moon beside the planet");
    m_moon.set_valign(Gtk::Align::CENTER);
    m_moon.property_active().signal_changed().connect([this] {
        if (!m_syncing) core::doc::planet_moon(m_journal, m_doc, static_cast<std::size_t>(std::max(0, m_sel)), m_moon.get_active());
    });
    m_planet_row.append(m_moon);
    auto gap = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 0);
    gap->set_hexpand(true);
    m_planet_row.append(*gap);
    m_here.set_label("Center planet");
    m_here.set_tooltip_text("Move this planet to the middle of the view and size it to a third of the view");
    m_here.signal_clicked().connect([this] {
        core::doc::planet_here(m_journal, m_doc, static_cast<std::size_t>(std::max(0, m_sel)));
    });
    m_planet_row.append(m_here);
    m_planet_box.append(m_planet_row);
    planet_slider("p.moon_angle", 0, 359, 1, 1, "Moon angle", "Where the moon sits round the planet: 0 right, 90 above, 180 left");
    m_moon_i = m_sliders.size() - 1;
    planet_slider("p.moon_dist", 1.3, 12, 0.05, 1, "Moon distance", "How far the moon is from the planet, in the planet's radii");
    m_body.append(m_planet_box);
    planet_slider("sun", 0, 359, 1, 1, "Sun", "Where the light on every planet comes from: 0 right, 90 above, 180 left");

    m_body.append(*Gtk::make_managed<Gtk::Separator>());
    m_body.append(*heading("Colours"));
    auto crow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto clab = Gtk::make_managed<Gtk::Label>("Scheme");
    clab->set_xalign(0.0f);
    clab->set_width_chars(11);
    crow->append(*clab);
    {
        std::vector<Glib::ustring> names;
        for (auto c : core::space_colour_schemes()) names.emplace_back(std::string(core::space_colours_label(c)));
        m_scheme.set_model(Gtk::StringList::create(names));
    }
    m_scheme.set_hexpand(true);
    m_scheme.set_tooltip_text("The colour each glowing gas is shown in. Natural is roughly what the eye would see; "
                              "Hubble is the Pillars of Creation's mapping; Custom lets you pick all three");
    m_scheme.property_selected().signal_changed().connect([this] {
        const auto& all = core::space_colour_schemes();
        const auto i = m_scheme.get_selected();
        if (!m_syncing && i < all.size()) core::doc::space_colours(m_journal, m_doc, all[i]);
    });
    crow->append(m_scheme);
    m_body.append(*crow);
    static const char* gas_names[] = {"Hydrogen", "Oxygen", "Sulphur"};
    static const char* gas_tips[] = {"Hydrogen-alpha: the whole cloud's glow",
                                     "Oxygen [O III]: the heart, near the young stars",
                                     "Sulphur [S II]: the fringes and filaments"};
    for (int i = 0; i < 3; ++i) {
        auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
        box->set_hexpand(true);
        m_gas[i].set_tooltip_text(gas_tips[i]);
        m_gas[i].property_rgba().signal_changed().connect([this, i] {
            if (!m_syncing) core::doc::space_custom(m_journal, m_doc, i, from_rgba(m_gas[i].get_rgba()));
        });
        auto l = Gtk::make_managed<Gtk::Label>(gas_names[i]);
        l->add_css_class("caption");
        box->append(m_gas[i]);
        box->append(*l);
        m_custom.append(*box);
    }
    m_body.append(m_custom);

    auto srow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto slab = Gtk::make_managed<Gtk::Label>("Star spikes");
    slab->set_xalign(0.0f);
    slab->set_hexpand(true);
    srow->append(*slab);
    m_spikes.set_tooltip_text("The cross a telescope's struts draw on bright stars");
    m_spikes.property_active().signal_changed().connect([this] {
        if (!m_syncing) core::doc::space_spikes(m_journal, m_doc, m_spikes.get_active());
    });
    srow->append(m_spikes);
    m_body.append(*srow);

    m_body.append(*Gtk::make_managed<Gtk::Separator>());
    m_hint.set_wrap(true);
    m_hint.set_max_width_chars(40);
    m_hint.set_xalign(0.0f);
    m_hint.add_css_class("dim-label");
    m_body.append(m_hint);
    // s019: taller than a small window now -- it scrolls rather than not showing.
    auto scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    scroll->set_propagate_natural_height(true);
    scroll->set_max_content_height(560);
    scroll->set_child(m_body);
    set_child(*scroll);
    refresh();
}

SpacePanel::~SpacePanel() { registry::remove(this); }

void SpacePanel::select_planet(int i) {
    m_sel = std::max(0, i);
    refresh();
}

void SpacePanel::refresh() {
    const core::View v = m_doc.view();
    m_syncing = true;
    const auto& all = core::space_colour_schemes();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i] == v.space.colours && m_scheme.get_selected() != i) m_scheme.set_selected(static_cast<guint>(i));
    for (int i = 0; i < 3; ++i)
        if (!(from_rgba(m_gas[i].get_rgba()) == custom(v.space, i))) m_gas[i].set_rgba(to_rgba(custom(v.space, i)));
    m_custom.set_visible(v.space.colours == core::SpaceColours::Custom);
    const int k = static_cast<int>(v.space.kind);
    int i = 0;
    for (auto* c = m_kinds.get_first_child(); c; c = c->get_next_sibling(), ++i)
        if (auto* t = dynamic_cast<Gtk::ToggleButton*>(c)) t->set_active(kKinds[i] == v.space.kind);
    m_title.set_text(std::string(core::space_kind_name(v.space.kind)));
    // s020: the planet list, and the chosen one's controls.
    const auto& ps = v.space.planets;
    const bool any = !ps.empty();
    m_sel = any ? std::clamp(m_sel, 0, static_cast<int>(ps.size()) - 1) : 0;
    {
        auto list = std::dynamic_pointer_cast<Gtk::StringList>(m_planet.get_model());
        std::vector<Glib::ustring> want;
        for (std::size_t p = 0; p < ps.size(); ++p) want.emplace_back(planet_label(ps[p], p));
        bool same = list && list->get_n_items() == want.size();
        for (std::size_t p = 0; same && p < want.size(); ++p) same = list->get_string(static_cast<guint>(p)) == want[p];
        if (list && !same) list->splice(0, list->get_n_items(), want);
        if (any && m_planet.get_selected() != static_cast<guint>(m_sel)) m_planet.set_selected(static_cast<guint>(m_sel));
    }
    m_planet.set_sensitive(any);
    m_add.set_sensitive(ps.size() < core::kMaxPlanets);
    m_remove.set_sensitive(any);
    m_planet_box.set_visible(any);
    if (any) {
        const auto& P = ps[static_cast<std::size_t>(m_sel)];
        for (std::size_t p = 0; p < std::size(kPlanets); ++p)
            if (kPlanets[p] == P.kind && m_pkind.get_selected() != p) m_pkind.set_selected(static_cast<guint>(p));
        m_moon.set_active(P.moon);
    }
    for (auto& s : m_sliders) {
        const double want = field(v.space, m_sel, s.key) * s.scale_by;
        if (std::fabs(s.scale->get_value() - want) > 1e-9) s.scale->set_value(want);
        s.row->set_visible(s.labels[k] != nullptr && (!s.planet || any));
        if (s.labels[k]) { s.label->set_text(s.labels[k]); s.scale->set_tooltip_text(s.tips[k]); }
    }
    if (any && ps[static_cast<std::size_t>(m_sel)].rings <= 0) m_sliders[m_ring_see_i].row->set_visible(false);
    if (any && !ps[static_cast<std::size_t>(m_sel)].moon) {   // the moon's place shows only with a moon
        m_sliders[m_moon_i].row->set_visible(false);
        m_sliders[m_moon_i + 1].row->set_visible(false);
    }
    static const char* hints[] = {
        "An emission nebula: young stars light a cloud of hydrogen, which glows red, and oxygen near them "
        "glows teal; dust in front makes the dark lanes. Drag to pan, scroll to zoom: the gas has detail "
        "all the way down. Space flies a tour.",
        "A spiral galaxy: its arms are density waves, logarithmic spirals where gas piles up and new stars "
        "form, blue with pink knots of glowing hydrogen; the core is old yellow stars. Zoom in and its own "
        "stars come out.",
        "The Milky Way from inside: the band is the disc of our own galaxy seen edge on, the light of "
        "billions of stars too faint to see one by one, split by the Great Rift of dust. The smudges "
        "are other galaxies."};
    m_hint.set_text(std::string(hints[k]) + (any ? " Drag a planet, or its moon, to move it." : " + adds a planet."));
    m_spikes.set_active(v.space.spikes);
    m_syncing = false;
}

}  // namespace benoit
