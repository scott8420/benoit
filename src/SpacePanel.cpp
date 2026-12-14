#include "SpacePanel.hpp"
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
double field(const core::Space& S, const std::string& k) {
    if (k == "gas") return S.gas;
    if (k == "dust") return S.dust;
    if (k == "stars") return S.stars;
    if (k == "swirl") return S.swirl;
    if (k == "glow") return S.glow;
    if (k == "core") return S.core;
    return 0;
}
constexpr core::SpaceColours kColours[] = {core::SpaceColours::Natural, core::SpaceColours::Hubble,
                                           core::SpaceColours::Palette};
}  // namespace

Gtk::Box* SpacePanel::slider(const char* label, const std::string& key, const char* tip) {
    auto* s = Gtk::make_managed<widgets::Scale>("shell.space." + key);
    s->set_range(0, 100);
    s->set_increments(1, 5);
    s->set_draw_value(false);
    s->set_hexpand(true);
    s->set_tooltip_text(tip);
    s->signal_value_changed().connect([this, s, key] {
        if (!m_syncing) core::doc::space_set(m_journal, m_doc, key, s->get_value() / 100.0);
    });
    m_sliders.push_back({key, s});
    auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto lab = Gtk::make_managed<Gtk::Label>(label);
    lab->set_xalign(0.0f);
    lab->set_width_chars(11);
    row->append(*lab);
    row->append(*s);
    return row;
}

SpacePanel::SpacePanel(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_body("shell.space.body", Gtk::Orientation::VERTICAL, 6),
      m_new("shell.space.new"),
      m_colours("shell.space.colours", Gtk::Orientation::HORIZONTAL, 0),
      m_hint("shell.space.hint") {
    set_name("shell.space");
    registry::add("shell.space", this);
    m_body.set_margin(6);
    m_body.set_size_request(320, -1);

    auto top = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto* h = heading("Nebula");
    h->set_hexpand(true);
    top->append(*h);
    m_new.set_label("New scene");
    m_new.set_tooltip_text("Another nebula from the same recipe");
    m_new.signal_clicked().connect([this] {
        const auto t = static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        core::doc::space_seed(m_journal, m_doc, (t ^ (t >> 13)) % 100000 + 1);
    });
    top->append(m_new);
    m_body.append(*top);

    m_body.append(*slider("Gas", "gas", "How much glowing gas, and how far the cloud spreads"));
    m_body.append(*slider("Swirl", "swirl", "How strongly the gas is stirred: calm billows to twisted streamers"));
    m_body.append(*slider("Dust", "dust", "Dark lanes of cold dust in front of the glow"));
    m_body.append(*slider("Stars", "stars", "How many stars are scattered through the field"));

    m_body.append(*Gtk::make_managed<Gtk::Separator>());
    m_body.append(*heading("Light"));
    m_body.append(*slider("Young stars", "core", "The hot young stars at the heart: how bright, how far their light reaches"));
    m_body.append(*slider("Glow", "glow", "The exposure: faint and moody to blazing"));

    auto crow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    m_colours.add_css_class("linked");
    m_colours.set_hexpand(true);
    Gtk::ToggleButton* first = nullptr;
    for (auto c : kColours) {
        auto t = Gtk::make_managed<Gtk::ToggleButton>(std::string(core::space_colours_name(c)));
        t->set_hexpand(true);
        t->set_tooltip_text(c == core::SpaceColours::Natural ? "As the eye would see it: hydrogen red, oxygen teal"
                            : c == core::SpaceColours::Hubble ? "The Hubble palette: sulphur red, hydrogen gold, oxygen blue"
                                                              : "The gas's brightness through the palette (pick one in the header)");
        if (first) t->set_group(*first); else first = t;
        t->signal_toggled().connect([this, t, c] {
            if (!m_syncing && t->get_active()) core::doc::space_colours(m_journal, m_doc, c);
        });
        m_colours.append(*t);
    }
    crow->append(m_colours);
    m_body.append(*crow);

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
    m_hint.set_text("An emission nebula: young stars light a cloud of hydrogen, which glows red, and oxygen "
                    "near them glows teal; dust in front makes the dark lanes. Drag to pan, scroll to zoom: "
                    "the gas has detail all the way down. Space flies a tour.");
    m_body.append(m_hint);
    set_child(m_body);
    refresh();
}

SpacePanel::~SpacePanel() { registry::remove(this); }

void SpacePanel::refresh() {
    const core::View v = m_doc.view();
    m_syncing = true;
    int i = 0;
    for (auto* c = m_colours.get_first_child(); c; c = c->get_next_sibling(), ++i)
        if (auto* t = dynamic_cast<Gtk::ToggleButton*>(c)) t->set_active(kColours[i] == v.space.colours);
    for (auto& s : m_sliders) {
        const double want = field(v.space, s.key) * 100.0;
        if (std::fabs(s.scale->get_value() - want) > 1e-9) s.scale->set_value(want);
    }
    m_spikes.set_active(v.space.spikes);
    m_syncing = false;
}

}  // namespace benoit
