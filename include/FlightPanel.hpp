#pragma once
// FlightPanel -- s010: the flight, in a popover off a header button. Play
// (Space) flies the track; with no keys it first makes a random tour of the
// set's edge (Scott: random by default, keys by hand if you want them).
// "Surprise me" makes a new one. The keys by hand: Add this view (K), and per
// key go there / set it to this view / move up / remove. Speed and Loop.
// Every key change is a core::doc verb (a step); playing is not.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/listbox.h>
#include <gtkmm/popover.h>
#include <gtkmm/switch.h>

#include <functional>

namespace benoit {

class FlightPanel : public Gtk::Popover {
public:
    FlightPanel(core::Document& doc, core::DocJournal& journal);
    ~FlightPanel() override;
    void refresh(bool flying, double t, bool show_keys);
    void set_on_play(std::function<void()> f)       { m_on_play = std::move(f); }
    void set_on_surprise(std::function<void()> f)   { m_on_surprise = std::move(f); }
    void set_on_export(std::function<void()> f)     { m_on_export = std::move(f); }
    void set_on_show_keys(std::function<void(bool)> f) { m_on_show_keys = std::move(f); }

private:
    void rebuild_rows();
    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_syncing = false;
    widgets::Box      m_body;
    widgets::Button   m_play, m_surprise, m_add, m_clear, m_export;
    widgets::Label    m_time;
    Gtk::ListBox      m_list;
    widgets::Label    m_empty;
    widgets::Scale    m_speed;
    Gtk::Switch       m_loop, m_show;
    std::vector<core::Key> m_rows_for;   // the keys the rows were built for
    std::function<void()> m_on_play, m_on_surprise, m_on_export;
    std::function<void(bool)> m_on_show_keys;
};

}  // namespace benoit
