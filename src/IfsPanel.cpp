#include "IfsPanel.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>

#include <format>

namespace benoit {

IfsPanel::IfsPanel(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_body("shell.ifs.body", Gtk::Orientation::VERTICAL, 8),
      m_presets("shell.ifs.presets", Gtk::Orientation::HORIZONTAL, 0),
      m_count("shell.ifs.count"),
      m_hint("shell.ifs.hint"),
      m_add("shell.ifs.add"), m_remove("shell.ifs.remove"), m_flip("shell.ifs.flip"),
      m_autofit("shell.ifs.autofit"), m_score("shell.ifs.score") {
    set_name("shell.ifs");
    registry::add("shell.ifs", this);
    m_body.set_margin(6);
    m_body.set_size_request(300, -1);

    auto title = Gtk::make_managed<Gtk::Label>("Maps");
    title->set_xalign(0.0f);
    title->add_css_class("heading");
    m_body.append(*title);

    m_presets.add_css_class("linked");
    for (const auto& name : core::ifs_presets()) {
        auto b = Gtk::make_managed<Gtk::Button>(name);
        b->set_hexpand(true);
        b->signal_clicked().connect([this, name] { core::doc::ifs_preset(m_journal, m_doc, name); });
        m_presets.append(*b);
    }
    m_body.append(m_presets);
    m_count.set_xalign(0.0f);
    m_body.append(m_count);

    auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto lab = Gtk::make_managed<Gtk::Label>("Colour from the photo");
    lab->set_xalign(0.0f);
    lab->set_hexpand(true);
    m_by_photo.set_valign(Gtk::Align::CENTER);
    m_by_photo.set_tooltip_text("On: each point takes the photo's colour where it lands. Off: the palette, by which maps brought it there.");
    m_by_photo.property_active().signal_changed().connect([this] {
        if (m_painting) return;
        core::doc::ifs_colour(m_journal, m_doc, m_by_photo.get_active() ? core::Ifs::Colour::Photo
                                                                         : core::Ifs::Colour::Maps);
    });
    row->append(*lab);
    row->append(m_by_photo);
    m_body.append(*row);

    // s006 ship 2: the collage editor on the canvas.
    auto erow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto elab = Gtk::make_managed<Gtk::Label>("Edit the collage  (E)");
    elab->set_xalign(0.0f);
    elab->set_hexpand(true);
    m_edit.set_valign(Gtk::Align::CENTER);
    m_edit.set_tooltip_text("Show the copies over the photo: drag one to move it, a corner to scale, the round handle to turn");
    m_edit.property_active().signal_changed().connect([this] {
        if (!m_painting && m_on_edit) m_on_edit(m_edit.get_active());
    });
    erow->append(*elab);
    erow->append(m_edit);
    m_body.append(*erow);
    auto brow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 0);
    brow->add_css_class("linked");
    m_add.set_label("Add");
    m_add.set_tooltip_text("A new half-size copy in the middle  (Insert)");
    m_remove.set_label("Remove");
    m_remove.set_tooltip_text("Remove the selected copy  (Delete)");
    m_flip.set_label("Flip");
    m_flip.set_tooltip_text("Mirror the selected copy  (F)");
    for (auto* b : {&m_add, &m_remove, &m_flip}) { b->set_hexpand(true); brow->append(*b); }
    m_add.signal_clicked().connect([this] { if (m_on_add) m_on_add(); });
    m_remove.signal_clicked().connect([this] { if (m_on_remove) m_on_remove(); });
    m_flip.signal_clicked().connect([this] { if (m_on_flip) m_on_flip(); });
    m_body.append(*brow);

    // s006: the automatic collage, and how well the copies cover the subject.
    m_autofit.set_label("Auto-fit to the photo");
    m_autofit.set_tooltip_text("Find the photo's subject and cover it with copies of the frame");
    m_autofit.signal_clicked().connect([this] { if (m_on_autofit) m_on_autofit(); });
    m_body.append(m_autofit);
    m_score.set_xalign(0.0f);
    m_score.set_wrap(true);
    m_body.append(m_score);

    m_hint.set_wrap(true);
    m_hint.set_max_width_chars(36);
    m_hint.set_xalign(0.0f);
    m_hint.add_css_class("dim-label");
    m_body.append(m_hint);

    set_child(m_body);
    signal_show().connect([this] { refresh(!m_doc.view().trap.photo.empty(), m_selected); });
}

IfsPanel::~IfsPanel() { registry::remove(this); }

void IfsPanel::set_score(const std::string& text) {
    m_score.set_text(text);
    m_score.set_visible(!text.empty());
}

void IfsPanel::set_editing(bool on) {
    m_painting = true;
    m_edit.set_active(on);
    m_painting = false;
}

void IfsPanel::refresh(bool have_photo, int selected) {
    const core::View v = m_doc.view();
    m_selected = selected;
    m_painting = true;
    m_by_photo.set_active(v.ifs.colour == core::Ifs::Colour::Photo);
    m_painting = false;
    const auto n = v.ifs.maps.size();
    m_count.set_text(selected >= 0 ? std::format("{} maps, copy {} selected", n, selected + 1)
                                   : std::format("{} map{}", n, n == 1 ? "" : "s"));
    m_add.set_sensitive(n < core::kMaxMaps);
    m_remove.set_sensitive(selected >= 0 && n > 1);
    m_flip.set_sensitive(selected >= 0);
    m_autofit.set_sensitive(have_photo);
    m_hint.set_text(have_photo
        ? "Each map shrinks the whole picture into a smaller copy. Where the copies of the subject "
          "cover the subject, the picture becomes the subject, made of itself."
        : "Open a photo (Ctrl+Shift+O) to colour the maps from it, and to auto-fit them to its subject.");
}

}  // namespace benoit
