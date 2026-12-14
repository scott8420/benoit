#include "Shell.hpp"
#include "AboutWindow.hpp"
#include "ExportDialog.hpp"   // complete type for ~unique_ptr<ExportDialog>      // complete type for ~unique_ptr<AboutWindow> in ~Shell()
#include "ShortcutsDialog.hpp"  // ditto -- same singleton shape, same dtor requirement
#include "Log.hpp"

// Shell.cpp -- GLUE. The ctor and the ordered build_ui() pass live here; every
// other method body lives in a category file (see the index in Shell.hpp).

namespace benoit {

Shell::Shell()
    : m_logo_button("shell.logo_button"),
      m_family("shell.header.family"),
      m_palette("shell.header.palette"),
      m_palette_button("shell.header.palette_edit"),
      m_photo_button("shell.header.photo"),
      m_ifs_button("shell.header.ifs"),
      m_decode_button("shell.header.decode"),
      m_land_button("shell.header.land"),
      m_space_button("shell.header.space"),
      m_blend_button("shell.header.blend"),
      m_flight_button("shell.header.flight"),
      m_iterations("shell.header.iterations"),
      m_auto_iter("shell.header.auto_iter"),
      m_home_button("shell.header.home"),
      m_undo_button("shell.header.undo"),
      m_redo_button("shell.header.redo"),
      m_menu_button("shell.menu_button"),
      m_overlay("shell.overlay"),
      m_status("shell.status"),
      m_busy_box("shell.busy", Gtk::Orientation::VERTICAL, 4),
      m_busy_text("shell.busy.text"),
      m_scrim("shell.drawers.scrim", Gtk::Orientation::VERTICAL),
      m_left_tab("shell.drawers.left_tab"),
      m_right_tab("shell.drawers.right_tab"),
      m_left_drawer("shell.drawers.left"),
      m_right_drawer("shell.drawers.right"),
      m_left_panel("shell.drawers.left_panel", Gtk::Orientation::VERTICAL, 8),
      m_right_panel("shell.drawers.right_panel", Gtk::Orientation::VERTICAL, 8),
      m_right_report("shell.drawers.right_report"),
      m_maths("shell.drawers.maths") {
    set_name("shell.window");
}

Shell::~Shell() { m_busy_tick.disconnect(); }   // s019: the render indicator's poll stops first

// The ordered pass: load the document, construct the window, bind actions and
// the model hooks, paint.
void Shell::build_ui() {
    {
        // The opening view is not a user choice: a load, not a step.
        core::Document::Loading load(m_doc);
        m_doc.put(core::Document::kView, core::View{});
    }
    m_saved = m_doc.view();   // s005: an untitled, untouched view is nothing to lose
    build_shell();     // zone
    bind_actions();    // bindings
    on_doc_changed();  // paint once from the model
    m_explorer.grab_focus();

    if (auto lg = log::get(log::Area::Shell)) lg->info("ready");
}

}  // namespace benoit
