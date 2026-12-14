#pragma once
// SpacePanel -- s017: the space scene's controls, in a popover off a header
// button that shows only while the family is Space.
//
//   * New scene draws another nebula from the same recipe (seed).
//   * The gas: how much, how stirred; the dust lanes; the field stars.
//   * The light: the young stars' brightness, the exposure (glow).
//   * Colours: a scheme (Natural, Hubble, Ember, Ice, Rose, Emerald, Mono,
//     the palette, or Custom with a colour per gas); star spikes on / off.
// Every control is a core::doc verb (the one door), so each change is a step.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/colordialog.h>
#include <gtkmm/colordialogbutton.h>
#include <gtkmm/popover.h>
#include <gtkmm/switch.h>

#include <string>
#include <vector>

namespace benoit {

class SpacePanel : public Gtk::Popover {
public:
    SpacePanel(core::Document& doc, core::DocJournal& journal);
    ~SpacePanel() override;
    void refresh();

private:
    struct Slider { std::string key; widgets::Scale* scale; };
    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_syncing = false;
    widgets::Box      m_body;
    widgets::Button   m_new;
    widgets::DropDown m_scheme;
    widgets::Box      m_custom;
    Glib::RefPtr<Gtk::ColorDialog> m_dialog;
    Gtk::ColorDialogButton m_gas[3];
    Gtk::Switch       m_spikes;
    std::vector<Slider> m_sliders;
    widgets::Label    m_hint;
    Gtk::Box* slider(const char* label, const std::string& key, const char* tip);
};

}  // namespace benoit
