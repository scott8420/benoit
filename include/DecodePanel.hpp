#pragma once
// DecodePanel -- s007: the fractal decode's controls, in a popover off a
// header button that shows only while the family is Fractal decode.
//
//   * Detail: the range block size (Fine 4, Medium 8, Coarse 16 px at the
//     encode size). Smaller blocks keep the likeness; bigger ones invent more.
//   * Steps: how many times the maps are applied to the grey start. 0 shows
//     the grey; by about 8 the photo has emerged; more changes nothing --
//     that is the fixed point.
// Both are core::doc verbs (the one door), so each change is a step.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/popover.h>

namespace benoit {

class DecodePanel : public Gtk::Popover {
public:
    DecodePanel(core::Document& doc, core::DocJournal& journal);
    ~DecodePanel() override;
    void refresh(bool have_photo);

private:
    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_painting = false;
    widgets::Box      m_body;
    widgets::Box      m_blocks;
    widgets::Scale    m_steps;
    widgets::Label    m_steps_text;
    widgets::Label    m_hint;
};

}  // namespace benoit
