#pragma once
#include "widgets/Widgets.hpp"
#include "ExplorerView.hpp"
#include "GpuView.hpp"
#include "JuliaPreview.hpp"
#include "PaletteEditor.hpp"
#include "IfsPanel.hpp"
#include "DecodePanel.hpp"
#include "LandPanel.hpp"
#include "SpacePanel.hpp"

#include <gtkmm/progressbar.h>
#include <gtkmm/spinner.h>
#include "BlendPanel.hpp"
#include "FlightPanel.hpp"
#include "PhotoPanel.hpp"
#include "Photos.hpp"
#include "core/Collage.hpp"  // s006: auto-fit
#include "core/View.hpp"     // s002: the document, its journal, the verbs
#include "core/Drawers.hpp"  // the edge-drawer stone: which one is open

#include <gtkmm/applicationwindow.h>
#include <giomm/menu.h>
#include <giomm/simpleaction.h>

#include <chrono>
#include <functional>
#include <memory>
#include <vector>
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
class ExportDialog;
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
    void on_open_photo();                        // category: handler: Ctrl+Shift+O / Photo popover -- the file dialog
    void use_photo(const std::string& path);     // category: handler: a chosen or dropped picture becomes the trap's photo
    // s005: saved work, the .benoit bundle. Each takes `then`, run once the
    // step is done (a save that is cancelled or fails never runs it).
    void on_new();                               // category: handler: Ctrl+N -- a fresh, untitled view
    void on_open();                              // category: handler: Ctrl+O -- pick a bundle folder
    void on_open_recent(const Glib::ustring& path); // category: handler: Open Recent > item
    void on_save(std::function<void()> then = {});    // category: handler: Ctrl+S
    void on_save_as(std::function<void()> then = {}); // category: handler: Ctrl+Shift+S
    void open_bundle(const std::string& dir);    // category: handler: load, reset the journal, remember
    bool save_bundle_to(const std::string& dir); // category: handler: write, remember
    void confirm_discard(std::function<void()> then); // category: handler: "Save changes?" when dirty
    bool on_close_request_shell();               // category: handler: closing with unsaved changes asks
    void on_toggle_gpu();                        // category: handler: View > Draw with the GPU
    void on_toggle_preview();                    // category: handler: View > Julia preview
    void on_toggle_edit_maps();                  // category: handler: E / Maps popover -- the collage editor
    void on_toggle_paint();
    void on_export();
    void on_export_flight();                     // category: handler: Flight popover -- a video or frames
    void on_play_flight();                       // category: handler: Space / Flight popover -- fly or land
    void on_surprise_flight();                   // category: handler: Flight popover -- a new random tour
    void on_add_key();                           // category: handler: K / Flight popover
    void stop_flight();                          // category: helper: land: the canvas shows the document again
    bool on_fly_tick();                          // category: helper: one frame of the flight (a timeout)
    double fly_time() const;                     // category: helper: seconds since take-off                            // category: handler: Ctrl+E -- the final render, as a file                      // category: handler: B / Blend popover -- paint the mask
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
    void refresh_maths();
    const core::Mask* subject_mask();            // category: helper: the photo's subject (cached), or null                        // category: helper: the left drawer's maths follow the family
    bool focus_is_text() const;                  // category: helper: the keyboard is in a text box
    bool is_dirty() const;                       // category: helper: the view differs from the one last saved / opened
    void update_title();                         // category: helper: "• Sea — Benoit"
    void remember_recent(const std::string& dir);// category: helper: recents list + file + menu
    void rebuild_recent_menu();                  // category: helper: Open Recent from m_recents
    void say(const std::string& note);           // category: helper: a note in the readout

    // The model. Declaration order matters: the store, then the journal that
    // holds a reference to it, then the canvas that holds both.
    core::Document   m_doc;
    core::DocJournal m_journal{m_doc};
    Photos           m_photos;        // s005: the trap's pixels, by path (the view holds only the path)

    // Titlebar.
    widgets::Button     m_logo_button;   // frameless brand mark; opens About
    widgets::DropDown   m_family;
    widgets::DropDown   m_palette;
    widgets::MenuButton m_palette_button;      // s004: opens the editor
    PaletteEditor       m_palette_editor{m_doc, m_journal};
    widgets::MenuButton m_photo_button;        // s005: opens the photo / trap popover
    PhotoPanel          m_photo_panel{m_doc, m_journal};
    widgets::MenuButton m_ifs_button;          // s006: shows while the family is IFS
    IfsPanel            m_ifs_panel{m_doc, m_journal};
    widgets::MenuButton m_decode_button;       // s007: shows while the family is Fractal decode
    DecodePanel         m_decode_panel{m_doc, m_journal};
    widgets::MenuButton m_land_button;         // s013: shows while the family is Landscape
    LandPanel           m_land_panel{m_doc, m_journal};
    widgets::MenuButton m_space_button;        // s017: shows while the family is Space
    SpacePanel          m_space_panel{m_doc, m_journal};
    widgets::MenuButton m_blend_button;        // s008: shows while there is a photo
    BlendPanel          m_blend_panel{m_doc, m_journal};
    widgets::MenuButton m_flight_button;       // s010: the flight
    FlightPanel         m_flight_panel{m_doc, m_journal};
    std::shared_ptr<const core::Image> m_mask_photo;   // s006: the photo m_mask was found in
    core::Mask          m_mask;                         // its subject, for auto-fit and the score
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
    GpuView             m_gpu{[this] { return m_explorer.shown(); }, "shell.gpu"};   // s010: the flight's view while flying
    ExplorerView        m_explorer{m_doc, m_journal};
    bool                m_use_gpu = true;     // the menu's "Draw with the GPU" (a preference, not a step)
    Glib::RefPtr<Gio::SimpleAction> m_act_gpu;
    widgets::Label      m_status;
    JuliaPreview        m_preview;            // s004: bottom-right, while hovering the Mandelbrot
    // s019 (Scott: "a progress bar or spinny"): top-right while a slow
    // picture renders -- a spinner, how far it has got, a thin bar.
    widgets::Box        m_busy_box;
    Gtk::Spinner        m_busy_spin;
    widgets::Label      m_busy_text;
    Gtk::ProgressBar    m_busy_bar;
    sigc::connection    m_busy_tick;
    bool on_busy_tick();
    bool                m_use_preview = true; // the menu's "Julia preview" (a preference, not a step)
    Glib::RefPtr<Gio::SimpleAction> m_act_preview;
    Glib::RefPtr<Gio::SimpleAction> m_act_edit_maps;   // s006: the collage editor (a mode, not a step)
    Glib::RefPtr<Gio::SimpleAction> m_act_paint;       // s008: painting the mask (a mode, not a step)
    // s010: the flight -- playing shows track_view(t), never writes it.
    bool                m_flying = false;
    bool                m_show_keys = true;
    std::chrono::steady_clock::time_point m_fly_start;
    sigc::connection    m_fly_tick;
    std::optional<core::Pt> m_hover;
    double              m_render_ms = 0;
    int                 m_render_w = 0, m_render_h = 0;
    std::string         m_said;               // "Undid: Zoom in" -- shown until the next step

    // s005: saved work. m_bundle is the open bundle's folder ("" = untitled);
    // m_saved the view as it was last saved or opened (dirty = it differs).
    std::string              m_bundle;
    core::View               m_saved;
    std::vector<std::string> m_recents;
    Glib::RefPtr<Gio::Menu>  m_recent_menu;
    bool                     m_close_ok = false;   // the user said Discard / saved: close for real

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
    widgets::Label      m_maths;             // s006: "The maths" for the family on screen
    core::Family        m_maths_family = core::Family::Julia;   // what m_maths shows (forces the first fill)

    std::unique_ptr<AboutWindow>     m_about;
    std::unique_ptr<ExportDialog>    m_export;   // s009
    std::unique_ptr<ShortcutsDialog> m_shortcuts;
};

}  // namespace benoit
