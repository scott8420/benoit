#include "Shell.hpp"

#include "AboutWindow.hpp"
#include "ExportDialog.hpp"
#include "ShortcutsDialog.hpp"
#include "Log.hpp"
#include "Registry.hpp"
#include "core/Bundle.hpp"
#include "core/Palette.hpp"
#include "core/Recents.hpp"

#include <gtkmm/alertdialog.h>
#include <gtkmm/filedialog.h>
#include <gtkmm/filefilter.h>
#include <giomm/liststore.h>
#include <glibmm/miscutils.h>

#include <memory>

// Shell_handlers.cpp -- HANDLERS. Slot bodies: what a user action actually does.
// Every write to the document is ONE call into core::doc (the one door); none
// of these writes m_doc directly. The selftest's gate walks the verbs, so the
// rule is kept here by hand: handlers call verbs.

namespace benoit {

void Shell::on_dump_registry() {  // handler: print the live widget tree
    registry::dump();
}

void Shell::on_shortcuts() {  // handler: the keyboard reference
    if (!m_shortcuts) m_shortcuts = std::make_unique<ShortcutsDialog>();
    m_shortcuts->show(*this);
}

void Shell::on_about() {  // handler: open the About window
    if (!m_about) m_about = std::make_unique<AboutWindow>(*this);
    m_about->present();
}

// s009: the final render. The dialog gets everything it needs as values --
// the view, the photo, the blend's mask -- so the document can change while
// it renders and the file is still the view you asked for.
void Shell::on_export() {  // handler: Ctrl+E / File > Export
    if (!m_export) {
        m_export = std::make_unique<ExportDialog>(*this);
        m_export->set_on_done([this](const std::string& msg) { say(msg); });
    }
    ExportRequest r;
    r.view = m_doc.view();
    if (!r.view.trap.photo.empty()) r.photo = m_photos.get(r.view.trap.photo);
    if (r.view.blend.on && r.photo && !r.photo->empty())
        r.mask = core::blend_mask(r.view.blend, static_cast<double>(r.photo->h) / r.photo->w, subject_mask());
    const int sf = std::max(get_scale_factor(), 1);
    r.win_w = m_explorer.view_w() * sf;
    r.win_h = m_explorer.view_h() * sf;
    r.name = m_bundle.empty() ? std::string(core::family_name(r.view.family)) : core::bundle_name(m_bundle);
    if (!m_bundle.empty()) r.folder = Gio::File::create_for_path(m_bundle)->get_parent()->get_path();
    m_export->open(std::move(r));
}

// s010: a flight. A picture export's request, with the flight flag: the
// dialog renders each frame from the track.
void Shell::on_export_flight() {  // handler: Flight popover
    if (m_doc.view().track.keys.size() < 2) return;
    stop_flight();
    m_flight_panel.popdown();
    if (!m_export) {
        m_export = std::make_unique<ExportDialog>(*this);
        m_export->set_on_done([this](const std::string& msg) { say(msg); });
    }
    ExportRequest r;
    r.view = m_doc.view();
    if (!r.view.trap.photo.empty()) r.photo = m_photos.get(r.view.trap.photo);
    if (r.view.blend.on && r.photo && !r.photo->empty())
        r.mask = core::blend_mask(r.view.blend, static_cast<double>(r.photo->h) / r.photo->w, subject_mask());
    const int sf = std::max(get_scale_factor(), 1);
    r.win_w = m_explorer.view_w() * sf;
    r.win_h = m_explorer.view_h() * sf;
    r.name = m_bundle.empty() ? std::string(core::family_name(r.view.family)) : core::bundle_name(m_bundle);
    if (!m_bundle.empty()) r.folder = Gio::File::create_for_path(m_bundle)->get_parent()->get_path();
    r.flight = true;
    m_export->open(std::move(r));
}

// s010: fly, or land. No keys (fewer than two): a random tour first -- that
// IS a step (the keys appear, and Undo takes them back).
void Shell::on_play_flight() {  // handler: Space / Flight popover
    if (m_flying) { stop_flight(); return; }
    if (m_doc.view().track.keys.size() < 2) on_surprise_flight();
    if (m_doc.view().track.keys.size() < 2) return;
    if (m_explorer.painting()) on_toggle_paint();
    if (m_explorer.editing()) on_toggle_edit_maps();
    m_flying = true;
    m_fly_start = std::chrono::steady_clock::now();
    m_fly_tick.disconnect();
    m_fly_tick = Glib::signal_timeout().connect(sigc::mem_fun(*this, &Shell::on_fly_tick), 16);
    on_fly_tick();
    update_preview();
    sync_controls();
}

void Shell::on_surprise_flight() {  // handler: Flight popover
    const auto seed = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    core::doc::track_random(m_journal, m_doc, seed);
}

void Shell::on_add_key() {  // handler: K / Flight popover
    stop_flight();
    const int i = core::doc::track_add_key(m_journal, m_doc);
    say(i >= 0 ? "Key " + std::to_string(i + 1) + " added" : "That view is already the last key");
}

double Shell::fly_time() const {  // helper
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_fly_start).count();
}

bool Shell::on_fly_tick() {  // helper
    if (!m_flying) return false;
    const core::View v = m_doc.view();
    const double t = fly_time(), T = core::track_seconds(v);
    if (v.track.keys.size() < 2) { stop_flight(); return false; }
    m_explorer.set_shown(core::track_view(v, t, m_explorer.land_photo().get()));
    choose_renderer();
    update_status();
    if (m_flight_panel.get_visible()) m_flight_panel.refresh(true, t, m_show_keys);
    if (!v.track.loop && t >= T) { stop_flight(); return false; }
    return true;
}

void Shell::stop_flight() {  // helper
    if (!m_flying) return;
    m_flying = false;
    m_fly_tick.disconnect();
    m_explorer.set_shown(std::nullopt);
    choose_renderer();
    update_preview();
    sync_controls();
    update_status();
}

void Shell::on_undo() {  // handler: take the last step back
    const auto r = m_journal.undo();
    if (!r.done) return;
    m_said = "Undid: " + r.label;
    update_status();
    if (auto lg = log::get(log::Area::Shell)) lg->info("undo: {}", r.label);
}

void Shell::on_redo() {  // handler: put the undone step back
    const auto r = m_journal.redo();
    if (!r.done) return;
    m_said = "Redid: " + r.label;
    update_status();
    if (auto lg = log::get(log::Area::Shell)) lg->info("redo: {}", r.label);
}

void Shell::on_home() {  // handler: Home button / Ctrl+0
    core::doc::home(m_journal, m_doc);
    m_explorer.grab_focus();
}

void Shell::on_family() {  // handler: the family drop-down
    if (m_painting) return;
    const auto i = m_family.get_selected();
    const auto& all = core::families();
    if (i >= all.size()) return;
    core::doc::set_family(m_journal, m_doc, all[i]);
    m_explorer.grab_focus();   // the keyboard back on the picture: Ctrl+Z lands
}

void Shell::on_palette() {  // handler: the palette drop-down
    if (m_painting) return;
    const auto i = m_palette.get_selected();
    const auto& all = core::palettes();
    if (i >= all.size()) { sync_controls(); return; }   // "Custom" is shown, not chosen
    core::doc::set_palette(m_journal, m_doc, all[i].name);
    m_explorer.grab_focus();
}

void Shell::on_iterations() {  // handler: the iterations spin
    if (m_painting) return;
    // Nudges inside the merge window fold into one step ("iter").
    core::doc::set_iterations(m_journal, m_doc, static_cast<int>(m_iterations.get_value()));
}

void Shell::on_auto_iterations() {  // handler: the Auto toggle
    if (m_painting) return;
    core::doc::set_auto_iterations(m_journal, m_doc, m_auto_iter.get_active());
    m_explorer.grab_focus();
}

void Shell::on_toggle_gpu() {  // handler: View > Draw with the GPU
    // A preference about HOW to draw, not a change to the picture: not a step.
    m_use_gpu = !m_use_gpu;
    if (m_act_gpu) m_act_gpu->change_state(m_use_gpu);
    choose_renderer();
    update_status();
    if (m_drawers.is_open(core::Drawers::Side::Right)) refresh_right_drawer();
}

void Shell::on_toggle_preview() {  // handler: View > Julia preview
    m_use_preview = !m_use_preview;
    if (m_act_preview) m_act_preview->change_state(m_use_preview);
    update_preview();
}

// ── The edge drawers ────────────────────────────────────────────────────────
void Shell::on_toggle_left_drawer() {
    if (m_drawers.toggle(core::Drawers::Side::Left)) apply_drawers();
}

void Shell::on_toggle_right_drawer() {
    if (m_drawers.toggle(core::Drawers::Side::Right)) apply_drawers();
}

void Shell::on_close_drawers() {
    if (m_drawers.close()) apply_drawers();
}

// s006: the collage editor on / off -- a mode of the window, not a step.
// Turning it on in another family switches to IFS (that IS a step).
void Shell::on_toggle_edit_maps() {  // handler: E / Maps popover
    const bool on = !m_explorer.editing();
    if (on && m_doc.view().family != core::Family::Ifs) core::doc::set_family(m_journal, m_doc, core::Family::Ifs);
    if (on && m_explorer.painting()) on_toggle_paint();   // one canvas mode at a time
    m_explorer.set_editing(on);
    if (m_act_edit_maps) m_act_edit_maps->change_state(on);
    m_ifs_panel.set_editing(on);
    sync_controls();
    m_explorer.grab_focus();
}

// s008: painting the mask on / off -- a mode of the window, not a step. It
// needs a photo; it leaves the collage editor (one canvas mode at a time).
void Shell::on_toggle_paint() {  // handler: B / Blend popover
    const core::View v = m_doc.view();
    const bool have = !v.trap.photo.empty() && m_photos.get(v.trap.photo);
    const bool on = !m_explorer.painting() && have;
    if (on && m_explorer.editing()) on_toggle_edit_maps();
    m_explorer.set_painting(on);
    if (m_act_paint) m_act_paint->change_state(on);
    if (!have && !m_explorer.painting()) say("Open a photo to paint its mask");
    sync_controls();
    update_status();
    m_explorer.grab_focus();
}

// s005: the file dialog for a photo. The choice itself is use_photo().
void Shell::on_open_photo() {  // handler: Ctrl+Shift+O / Photo popover
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Open a photo");
    dialog->set_modal(true);
    auto images = Gtk::FileFilter::create();
    images->set_name("Pictures");
    images->add_pixbuf_formats();
    auto filters = Gio::ListStore<Gtk::FileFilter>::create();
    filters->append(images);
    dialog->set_filters(filters);
    dialog->set_default_filter(images);
    const std::string current = m_doc.view().trap.photo;
    if (!current.empty()) dialog->set_initial_file(Gio::File::create_for_path(current));
    dialog->open(*this, [this, dialog](const Glib::RefPtr<Gio::AsyncResult>& res) {
        try {
            auto file = dialog->open_finish(res);
            if (file && !file->get_path().empty()) use_photo(file->get_path());
        } catch (const Glib::Error& e) {
            // Cancelled (or the portal said no): nothing changes.
            if (auto lg = log::get(log::Area::Shell)) lg->info("open photo: {}", e.what());
        }
    });
}

// A picture chosen or dropped: load it first, and only a picture that loads
// becomes a step -- a file that is not one says so and changes nothing.
void Shell::use_photo(const std::string& path) {  // handler
    m_photos.forget(path);   // read it fresh: the file may have changed since
    const auto img = m_photos.get(path);
    if (!img) {
        const auto slash = path.find_last_of('/');
        m_said = "Could not open " + (slash == std::string::npos ? path : path.substr(slash + 1)) +
                 ": " + m_photos.error(path);
        update_status();
        return;
    }
    core::doc::set_photo(m_journal, m_doc, path, static_cast<double>(img->h) / img->w);
}

// ─────────────────────────────────────────────────────────────────────────────
// s005: saved work. A bundle is a folder (core/Bundle.hpp); opening one is a
// LOAD, not a step -- the journal starts fresh, as it does for a new view.
// ─────────────────────────────────────────────────────────────────────────────
void Shell::on_new() {  // handler: Ctrl+N
    confirm_discard([this] {
        {
            core::Document::Loading load(m_doc);
            m_doc.put(core::Document::kView, core::View{});
        }
        m_journal.clear();
        m_bundle.clear();
        m_saved = m_doc.view();
        m_said.clear();
        on_doc_changed();
        m_explorer.grab_focus();
    });
}

void Shell::on_open() {  // handler: Ctrl+O -- pick a bundle folder
    confirm_discard([this] {
        auto dialog = Gtk::FileDialog::create();
        dialog->set_title("Open a Benoit bundle (a .benoit folder)");
        dialog->set_modal(true);
        if (!m_bundle.empty())
            dialog->set_initial_folder(Gio::File::create_for_path(m_bundle)->get_parent());
        dialog->select_folder(*this, [this, dialog](const Glib::RefPtr<Gio::AsyncResult>& res) {
            try {
                auto f = dialog->select_folder_finish(res);
                if (f && !f->get_path().empty()) open_bundle(f->get_path());
            } catch (const Glib::Error& e) {
                if (auto lg = log::get(log::Area::Shell)) lg->info("open: {}", e.what());
            }
        });
    });
}

void Shell::on_open_recent(const Glib::ustring& path) {  // handler: Open Recent > item
    const std::string p = path;
    confirm_discard([this, p] { open_bundle(p); });
}

void Shell::open_bundle(const std::string& dir) {  // handler
    const auto r = core::load_bundle(dir);
    if (!r.ok) {
        say("Could not open " + core::bundle_name(dir) + ": " + r.error);
        if (!core::is_bundle(dir)) {   // gone or never was: off the list
            core::recents_remove(m_recents, dir);
            core::save_recents(Glib::get_user_config_dir() + "/benoit/recent.json", m_recents);
            rebuild_recent_menu();
        }
        return;
    }
    if (!r.view.trap.photo.empty()) m_photos.forget(r.view.trap.photo);   // read the bundle's copy fresh
    {
        core::Document::Loading load(m_doc);
        m_doc.put(core::Document::kView, r.view);
    }
    m_journal.clear();
    m_bundle = dir;
    m_saved = m_doc.view();
    m_said.clear();
    remember_recent(dir);
    on_doc_changed();
    if (!r.note.empty()) say("Opened, but " + r.note);
    if (auto lg = log::get(log::Area::Shell)) lg->info("opened {}", dir);
    m_explorer.grab_focus();
}

bool Shell::save_bundle_to(const std::string& dir) {  // handler
    const auto r = core::save_bundle(dir, m_doc.view());
    if (!r.ok) {
        say("Could not save " + core::bundle_name(dir) + ": " + r.error);
        return false;
    }
    // The document keeps its own photo path (no hidden write); the bundle on
    // disk holds the copy. Saved = this view, as it stands.
    m_bundle = dir;
    m_saved = m_doc.view();
    remember_recent(dir);
    update_title();
    say(r.note.empty() ? "Saved " + core::bundle_name(dir) : "Saved, but " + r.note);
    if (auto lg = log::get(log::Area::Shell)) lg->info("saved {}", dir);
    return true;
}

void Shell::on_save(std::function<void()> then) {  // handler: Ctrl+S
    if (m_bundle.empty()) { on_save_as(std::move(then)); return; }
    if (save_bundle_to(m_bundle) && then) then();
}

void Shell::on_save_as(std::function<void()> then) {  // handler: Ctrl+Shift+S
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Save as a Benoit bundle");
    dialog->set_modal(true);
    dialog->set_accept_label("Save");
    const std::string name = m_bundle.empty() ? std::string(core::family_name(m_doc.view().family))
                                              : core::bundle_name(m_bundle);
    dialog->set_initial_name(name + core::kBundleExt);
    if (!m_bundle.empty())
        dialog->set_initial_folder(Gio::File::create_for_path(m_bundle)->get_parent());
    dialog->save(*this, [this, dialog, then](const Glib::RefPtr<Gio::AsyncResult>& res) {
        try {
            auto f = dialog->save_finish(res);
            if (!f || f->get_path().empty()) return;
            if (save_bundle_to(core::bundle_path(f->get_path())) && then) then();
        } catch (const Glib::Error& e) {
            if (auto lg = log::get(log::Area::Shell)) lg->info("save as: {}", e.what());
        }
    });
}

// Unsaved changes: ask before they are thrown away. Clean -> straight on.
void Shell::confirm_discard(std::function<void()> then) {  // handler
    if (!is_dirty()) { then(); return; }
    auto dialog = Gtk::AlertDialog::create(
        m_bundle.empty() ? "Save this view first?"
                         : "Save the changes to “" + core::bundle_name(m_bundle) + "” first?");
    dialog->set_detail("If you don't, the changes are lost.");
    dialog->set_buttons({"Cancel", "Don't Save", "Save"});
    dialog->set_cancel_button(0);
    dialog->set_default_button(2);
    dialog->set_modal(true);
    dialog->choose(*this, [this, dialog, then](const Glib::RefPtr<Gio::AsyncResult>& res) {
        int choice = 0;
        try { choice = dialog->choose_finish(res); } catch (const Glib::Error&) { choice = 0; }
        if (choice == 1) then();
        else if (choice == 2) on_save(then);
    });
}

bool Shell::on_close_request_shell() {  // handler: the window's close button, Ctrl+Q
    if (m_close_ok || !is_dirty()) return false;   // close
    confirm_discard([this] {
        m_close_ok = true;
        close();
    });
    return true;   // not yet
}

}  // namespace benoit
