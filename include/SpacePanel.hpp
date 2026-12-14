#pragma once
// SpacePanel -- s017: the space scene's controls, in a popover off a header
// button that shows only while the family is Space.
//
//   * s018: what to paint: a Nebula, a Galaxy or a Starfield.
//   * New scene draws another from the same recipe (seed).
//   * The gas: how much, how stirred; the dust lanes; the field stars.
//   * The light: the young stars' brightness, the exposure (glow).
//   * s019/s020: planets in front (rocky, ocean, ice, gas giant), up to
//     eight: pick one, Add, Remove; its kind, size, atmosphere, rings, a
//     moon, Center planet; one sun for all. Drag a planet on the canvas to
//     move it (ExplorerView); grabbing one selects it here.
//   * Colours: a scheme (Natural, Hubble, Ember, Ice, Rose, Emerald, Mono,
//     the palette, or Custom with a colour per gas); star spikes on / off.
// Every control is a core::doc verb (the one door), so each change is a step.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/colordialog.h>
#include <gtkmm/colordialogbutton.h>
#include <gtkmm/popover.h>
#include <gtkmm/switch.h>

#include <array>
#include <string>
#include <vector>

namespace benoit {

class SpacePanel : public Gtk::Popover {
public:
    SpacePanel(core::Document& doc, core::DocJournal& journal);
    ~SpacePanel() override;
    void refresh();
    // s020: show planet i's controls (a planet grabbed on the canvas).
    void select_planet(int i);

private:
    // A slider shows for the kinds it has a label for (nebula, galaxy,
    // starfield; nullptr = hidden there), its label and tip changing with it.
    struct Slider {
        std::string key;
        widgets::Scale* scale;
        Gtk::Box* row;
        Gtk::Label* label;
        double scale_by;
        const char* labels[3];
        const char* tips[3];
        bool planet = false;   // s019: only while there is a planet
    };
    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_syncing = false;
    widgets::Box      m_body;
    widgets::Box      m_kinds;
    widgets::Label    m_title;
    widgets::Button   m_new;
    widgets::DropDown m_planet;        // s020: which planet
    widgets::Button   m_add;
    widgets::Button   m_remove;
    widgets::Box      m_planet_box;    // the chosen planet's controls
    widgets::DropDown m_pkind;
    widgets::Box      m_planet_row;
    int               m_sel = 0;
    std::size_t       m_ring_see_i = 0;
    std::size_t       m_moon_i = 0;   // moon angle, then moon distance
    Gtk::Switch       m_moon;
    widgets::Button   m_here;
    widgets::DropDown m_scheme;
    widgets::Box      m_custom;
    Glib::RefPtr<Gtk::ColorDialog> m_dialog;
    Gtk::ColorDialogButton m_gas[3];
    Gtk::Switch       m_spikes;
    std::vector<Slider> m_sliders;
    widgets::Label    m_hint;
    void slider(const std::string& key, double lo, double hi, double step, double scale_by,
                std::array<const char*, 3> labels, std::array<const char*, 3> tips);
};

}  // namespace benoit
