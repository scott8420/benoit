#pragma once
#include "widgets/Widgets.hpp"
#include "ExplorerView.hpp"
#include "GpuView.hpp"
#include "JuliaPreview.hpp"
#include "core/View.hpp"     // s002: the document, its journal, the verbs
#include "core/Drawers.hpp"  // the edge-drawer stone: which one is open

#include <gtkmm/applicationwindow.h>
#include <giomm/menu.h>
#include <giomm/simpleaction.h>

#include <memory>
#include <optional>
#include <string>

// ─────────────────────────────────────────────────────────────────────────────
// Shell -- the app window, AND the split-class exemplar.
//
// This class is split across multiple TUs by CATEGORY OF CODE, not by feature
// (CANON: "vocabulary first, file layout second" + "the header is the index").
// The header below IS the index -- every method carries a trailing
// `// category: ...` tag naming the file its body lives in.
//
// Vocabulary
// ----------
//   Zones    -- construction of named regions: the header bar and its
//               controls, the explorer canvas + its overlays, the drawers,
//               the menu model.  File: src/Shell_zones.cpp
//   Bindings -- what's wired to what: Gio actions, the model <-> journal <->
//               UI hooks, the window's undo keys.  File: src/Shell_bindings.cpp
//   Handlers -- slot bodies (on_*): what a user action actually does.
//               File: src/Shell_handlers.cpp
//   Helpers  -- reusable sync/orchestration called from the others.
//               File: src/Shell_helpers.cpp
//   Glue     -- what stays in Shell.cpp: the ctor + build_ui().
//
// Finding things
// --------------
//   "Where is the window built?"         -> Shell_zones.cpp    (build_shell)
//   "Where are the header controls?"     -> Shell_zones.cpp    (build_header)
//   "Where does the picture come from?"  -> ExplorerView.cpp   (the canvas)
//   "What does the family menu do?"      -> Shell_handlers.cpp (on_family)
//   "Where do the controls follow undo?" -> Shell_helpers.cpp  (sync_controls)
//   "Where does Ctrl+Z go?"              -> Shell_bindings.cpp (the window's undo keys)
//                                           + Shell_handlers.cpp (on_undo / on_redo)
//   "What opens / closes a drawer?"      -> Shell_handlers.cpp (on_toggle_*_drawer)
//                                           + Shell_helpers.cpp (apply_drawers)
//
// s002: Cairn's demo pages (Recent menu, Registry, Undo/Stones) and the
// sidebar are gone; the explorer canvas is the window. The patterns they
// demonstrated stay where they live (core/, docs/) and in the selftest.
// ─────────────────────────────────────────────────────────────────────────────
namespace benoit {

class AboutWindow;
class ShortcutsDialog;

class Shell : public Gtk::ApplicationWindow {
public:
    Shell();
    ~Shell() override;

    void build_ui();                             // category: glue

private:
    // ── zones ──────────────────────────────────────────────────────────────
    void build_shell();                          // category: zone: window + header + canvas
    void build_header();                         // category: zone: family / palette / iterations / home / undo
    Glib::RefPtr<Gio::Menu> build_menu();        // category: zone: hamburger model
    void build_drawers();                        // category: zone: overlay + two edge drawers, tabs, scrim

    // ── bindings ───────────────────────────────────────────────────────────
    void bind_actions();                         // category: bindings: actions, model hooks, undo keys

    // ── handlers ───────────────────────────────────────────────────────────
    void on_dump_registry();                     // category: handler: print the live widget tree
    void on_about();                             // category: handler: open the About window
    void on_shortcuts();                         // category: handler: the keyboard reference
    void on_undo();                              // category: handler: Ctrl+Z / menu / button
    void on_redo();                              // category: handler: Ctrl+Shift+Z, Ctrl+Y / menu / button
    void on_home();                              // category: handler: Home button / Ctrl+0
    void on_family();                            // category: handler: the family drop-down
    void on_palette();                           // category: handler: the palette drop-down
    void on_iterations();                        // category: handler: the iterations spin
    void on_auto_iterations();                   // category: handler: the Auto toggle
    void on_toggle_gpu();                        // category: handler: View > Draw with the GPU
    void on_toggle_preview();                    // category: handler: View > Julia preview
    void on_toggle_left_drawer();                // category: handler: tab / F9 / menu
    void on_toggle_right_drawer();               // category: handler: tab / Shift+F9 / menu
    void on_close_drawers();                     // category: handler: scrim click / Esc

    // ── helpers ────────────────────────────────────────────────────────────
    void on_doc_changed();                       // category: helper: canvas + controls + status follow the model
    void choose_renderer();                      // category: helper: GPU when it can, the CPU past fp32 or without GL
    void sync_controls();                        // category: helper: the header controls from the model
    void update_status();                        // category: helper: the readout on the canvas
    void update_preview();                       // category: helper: the Julia preview follows the pointer
    void update_undo_ui();                       // category: helper: Undo / Redo say what they would do
    void apply_drawers();                        // category: helper: revealers + scrim from m_drawers
    void refresh_right_drawer();                 // category: helper: the report drawer refreshes on open
    bool focus_is_text() const;                  // category: helper: the keyboard is in a text box

    // The model. Declaration order matters: the store, then the journal that
    // holds a reference to it, then the canvas that holds both.
    core::Document   m_doc;
    core::DocJournal m_journal{m_doc};

    // Titlebar.
    widgets::Button     m_logo_button;   // frameless brand mark; opens About
    widgets::DropDown   m_family;
    widgets::DropDown   m_palette;
    widgets::SpinButton m_iterations;
    widgets::ToggleButton m_auto_iter;   // s003: iterations follow the zoom
    widgets::Button     m_home_button;
    widgets::Button     m_undo_button;
    widgets::Button     m_redo_button;
    widgets::MenuButton m_menu_button;
    bool                m_painting = false;   // controls being set FROM the model: not a user choice

    // Body: the GPU view is the overlay's base; the CPU canvas floats on it
    // (opaque when the CPU draws, transparent when the GPU does, and always
    // the one that hears input); the readout and the drawers float on top.
    widgets::Overlay    m_overlay;
    GpuView             m_gpu{[this] { return m_doc.view(); }, "shell.gpu"};
    ExplorerView        m_explorer{m_doc, m_journal};
    bool                m_use_gpu = true;     // the menu's "Draw with the GPU" (a preference, not a step)
    Glib::RefPtr<Gio::SimpleAction> m_act_gpu;
    widgets::Label      m_status;
    JuliaPreview        m_preview;            // s004: bottom-right, while hovering the Mandelbrot
    bool                m_use_preview = true; // the menu's "Julia preview" (a preference, not a step)
    Glib::RefPtr<Gio::SimpleAction> m_act_preview;
    std::optional<core::Pt> m_hover;
    double              m_render_ms = 0;
    int                 m_render_w = 0, m_render_h = 0;
    std::string         m_said;               // "Undid: Zoom in" -- shown until the next step

    Glib::RefPtr<Gio::Menu>         m_edit_menu;   // Undo / Redo items, re-labelled live
    Glib::RefPtr<Gio::SimpleAction> m_act_undo, m_act_redo;

    // The edge drawers. Stacking order (bottom -> top): status, scrim, tabs,
    // revealers -- an open drawer covers its tab.
    core::Drawers       m_drawers;
    widgets::Box        m_scrim;
    widgets::Button     m_left_tab, m_right_tab;
    widgets::Revealer   m_left_drawer, m_right_drawer;
    widgets::Box        m_left_panel, m_right_panel;
    widgets::Label      m_right_report;      // refreshed each time it opens

    std::unique_ptr<AboutWindow>     m_about;
    std::unique_ptr<ShortcutsDialog> m_shortcuts;
};

}  // namespace benoit
