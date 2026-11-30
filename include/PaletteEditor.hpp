#pragma once
// PaletteEditor -- s004: the palette editor, in a popover off the header's
// palette button. Every control is a core::doc verb (the one door), so every
// edit is a step: Ctrl+Z walks a colour back like it walks a zoom back.
//
//   * a strip showing the gradient as it wraps, with a tick per stop;
//   * a row per stop: its colour (a colour dialog), its place (a slider --
//     a drag is one step, merged per stop), remove; the first stop is the
//     anchor at 0 and can be recoloured but not moved or removed;
//   * Add stop (in the widest gap, coloured as the gradient already is, so
//     nothing changes until you move or recolour it);
//   * band density, and the inside colour.
//
// The rows are rebuilt only when the NUMBER of stops changes; otherwise the
// controls are set in place (m_painting guards their signals), so a slider
// being dragged is never torn down under the pointer.
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/colordialog.h>
#include <gtkmm/colordialogbutton.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/popover.h>

#include <vector>

namespace benoit {

class PaletteEditor : public Gtk::Popover {
public:
    PaletteEditor(core::Document& doc, core::DocJournal& journal);
    ~PaletteEditor() override;

    void refresh();   // the controls from the model

private:
    struct Row {
        Gtk::Box*               box = nullptr;
        Gtk::ColorDialogButton* colour = nullptr;
        Gtk::Scale*             place = nullptr;
        Gtk::Button*            remove = nullptr;
    };
    void rebuild_rows();
    void draw_strip(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);

    core::Document&   m_doc;
    core::DocJournal& m_journal;
    bool              m_painting = false;

    Glib::RefPtr<Gtk::ColorDialog> m_dialog;
    widgets::Box          m_body;
    widgets::Label        m_name;
    Gtk::DrawingArea      m_strip;
    widgets::Box          m_rows_box;
    std::vector<Row>      m_rows;
    widgets::Button       m_add;
    widgets::Scale        m_density;
    Gtk::ColorDialogButton m_inside;
};

}  // namespace benoit
