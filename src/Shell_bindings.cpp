#include "Shell.hpp"
#include "Log.hpp"
#include "core/Recents.hpp"

#include <glibmm/miscutils.h>
#include <glibmm/variant.h>

#include <gtkmm/droptarget.h>
#include <gtkmm/eventcontrollerkey.h>
#include <giomm/file.h>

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
    add_action("open-photo",    sigc::mem_fun(*this, &Shell::on_open_photo));
    // s005: saved work.
    add_action("new",           sigc::mem_fun(*this, &Shell::on_new));
    add_action("open",          sigc::mem_fun(*this, &Shell::on_open));
    add_action("save",          [this] { on_save(); });
    add_action("save-as",       [this] { on_save_as(); });
    add_action("export",        [this] { on_export(); });   // s009
    add_action_with_parameter("open-recent", Glib::VARIANT_TYPE_STRING,
        [this](const Glib::VariantBase& v) {
            on_open_recent(Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(v).get());
        });
    signal_close_request().connect(sigc::mem_fun(*this, &Shell::on_close_request_shell), false);
    m_recents = core::load_recents(Glib::get_user_config_dir() + "/benoit/recent.json");
    rebuild_recent_menu();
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

    // s005: every renderer gets the trap's pixels from the one cache.
    const auto photo = [this](const std::string& path) { return m_photos.get(path); };
    m_explorer.set_photo_source(photo);
    m_gpu.set_photo_source(photo);
    m_preview.set_photo_source(photo);
    m_photo_panel.set_on_open([this] { on_open_photo(); });

    // s006: the collage editor -- on the canvas, driven from the Maps popover too.
    m_act_edit_maps = add_action_bool("edit-maps", sigc::mem_fun(*this, &Shell::on_toggle_edit_maps), false);
    m_ifs_panel.set_on_edit([this](bool on) { if (on != m_explorer.editing()) on_toggle_edit_maps(); });
    m_ifs_panel.set_on_add([this] {
        if (!m_explorer.editing()) on_toggle_edit_maps();
        const int i = core::doc::ifs_add_map(m_journal, m_doc);
        if (i >= 0) m_explorer.select_map(i);
    });
    m_ifs_panel.set_on_remove([this] {
        const int i = m_explorer.selected_map();
        if (i >= 0 && core::doc::ifs_remove_map(m_journal, m_doc, static_cast<std::size_t>(i)))
            m_explorer.select_map(std::min(i, static_cast<int>(m_doc.view().ifs.maps.size()) - 1));
    });
    m_ifs_panel.set_on_flip([this] {
        const int i = m_explorer.selected_map();
        if (i >= 0) core::doc::ifs_flip(m_journal, m_doc, static_cast<std::size_t>(i));
    });
    m_ifs_panel.set_on_autofit([this] {
        const core::Mask* m = subject_mask();
        if (!m) return;
        core::doc::ifs_set_maps(m_journal, m_doc, core::auto_fit(*m, m_doc.view().ifs.frame_h), "Auto-fit");
        m_explorer.select_map(-1);
    });
    m_explorer.set_on_selection([this] { sync_controls(); });
    m_explorer.set_figure_kind([this] { return m_land_panel.figure_kind(); });   // s014
    m_land_panel.set_on_select([this](int i) { m_explorer.select_figure(i); });

    // s008: blend / mask. The subject (for "around the subject") is the one
    // auto-fit uses; the brush and the paint mode are the window's.
    m_explorer.set_mask_source([this] { return subject_mask(); });
    m_act_paint = add_action_bool("paint-mask", sigc::mem_fun(*this, &Shell::on_toggle_paint), false);
    m_blend_panel.set_on_paint([this](bool on) { if (on != m_explorer.painting()) on_toggle_paint(); });
    m_blend_panel.set_on_brush([this](const core::Stroke& b) { m_explorer.set_brush(b); });
    m_explorer.set_on_brush([this] { sync_controls(); });

    // s010: the flight.
    add_action("play-flight", [this] { on_play_flight(); });
    add_action("add-key",     [this] { on_add_key(); });
    m_explorer.set_on_interrupt([this] { stop_flight(); });
    m_flight_panel.set_on_play([this] { on_play_flight(); });
    m_flight_panel.set_on_surprise([this] { on_surprise_flight(); });
    m_flight_panel.set_on_export([this] { on_export_flight(); });
    m_flight_panel.set_on_show_keys([this](bool on) { m_show_keys = on; m_explorer.set_show_keys(on); });

    // A picture dropped anywhere on the window: the same as Open photo.
    auto drop = Gtk::DropTarget::create(Gio::File::get_type(), Gdk::DragAction::COPY);
    drop->signal_drop().connect([this](const Glib::ValueBase& value, double, double) {
        if (!G_VALUE_HOLDS(value.gobj(), G_TYPE_FILE)) return false;
        auto* f = static_cast<GFile*>(g_value_get_object(value.gobj()));
        if (!f) return false;
        char* path = g_file_get_path(f);
        if (!path) return false;
        const std::string p(path);
        g_free(path);
        use_photo(p);
        return true;
    }, false);
    add_controller(drop);

    m_explorer.set_on_hover([this](std::optional<core::Pt> p) {
        m_hover = p;
        update_status();
        update_preview();
    });
    m_gpu.set_on_ready([this](bool) { choose_renderer(); update_status(); });
    // s020: a planet grabbed in the sky shows in the Space panel.
    m_explorer.set_on_planet([this](int i) { m_space_panel.select_planet(i); });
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
            // s006: E toggles the collage editor from anywhere but a text box
            // (the canvas hears it first when it has the keyboard).
            if ((keyval == GDK_KEY_e || keyval == GDK_KEY_E) && mods == Gdk::ModifierType{} &&
                m_doc.view().family == core::Family::Ifs)
                act = "win.edit-maps";
            if ((keyval == GDK_KEY_b || keyval == GDK_KEY_B) && mods == Gdk::ModifierType{})
                act = "win.paint-mask";   // s008
            if (keyval == GDK_KEY_space && mods == Gdk::ModifierType{}) act = "win.play-flight";   // s010
            if ((keyval == GDK_KEY_k || keyval == GDK_KEY_K) && mods == Gdk::ModifierType{}) act = "win.add-key";
            if (!act || focus_is_text()) return false;
            if (auto lg = log::get(log::Area::Shell)) lg->info("window key -> {}", act);
            activate_action(act);
            return true;
        }, false);
    add_controller(keys);
    update_undo_ui();
}

}  // namespace benoit
