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

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace benoit {

class LandPanel : public Gtk::Popover {
public:
    LandPanel(core::Document& doc, core::DocJournal& journal);
    ~LandPanel() override;
    void refresh(bool have_photo, int selected_figure = -1);
    // s014: the kind Shift+click places; the selection changes from here
    // (Remove) go back to the canvas.
    core::FigureKind figure_kind() const;
    void set_on_select(std::function<void(int)> f) { m_on_select = std::move(f); }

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
    // s014: people
    widgets::DropDown m_kind;
    widgets::Scale    m_fig_size;
    widgets::Label    m_fig_text;
    widgets::Button   m_fig_mirror, m_fig_remove, m_fig_clear;
    int               m_sel = -1;
    std::function<void(int)> m_on_select;
    Gtk::Box* slider(const char* label, const std::string& key, double lo, double hi, double step,
                     double scale_by, const char* tip);
};

}  // namespace benoit
