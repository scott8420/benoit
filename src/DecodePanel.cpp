#include "DecodePanel.hpp"
#include "Registry.hpp"

#include <gtkmm/label.h>
#include <gtkmm/togglebutton.h>

#include <cmath>
#include <format>

namespace benoit {

namespace {
const char* block_name(int b) { return b == 4 ? "Fine" : b == 8 ? "Medium" : "Coarse"; }
}

DecodePanel::DecodePanel(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal),
      m_body("shell.decode.body", Gtk::Orientation::VERTICAL, 8),
      m_blocks("shell.decode.blocks", Gtk::Orientation::HORIZONTAL, 0),
      m_steps("shell.decode.steps"),
      m_steps_text("shell.decode.steps_text"),
      m_hint("shell.decode.hint") {
    set_name("shell.decode");
    registry::add("shell.decode", this);
    m_body.set_margin(6);
    m_body.set_size_request(300, -1);

    auto title = Gtk::make_managed<Gtk::Label>("Fractal decode");
    title->set_xalign(0.0f);
    title->add_css_class("heading");
    m_body.append(*title);

    auto dlab = Gtk::make_managed<Gtk::Label>("Detail");
    dlab->set_xalign(0.0f);
    m_body.append(*dlab);
    m_blocks.add_css_class("linked");
    Gtk::ToggleButton* first = nullptr;
    for (int b : core::kDecodeBlocks) {
        auto t = Gtk::make_managed<Gtk::ToggleButton>(block_name(b));
        t->set_hexpand(true);
        t->set_tooltip_text(std::format("{} px blocks at the encode size", b));
        if (first) t->set_group(*first); else first = t;
        t->signal_toggled().connect([this, t, b] {
            if (m_painting || !t->get_active()) return;
            core::doc::decode_block(m_journal, m_doc, b);
        });
        m_blocks.append(*t);
    }
    m_body.append(m_blocks);

    auto srow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto slab = Gtk::make_managed<Gtk::Label>("Steps");
    m_steps.set_range(core::kMinDecodeIter, core::kMaxDecodeIter);
    m_steps.set_increments(1, 1);
    m_steps.set_digits(0);
    m_steps.set_round_digits(0);
    m_steps.set_draw_value(false);
    m_steps.set_hexpand(true);
    m_steps.set_tooltip_text("How many times the maps are applied, starting from plain grey");
    m_steps.signal_value_changed().connect([this] {
        const int n = static_cast<int>(std::lround(m_steps.get_value()));
        m_steps_text.set_text(std::to_string(n));
        if (!m_painting) core::doc::decode_iterations(m_journal, m_doc, n);
    });
    m_steps_text.set_width_chars(3);
    srow->append(*slab);
    srow->append(m_steps);
    srow->append(m_steps_text);
    m_body.append(*srow);

    m_hint.set_wrap(true);
    m_hint.set_max_width_chars(36);
    m_hint.set_xalign(0.0f);
    m_hint.add_css_class("dim-label");
    m_body.append(m_hint);

    set_child(m_body);
    signal_show().connect([this] { refresh(!m_doc.view().trap.photo.empty()); });
}

DecodePanel::~DecodePanel() { registry::remove(this); }

void DecodePanel::refresh(bool have_photo) {
    const core::View v = m_doc.view();
    m_painting = true;
    int i = 0;
    for (auto* c = m_blocks.get_first_child(); c; c = c->get_next_sibling(), ++i)
        if (auto* t = dynamic_cast<Gtk::ToggleButton*>(c))
            t->set_active(core::kDecodeBlocks[i] == v.decode.block);
    if (static_cast<int>(std::lround(m_steps.get_value())) != v.decode.iterations)
        m_steps.set_value(v.decode.iterations);
    m_steps_text.set_text(std::to_string(v.decode.iterations));
    m_painting = false;
    m_blocks.set_sensitive(have_photo);
    m_steps.set_sensitive(have_photo);
    m_hint.set_text(have_photo
        ? "The photo is stored as rules: each small block is a shrunk, turned, dimmed copy of a "
          "bigger block elsewhere. Applying the rules to plain grey brings the photo back. Zoom "
          "in: the rules keep making detail the camera never saw."
        : "Open a photo (Ctrl+Shift+O). Benoit will rewrite it as rules, then draw it back from grey.");
}

}  // namespace benoit
