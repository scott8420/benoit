#pragma once
// LandPanel -- s013: the landscape's controls, in a popover off a header
// button that shows only while the family is Landscape.
//
//   * Style: Rolling / Ridged / Alien; New land draws another world (seed).
//   * The land: roughness (how much the small scales count -- the fractal
//     dimension), mountain height, water level, snow line, haze.
//   * The light: the sun's direction and height.
//   * The camera: turn and look up / down (drag walks, the wheel climbs).
//   * The photo, when there is one: how closely the land follows its skyline,
//     and whether its colours paint the world.
// Every control is a core::doc verb (the one door), so each change is a step.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/popover.h>
#include <gtkmm/switch.h>

#include <memory>
#include <string>
#include <vector>

namespace benoit {

class LandPanel : public Gtk::Popover {
public:
    LandPanel(core::Document& doc, core::DocJournal& journal);
    ~LandPanel() override;
    void refresh(bool have_photo);

private:
    struct Slider { std::string key; widgets::Scale* scale; double scale_by; };
    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_syncing = false;
    widgets::Box      m_body;
    widgets::Box      m_styles;
    widgets::Button   m_new;
    std::vector<Slider> m_sliders;
    widgets::Box      m_photo_box;
    Gtk::Switch       m_colours;
    widgets::Label    m_hint;
    Gtk::Box* slider(const char* label, const std::string& key, double lo, double hi, double step,
                     double scale_by, const char* tip);
};

}  // namespace benoit
