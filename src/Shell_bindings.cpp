#include "Shell.hpp"
#include "Log.hpp"

#include <gtkmm/eventcontrollerkey.h>

// Shell_bindings.cpp -- BINDINGS. What's wired to what: the win.* actions, the
// model <-> journal <-> UI hooks, and the window's undo keys. No slot bodies
// here -- those are handlers; this file only wires.

namespace benoit {

void Shell::bind_actions() {  // bindings: actions, model hooks, undo keys
    add_action("dump-registry", sigc::mem_fun(*this, &Shell::on_dump_registry));
    add_action("about",         sigc::mem_fun(*this, &Shell::on_about));
    add_action("shortcuts",     sigc::mem_fun(*this, &Shell::on_shortcuts));
    add_action("quit",          [this]() { close(); });
    add_action("home",          sigc::mem_fun(*this, &Shell::on_home));
    add_action("toggle-left-drawer",  sigc::mem_fun(*this, &Shell::on_toggle_left_drawer));
    add_action("toggle-right-drawer", sigc::mem_fun(*this, &Shell::on_toggle_right_drawer));
    m_act_preview = add_action_bool("julia-preview", sigc::mem_fun(*this, &Shell::on_toggle_preview), m_use_preview);
    m_act_gpu = add_action_bool("use-gpu", sigc::mem_fun(*this, &Shell::on_toggle_gpu), m_use_gpu);
    m_act_undo = add_action("undo", sigc::mem_fun(*this, &Shell::on_undo));
    m_act_redo = add_action("redo", sigc::mem_fun(*this, &Shell::on_redo));

    // The model <-> journal <-> UI wiring. The document asks the journal
    // whether the door is open (the one-door guard); every change repaints
    // the canvas, the controls and the readout; the journal tells the UI when
    // Undo / Redo change. A step may clear the "Undid: ..." note.
    m_doc.set_door([this] { return m_journal.open(); });
    m_doc.set_on_change([this] { on_doc_changed(); });
    m_journal.set_on_change([this] { update_undo_ui(); });

    m_explorer.set_on_hover([this](std::optional<core::Pt> p) {
        m_hover = p;
        update_status();
        update_preview();
    });
    m_gpu.set_on_ready([this](bool) { choose_renderer(); update_status(); });
    m_explorer.set_on_rendered([this](double ms, int w, int h) {
        m_render_ms = ms;
        m_render_w = w;
        m_render_h = h;
        update_status();
        if (m_drawers.is_open(core::Drawers::Side::Right)) refresh_right_drawer();
    });

    // ── Ctrl+Z from ANYWHERE but a text box ─────────────────────────────────
    // NOT an accelerator: a set_accels_for_action chord fires before the
    // focused widget, so it would take Ctrl+Z away from every text box (the
    // iterations field included). The WINDOW hears it in the BUBBLE phase --
    // only keys nothing else took. (Cairn s046; the registry carries these as
    // doc-only rows for that reason.)
    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        [this](guint keyval, guint, Gdk::ModifierType state) {
            const auto mods = state & (Gdk::ModifierType::CONTROL_MASK |
                                       Gdk::ModifierType::SHIFT_MASK |
                                       Gdk::ModifierType::ALT_MASK);
            const auto CTRL  = Gdk::ModifierType::CONTROL_MASK;
            const auto SHIFT = Gdk::ModifierType::SHIFT_MASK;
            const char* act = nullptr;
            if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && mods == CTRL)               act = "win.undo";
            else if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && mods == (CTRL | SHIFT)) act = "win.redo";
            else if ((keyval == GDK_KEY_y || keyval == GDK_KEY_Y) && mods == CTRL)          act = "win.redo";
            if (keyval == GDK_KEY_Escape && mods == Gdk::ModifierType{} && m_drawers.scrim()) {
                on_close_drawers();
                return true;
            }
            if (!act || focus_is_text()) return false;
            if (auto lg = log::get(log::Area::Shell)) lg->info("window key -> {}", act);
            activate_action(act);
            return true;
        }, false);
    add_controller(keys);
    update_undo_ui();
}

}  // namespace benoit
