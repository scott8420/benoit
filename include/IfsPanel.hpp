#pragma once
// IfsPanel -- s006: the IFS family's controls, in a popover off a header
// button that shows only while the family is IFS. Every control is a
// core::doc verb (the one door), so each is a step.
//
//   * the built-in maps (Fern, Tree, Sierpinski, Quarters) -- each replaces
//     the maps, keeping the frame;
//   * colour from the photo, or by map (the palette, "flame" style);
//   * how many maps, and what the collage theorem asks of them.
// s006 ship 2 adds the collage editor on the canvas itself.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/popover.h>
#include <gtkmm/switch.h>

#include <functional>
#include <string>

namespace benoit {

class IfsPanel : public Gtk::Popover {
public:
    IfsPanel(core::Document& doc, core::DocJournal& journal);
    ~IfsPanel() override;
    // have_photo: one is loaded; selected: the editor's selected copy (-1 none).
    void refresh(bool have_photo, int selected = -1);
    // The editor lives on the canvas; these buttons reach it through the Shell.
    void set_on_edit(std::function<void(bool)> f) { m_on_edit = std::move(f); }
    void set_on_add(std::function<void()> f)      { m_on_add = std::move(f); }
    void set_on_remove(std::function<void()> f)   { m_on_remove = std::move(f); }
    void set_on_flip(std::function<void()> f)     { m_on_flip = std::move(f); }
    void set_editing(bool on);
    void set_on_autofit(std::function<void()> f)  { m_on_autofit = std::move(f); }
    // "Covers 92% of the subject, 6% spills over" -- or "" with no photo.
    void set_score(const std::string& text);

private:
    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_painting = false;
    widgets::Box      m_body;
    widgets::Box      m_presets;
    Gtk::Switch       m_by_photo;
    widgets::Label    m_count;
    widgets::Label    m_hint;
    Gtk::Switch       m_edit;
    widgets::Button   m_add, m_remove, m_flip;
    widgets::Button   m_autofit;
    widgets::Label    m_score;
    int               m_selected = -1;
    std::function<void(bool)> m_on_edit;
    std::function<void()>     m_on_add, m_on_remove, m_on_flip, m_on_autofit;
};

}  // namespace benoit
