#pragma once
// PhotoPanel -- s005: the photo and its orbit trap, in a popover off the
// header's photo button. Every control is a core::doc verb (the one door):
// choosing a photo, turning the trap on or off, sizing it, centring it are
// all steps, and Ctrl+Z walks them back like a zoom.
//
//   * a thumbnail of the photo and its name (or why it could not be read);
//   * Open photo... (Ctrl+Shift+O; Ctrl+O opens a bundle) -- the Shell owns the file dialog;
//   * Orbit trap on / off;
//   * Size, on a log slider relative to the view (so the same notch means
//     "a third of the window" at x1 and at x10000) -- a drag is one step;
//   * Trap here: centre the photo on the view at a third of its height.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/picture.h>
#include <gtkmm/popover.h>
#include <gtkmm/switch.h>

#include <functional>
#include <string>

namespace benoit {

class PhotoPanel : public Gtk::Popover {
public:
    PhotoPanel(core::Document& doc, core::DocJournal& journal);
    ~PhotoPanel() override;

    // The controls from the model. `error` is why the photo did not load
    // (empty when it did, or when there is none).
    void refresh(const std::string& error = {});
    void set_on_open(std::function<void()> f) { m_on_open = std::move(f); }

private:
    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_painting = false;
    std::string       m_shown;     // the path in the thumbnail

    widgets::Box      m_body;
    Gtk::Picture      m_thumb;
    widgets::Label    m_name;
    widgets::Button   m_open;
    Gtk::Switch       m_on;
    widgets::Scale    m_size;
    widgets::Button   m_here;
    widgets::Label    m_hint;
    std::function<void()> m_on_open;
};

}  // namespace benoit
