#include "FlightPanel.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/separator.h>

#include <cmath>
#include <format>

namespace benoit {

namespace {
Gtk::Box* row_with(const char* text, Gtk::Widget& w, bool stretch = false) {
    auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto lab = Gtk::make_managed<Gtk::Label>(text);
    lab->set_xalign(0.0f);
    lab->set_hexpand(!stretch);
    if (stretch) { lab->set_width_chars(7); w.set_hexpand(true); }
    w.set_valign(Gtk::Align::CENTER);
    row->append(*lab);
    row->append(w);
    return row;
}
std::string clock(double s) {
    const int t = static_cast<int>(std::lround(std::max(s, 0.0)));
    return std::format("{}:{:02}", t / 60, t % 60);
}
std::string mag(double span) {
    const double m = 3.0 / span;
    return m < 1e4 ? std::format("×{:.3g}", m) : std::format("×{:.2e}", m);
}
// Speed: a log slider over [kMinFlightSpeed, kMaxFlightSpeed].
double speed_to_slider(double s) { return std::log(s / core::kMinFlightSpeed) / std::log(core::kMaxFlightSpeed / core::kMinFlightSpeed); }
double slider_to_speed(double t) { return core::kMinFlightSpeed * std::pow(core::kMaxFlightSpeed / core::kMinFlightSpeed, t); }
Gtk::Button* icon_button(const char* icon, const char* tip) {
    auto b = Gtk::make_managed<Gtk::Button>();
    b->set_icon_name(icon);
    b->set_tooltip_text(tip);
    b->add_css_class("flat");
    return b;
}
}  // namespace

FlightPanel::FlightPanel(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_body("shell.flight.body", Gtk::Orientation::VERTICAL, 8),
      m_play("shell.flight.play"), m_surprise("shell.flight.surprise"),
      m_add("shell.flight.add"), m_clear("shell.flight.clear"), m_export("shell.flight.export"),
      m_time("shell.flight.time"), m_empty("shell.flight.empty"), m_speed("shell.flight.speed") {
    set_name("shell.flight");
    registry::add("shell.flight", this);
    m_body.set_margin(6);
    m_body.set_size_request(330, -1);

    auto title = Gtk::make_managed<Gtk::Label>("Flight");
    title->set_xalign(0.0f);
    title->add_css_class("heading");
    m_body.append(*title);

    auto prow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    m_play.add_css_class("suggested-action");
    m_play.set_tooltip_text("Fly the track  (Space). With no keys, a random tour of the edge.");
    m_play.signal_clicked().connect([this] { if (m_on_play) m_on_play(); });
    m_surprise.set_label("Surprise me");
    m_surprise.set_tooltip_text("A new random tour: dives to the edge of the set and pull-backs, looping home");
    m_surprise.signal_clicked().connect([this] { if (m_on_surprise) m_on_surprise(); });
    m_time.set_hexpand(true);
    m_time.set_xalign(1.0f);
    m_time.add_css_class("numeric");
    prow->append(m_play);
    prow->append(m_surprise);
    prow->append(m_time);
    m_body.append(*prow);

    m_body.append(*Gtk::make_managed<Gtk::Separator>(Gtk::Orientation::HORIZONTAL));
    auto keys = Gtk::make_managed<Gtk::Label>("Keys");
    keys->set_xalign(0.0f);
    m_body.append(*keys);
    m_list.set_selection_mode(Gtk::SelectionMode::NONE);
    m_list.add_css_class("boxed-list");
    auto scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    scroll->set_max_content_height(220);
    scroll->set_propagate_natural_height(true);
    scroll->set_child(m_list);
    m_body.append(*scroll);
    m_empty.set_text("None yet: Play makes a random tour, or add views by hand.");
    m_empty.set_wrap(true);
    m_empty.set_xalign(0.0f);
    m_empty.add_css_class("dim-label");
    m_body.append(m_empty);

    auto krow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 0);
    krow->add_css_class("linked");
    m_add.set_label("Add this view  (K)");
    m_add.set_hexpand(true);
    m_add.signal_clicked().connect([this] { core::doc::track_add_key(m_journal, m_doc); });
    m_clear.set_label("Clear");
    m_clear.signal_clicked().connect([this] { core::doc::track_clear(m_journal, m_doc); });
    krow->append(m_add);
    krow->append(m_clear);
    m_body.append(*krow);

    m_speed.set_range(0.0, 1.0);
    m_speed.set_increments(0.01, 0.1);
    m_speed.set_draw_value(false);
    m_speed.set_size_request(160, -1);
    m_speed.set_tooltip_text("How fast the camera flies");
    m_speed.signal_value_changed().connect([this] {
        if (!m_syncing) core::doc::track_speed(m_journal, m_doc, slider_to_speed(m_speed.get_value()));
    });
    m_body.append(*row_with("Speed", m_speed, true));
    m_loop.set_tooltip_text("From the last key back to the first, round and round");
    m_loop.property_active().signal_changed().connect([this] {
        if (!m_syncing) core::doc::track_loop(m_journal, m_doc, m_loop.get_active());
    });
    m_body.append(*row_with("Loop", m_loop));
    m_show.set_active(true);
    m_show.property_active().signal_changed().connect([this] {
        if (!m_syncing && m_on_show_keys) m_on_show_keys(m_show.get_active());
    });
    m_body.append(*row_with("Show the keys on the canvas", m_show));

    m_export.set_label("Export the flight…");
    m_export.set_tooltip_text("A video (MP4, with ffmpeg) or a folder of frames");
    m_export.signal_clicked().connect([this] { if (m_on_export) m_on_export(); });
    m_body.append(m_export);

    set_child(m_body);
}

FlightPanel::~FlightPanel() { registry::remove(this); }

void FlightPanel::rebuild_rows() {
    while (auto* c = m_list.get_first_child()) m_list.remove(*c);
    const auto& keys = m_doc.view().track.keys;
    m_rows_for = keys;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const auto& k = keys[i];
        auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 4);
        row->set_margin_start(6);
        // s016: over the land a key is a place, a height and a way of looking.
        const bool land = m_doc.view().family == core::Family::Landscape;
        auto lab = Gtk::make_managed<Gtk::Label>(
            land ? std::format("{}   {:.0f} m up, facing {:.0f}°", i + 1, k.span * 1000, k.heading)
                 : std::format("{}   {}", i + 1, mag(k.span)));
        lab->set_xalign(0.0f);
        lab->set_hexpand(true);
        lab->set_tooltip_text(land ? std::format("{:.2f} km east, {:.2f} km north, looking {:+.0f}°", k.cx, k.cy, k.pitch)
                                   : std::format("centre {:.6g} {} {:.6g}i", k.cx, k.cy < 0 ? "−" : "+", std::fabs(k.cy)));
        row->append(*lab);
        auto go = icon_button("find-location-symbolic", "Go there");
        auto set = icon_button("document-save-symbolic", "Set this key to the view now");
        auto up = icon_button("go-up-symbolic", "Earlier in the flight");
        auto rm = icon_button("list-remove-symbolic", "Remove this key");
        go->signal_clicked().connect([this, i] { core::doc::track_go_to(m_journal, m_doc, i); });
        set->signal_clicked().connect([this, i] { core::doc::track_replace_key(m_journal, m_doc, i); });
        up->signal_clicked().connect([this, i] { core::doc::track_move_key(m_journal, m_doc, i, -1); });
        rm->signal_clicked().connect([this, i] { core::doc::track_remove_key(m_journal, m_doc, i); });
        up->set_sensitive(i > 0);
        for (auto* b : {go, set, up, rm}) row->append(*b);
        m_list.append(*row);
    }
}

void FlightPanel::refresh(bool flying, double t, bool show_keys) {
    const core::View v = m_doc.view();
    if (v.track.keys != m_rows_for) rebuild_rows();
    m_syncing = true;
    m_speed.set_value(speed_to_slider(v.track.speed));
    m_loop.set_active(v.track.loop);
    m_show.set_active(show_keys);
    m_syncing = false;
    const bool have = v.track.keys.size() >= 2;
    m_list.set_visible(!v.track.keys.empty());
    m_empty.set_visible(v.track.keys.empty());
    m_clear.set_sensitive(!v.track.keys.empty() && !flying);
    m_add.set_sensitive(!flying);
    m_list.set_sensitive(!flying);
    m_export.set_sensitive(have && !flying);
    m_play.set_label(flying ? "Stop" : "Play");
    const double T = core::track_seconds(v);
    m_time.set_text(!have ? std::string()
                    : flying ? clock(v.track.loop ? std::fmod(t, T) : t) + " / " + clock(T) : clock(T));
}

}  // namespace benoit
