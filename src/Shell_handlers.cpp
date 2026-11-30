#include "Shell.hpp"

#include "AboutWindow.hpp"
#include "ShortcutsDialog.hpp"
#include "Log.hpp"
#include "Registry.hpp"
#include "core/Palette.hpp"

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
    if (i >= all.size()) return;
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

}  // namespace benoit
