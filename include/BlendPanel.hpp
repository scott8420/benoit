#pragma once
// BlendPanel -- s008: blend / mask, in a popover off a header button shown
// while there is a photo. The document's part (blend on, where the mask
// starts, clear) is core::doc verbs; the brush and the paint mode are the
// window's (not steps) and reach the canvas through the Shell.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/popover.h>
#include <gtkmm/switch.h>

#include <functional>

namespace benoit {

class BlendPanel : public Gtk::Popover {
public:
    BlendPanel(core::Document& doc, core::DocJournal& journal);
    ~BlendPanel() override;
    void refresh(bool have_photo, bool painting, const core::Stroke& brush);
    void set_on_paint(std::function<void(bool)> f)               { m_on_paint = std::move(f); }
    void set_on_brush(std::function<void(const core::Stroke&)> f) { m_on_brush = std::move(f); }

private:
    void brush_changed();
    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_painting_ui = false;   // m_painting: guards our own signals
    bool              m_painting = false;
    core::Stroke      m_brush;
    widgets::Box      m_body;
    Gtk::Switch       m_on;
    widgets::Box      m_bases;
    Gtk::Switch       m_paint;
    widgets::Box      m_kinds;
    widgets::Scale    m_size;
    widgets::Scale    m_soft;
    widgets::Button   m_clear;
    widgets::Label    m_count;
    widgets::Label    m_hint;
    std::function<void(bool)>                m_on_paint;
    std::function<void(const core::Stroke&)> m_on_brush;
};

}  // namespace benoit
